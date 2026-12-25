// The CD controller, display clock, DMA controller, BIOS HLE, controller port and pad, memory card and
// native CD. Host handles, pointers and the card's FILE are ownership, rebuilt by Game, never written.
#include "device_sections.h"

#include "cd.h"
#include "cdc_state.h"
#include "core.h"
#include "dma_irq.h"
#include "emulated_time.h"
#include "game.h"
#include "hle.h"
#include "memcard.h"
#include "sio_pad.h"
#include "timing.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <vector>

namespace psx::state {
namespace {

constexpr std::uint8_t kBusLayoutVersion = 14;
// 13: the drive carries no CD audio volume; it loads at full.
constexpr std::uint8_t kBusCdVolumeLayout = 14;
// 12: sio carries player 1's controller only; the others load as digital pads and the multitap at rest.
constexpr std::uint8_t kBusFourPadsLayout = 13;
// 11: the drive carries no Mute; it loads demuted.
constexpr std::uint8_t kBusMuteLayout = 12;
// 10: the clock's two readings carry their low 64 bits only, so they wrap every 127 seconds.
constexpr std::uint8_t kBusWholeClockLayout = 11;
// 9: sio carries no DualShock state; it loads as a digital pad out of configuration mode.
// 8: card descriptors carry no async flag; every open file was synchronous.
constexpr std::uint8_t kBusOldestLayout = 8;

std::optional<std::uint8_t> busLayout(psx::platform::BlobReader &in, std::string_view section, std::string &error) {
  return in.layout(section, kBusOldestLayout, kBusLayoutVersion, error);
}

void writeCdVolume(const psx::cd::CdVolume &volume, psx::platform::BlobWriter &out) {
  out.u8(volume.left_to_left);
  out.u8(volume.left_to_right);
  out.u8(volume.right_to_right);
  out.u8(volume.right_to_left);
}

psx::cd::CdVolume readCdVolume(psx::platform::BlobReader &in) {
  psx::cd::CdVolume volume;
  volume.left_to_left = in.u8();
  volume.left_to_right = in.u8();
  volume.right_to_right = in.u8();
  volume.right_to_left = in.u8();
  return volume;
}

// psx::cd::CdController's queue, verbatim. `psx::cd::CdcIrqEnt` is a plain-C struct so it is written field by field
// rather than memcpy'd: a memcpy would put the struct's padding in the file, and padding is not a contract.
void writeIrqQueue(const psx::cd::CdController &cdc, psx::platform::BlobWriter &out) {
  out.i32(cdc.q_head);
  out.i32(cdc.q_tail);
  out.i32(cdc.resp_rd);
  out.u64(cdc.irq_sequence);
  out.u8(cdc.irq_edge);
  for (const psx::cd::CdcIrqEnt &entry : cdc.q) {
    out.u8(entry.type);
    out.array(entry.resp, std::size(entry.resp));
    out.i32(entry.len);
  }
}

void readIrqQueue(psx::cd::CdController &cdc, psx::platform::BlobReader &in) {
  cdc.q_head = in.i32();
  cdc.q_tail = in.i32();
  cdc.resp_rd = in.i32();
  cdc.irq_sequence = in.u64();
  cdc.irq_edge = in.u8();
  for (psx::cd::CdcIrqEnt &entry : cdc.q) {
    entry.type = in.u8();
    in.array(entry.resp, std::size(entry.resp));
    entry.len = in.i32();
  }
}

} // namespace

void writeCdcSection(Game &game, psx::platform::BlobWriter &out) {
  const psx::cd::CdController &cdc = game.cdc;
  out.u8(kBusLayoutVersion);
  out.i32(cdc.index);
  out.array(cdc.param, std::size(cdc.param));
  out.i32(cdc.param_n);
  out.array(cdc.data, std::size(cdc.data));
  out.i32(cdc.data_n);
  out.i32(cdc.data_rd);
  out.u8(cdc.irq_en);
  out.u8(cdc.stat);
  out.u32(cdc.loc_lba);
  out.u32(cdc.command_lba);
  out.array(cdc.sector_header, std::size(cdc.sector_header));
  out.u8(cdc.sector_header_valid);
  out.u8(cdc.mode);
  out.u8(cdc.filter_file);
  out.u8(cdc.filter_chan);
  out.i32(cdc.reading);
  out.u8(cdc.first_sector_pending);
  out.u8(cdc.bfrd);
  out.u8(cdc.following_sector_ready);
  out.u8(cdc.drive_event_armed);
  out.u64(cdc.drive_deadline_ticks);
  out.u8(cdc.command_event_armed);
  out.u8(cdc.pending_command);
  out.i8(cdc.command_phase);
  out.u8(cdc.command_arg_latch);
  out.array(cdc.command_args, std::size(cdc.command_args));
  out.u8(cdc.command_arg_n);
  out.u64(cdc.command_deadline_ticks);
  out.u8(cdc.read_completion_n);
  out.array(cdc.read_completion_deadline_ticks, std::size(cdc.read_completion_deadline_ticks));
  writeIrqQueue(cdc, out);
  out.u8(cdc.muted);
  writeCdVolume(cdc.volume, out);
  writeCdVolume(cdc.volume_set, out);
}

bool readCdcSection(Game &game, psx::platform::BlobReader &in, std::string &error) {
  const std::optional<std::uint8_t> layout = busLayout(in, "cdc", error);
  if (!layout) {
    return false;
  }
  psx::cd::CdController &cdc = game.cdc;
  cdc.index = in.i32();
  in.array(cdc.param, std::size(cdc.param));
  cdc.param_n = in.i32();
  in.array(cdc.data, std::size(cdc.data));
  cdc.data_n = in.i32();
  cdc.data_rd = in.i32();
  cdc.irq_en = in.u8();
  cdc.stat = in.u8();
  cdc.loc_lba = in.u32();
  cdc.command_lba = in.u32();
  in.array(cdc.sector_header, std::size(cdc.sector_header));
  cdc.sector_header_valid = in.u8();
  cdc.mode = in.u8();
  cdc.filter_file = in.u8();
  cdc.filter_chan = in.u8();
  cdc.reading = in.i32();
  cdc.first_sector_pending = in.u8();
  cdc.bfrd = in.u8();
  cdc.following_sector_ready = in.u8();
  cdc.drive_event_armed = in.u8();
  cdc.drive_deadline_ticks = in.u64();
  cdc.command_event_armed = in.u8();
  cdc.pending_command = in.u8();
  cdc.command_phase = in.i8();
  cdc.command_arg_latch = in.u8();
  in.array(cdc.command_args, std::size(cdc.command_args));
  cdc.command_arg_n = in.u8();
  cdc.command_deadline_ticks = in.u64();
  cdc.read_completion_n = in.u8();
  in.array(cdc.read_completion_deadline_ticks, std::size(cdc.read_completion_deadline_ticks));
  readIrqQueue(cdc, in);
  cdc.muted = *layout >= kBusMuteLayout ? in.u8() : 0;
  const bool hasVolume = *layout >= kBusCdVolumeLayout;
  cdc.volume = hasVolume ? readCdVolume(in) : psx::cd::CdVolume{};
  cdc.volume_set = hasVolume ? readCdVolume(in) : cdc.volume;
  if (!in.decoded("cdc", error)) {
    return false;
  }
  if (cdc.q_head < 0 || cdc.q_head >= static_cast<int>(std::size(cdc.q)) || cdc.q_tail < 0 ||
      cdc.q_tail >= static_cast<int>(std::size(cdc.q))) {
    error = "the cdc section carries queue cursors (" + std::to_string(cdc.q_head) + "," + std::to_string(cdc.q_tail) +
            ") outside the 0.." + std::to_string(std::size(cdc.q) - 1) + " ring";
    return false;
  }
  if (cdc.read_completion_n > 4) {
    error = "the cdc section owes " + std::to_string(static_cast<int>(cdc.read_completion_n)) +
            " read completions; the model holds 4";
    return false;
  }
  return true;
}

void writeTimingSection(Game &game, psx::platform::BlobWriter &out) {
  const psx::frame::Timing &timing = game.timing;
  out.u8(kBusLayoutVersion);
  out.u32(timing.vblank);
  out.u32(timing.logicFrame);
  out.u64(timing.guestInstructionTicks);
  out.u32(timing.rootCounter2Mode);
  out.u32(timing.rootCounter2Target);
  out.u16(timing.rootCounter2BaseValue);
  out.u64(timing.rootCounter2OriginTicks);
  out.u64(timing.rootCounter1Offset);
  const psx::frame::Timing::ClockSnapshot clock = timing.clockSnapshot();
  out.u64(static_cast<std::uint64_t>(clock.time.now));
  out.u64(static_cast<std::uint64_t>(clock.time.displayBoundary));
  out.u64(clock.displayPhaseNumerator);
  out.u64(clock.displayPhaseDenominator);
  out.u32(clock.vsyncWaitFields);
  out.u32(clock.fieldsSinceVSyncWait);
  out.u64(static_cast<std::uint64_t>(clock.time.now >> 64u));
  out.u64(static_cast<std::uint64_t>(clock.time.displayBoundary >> 64u));
}

bool readTimingSection(Game &game, psx::platform::BlobReader &in, std::string &error) {
  const std::optional<std::uint8_t> layout = busLayout(in, "timing", error);
  if (!layout) {
    return false;
  }
  psx::frame::Timing &timing = game.timing;
  const std::uint32_t vblank = in.u32();
  const std::uint32_t logicFrame = in.u32();
  const std::uint64_t ticks = in.u64();
  const std::uint32_t mode = in.u32();
  const std::uint32_t target = in.u32();
  const std::uint16_t base = in.u16();
  const std::uint64_t origin = in.u64();
  const std::uint64_t counter1Offset = in.u64();
  psx::frame::Timing::ClockSnapshot clock{};
  clock.time.now = in.u64();
  clock.time.displayBoundary = in.u64();
  clock.displayPhaseNumerator = in.u64();
  clock.displayPhaseDenominator = in.u64();
  clock.vsyncWaitFields = in.u32();
  clock.fieldsSinceVSyncWait = in.u32();
  if (*layout >= kBusWholeClockLayout) {
    clock.time.now |= static_cast<unsigned __int128>(in.u64()) << 64u;
    clock.time.displayBoundary |= static_cast<unsigned __int128>(in.u64()) << 64u;
  }
  if (!in.decoded("timing", error)) {
    return false;
  }
  if (clock.displayPhaseDenominator == 0) {
    error = "the timing section carries a zero display-phase denominator, which would divide by zero "
            "on the next pacing call";
    return false;
  }
  timing.restoreClockSnapshot(clock);
  timing.vblank = vblank;
  timing.logicFrame = logicFrame;
  timing.guestInstructionTicks = ticks;
  timing.rootCounter2Mode = mode;
  timing.rootCounter2Target = target;
  timing.rootCounter2BaseValue = base;
  timing.rootCounter2OriginTicks = origin;
  timing.rootCounter1Offset = counter1Offset;
  return true;
}

void writeDmaSection(Core &core, psx::platform::BlobWriter &out) {
  const psx::dma::DmaRegisters &dma = core.dma;
  out.u8(kBusLayoutVersion);
  for (const psx::dma::ChannelRegisters &channel : dma.channel) {
    out.u32(channel.madr);
    out.u32(channel.bcr);
    out.u32(channel.chcr);
  }
  out.u32(dma.mdec0Addr);
  out.i32(dma.mdec0Left);
  out.u32(dma.mdec1Addr);
  out.i32(dma.mdec1Left);
  out.u32(dma.spuXferAddr);
  out.u32(dma.dpcr);
  out.u32(dma.dicr);
  out.u32(dma.done.mask);
}

bool readDmaSection(Core &core, psx::platform::BlobReader &in, std::string &error) {
  if (!busLayout(in, "dma", error)) {
    return false;
  }
  psx::dma::DmaRegisters dma;
  for (psx::dma::ChannelRegisters &channel : dma.channel) {
    channel.madr = in.u32();
    channel.bcr = in.u32();
    channel.chcr = in.u32();
  }
  dma.mdec0Addr = in.u32();
  dma.mdec0Left = in.i32();
  dma.mdec1Addr = in.u32();
  dma.mdec1Left = in.i32();
  dma.spuXferAddr = in.u32();
  dma.dpcr = in.u32();
  dma.dicr = in.u32();
  dma.done.mask = in.u32();
  if (!in.decoded("dma", error)) {
    return false;
  }
  core.dma = dma;
  core.forgetMdecReports();
  return true;
}

void writeHleSection(Game &game, psx::platform::BlobWriter &out) {
  const Hle &hle = game.hle;
  out.u8(kBusLayoutVersion);
  for (const HleEvCB &slot : hle.ev) {
    out.i32(slot.open);
    out.i32(slot.enabled);
    out.i32(slot.fired);
    out.u32(slot.ev_class);
    out.u32(slot.spec);
    out.u32(slot.mode);
    out.u32(slot.func);
  }
  out.u32(hle.i_stat);
  out.u32(hle.i_mask);
  out.i32(hle.irq_n);
  out.array(hle.irq_elem, std::size(hle.irq_elem));
  out.array(hle.irq_prio, std::size(hle.irq_prio));
  out.i32(hle.in_irq);
  out.i32(hle.ev_depth);
  out.u32(hle.exception_exit_buf);
  out.i32(hle.irq_enabled);

  // The native heap: block addresses and sizes live in GUEST memory and are re-read through the
  // guest address space, but the allocation bitmap and the cursor do not, so a restored run would
  // hand the same guest address to two owners or reuse one that is still held.
  out.u32(hle.heap_base);
  out.u32(hle.heap_size);
  out.i32(hle.heap_ok);
  out.i32(hle.nblk);
  for (const HleHeapBlock &block : hle.blk) {
    out.u32(block.addr);
    out.u32(block.size);
    out.i32(block.used);
  }
  out.i32(hle.work_ok);
  out.boolean(hle.bios_pad_initialized);
  out.boolean(hle.bios_pad_irq_started);
  out.i32(hle.dcb_n);
}

bool readHleSection(Game &game, psx::platform::BlobReader &in, std::string &error) {
  if (!busLayout(in, "hle", error)) {
    return false;
  }
  Hle &hle = game.hle;
  std::vector<HleEvCB> events(std::size(hle.ev));
  for (HleEvCB &slot : events) {
    slot.open = in.i32();
    slot.enabled = in.i32();
    slot.fired = in.i32();
    slot.ev_class = in.u32();
    slot.spec = in.u32();
    slot.mode = in.u32();
    slot.func = in.u32();
  }
  const std::uint32_t iStat = in.u32();
  const std::uint32_t iMask = in.u32();
  const std::int32_t irqN = in.i32();
  std::array<std::uint32_t, Hle::IRQ_CHAIN_MAX> elem{};
  std::array<std::uint32_t, Hle::IRQ_CHAIN_MAX> prio{};
  in.array(elem.data(), elem.size());
  in.array(prio.data(), prio.size());
  const std::int32_t inIrq = in.i32();
  const std::int32_t evDepth = in.i32();
  const std::uint32_t exitBuf = in.u32();
  const std::int32_t irqEnabled = in.i32();

  const std::uint32_t heapBase = in.u32();
  const std::uint32_t heapSize = in.u32();
  const std::int32_t heapOk = in.i32();
  const std::int32_t nblk = in.i32();
  std::vector<HleHeapBlock> blocks(std::size(hle.blk));
  for (HleHeapBlock &block : blocks) {
    block.addr = in.u32();
    block.size = in.u32();
    block.used = in.i32();
  }
  const std::int32_t workOk = in.i32();
  const bool padInitialized = in.boolean();
  const bool padIrqStarted = in.boolean();
  const std::int32_t dcbN = in.i32();
  if (!in.decoded("hle", error)) {
    return false;
  }
  if (irqN < 0 || irqN > Hle::IRQ_CHAIN_MAX) {
    error = "the hle section carries " + std::to_string(irqN) +
            " registered interrupt elements, "
            "outside 0.." +
            std::to_string(Hle::IRQ_CHAIN_MAX);
    return false;
  }
  if (nblk < 0 || nblk > static_cast<std::int32_t>(std::size(hle.blk))) {
    error = "the hle section carries " + std::to_string(nblk) + " heap blocks, outside 0.." +
            std::to_string(std::size(hle.blk));
    return false;
  }

  // Everything decoded and every bound checked: only now is the machine mutated. A section that
  // fails half way through leaves the interrupt controller, the heap bitmap and the event table
  // exactly as they were, which is the only way a refused load can be safe to retry.
  std::copy(events.begin(), events.end(), std::begin(hle.ev));
  hle.i_stat = iStat;
  hle.i_mask = iMask;
  hle.irq_n = irqN;
  std::copy(elem.begin(), elem.end(), std::begin(hle.irq_elem));
  std::copy(prio.begin(), prio.end(), std::begin(hle.irq_prio));
  hle.in_irq = inIrq;
  hle.ev_depth = evDepth;
  hle.exception_exit_buf = exitBuf;
  hle.irq_enabled = irqEnabled;
  hle.heap_base = heapBase;
  hle.heap_size = heapSize;
  hle.heap_ok = heapOk;
  hle.nblk = nblk;
  std::copy(blocks.begin(), blocks.end(), std::begin(hle.blk));
  hle.work_ok = workOk;
  hle.bios_pad_initialized = padInitialized;
  hle.bios_pad_irq_started = padIrqStarted;
  hle.dcb_n = dcbN;
  return true;
}

void writePad(psx::platform::BlobWriter &out, const psx::input::DualShock &pad) {
  out.boolean(pad.analog);
  out.boolean(pad.configuring);
  out.u8(pad.command);
  for (const std::uint8_t byte : pad.params) {
    out.u8(byte);
  }
  for (const std::uint8_t byte : pad.rumbleMap) {
    out.u8(byte);
  }
}

psx::input::DualShock readPad(psx::platform::BlobReader &in) {
  psx::input::DualShock pad;
  pad.analog = in.boolean();
  pad.configuring = in.boolean();
  pad.command = in.u8();
  for (std::uint8_t &byte : pad.params) {
    byte = in.u8();
  }
  for (std::uint8_t &byte : pad.rumbleMap) {
    byte = in.u8();
  }
  return pad;
}

void writeSioSection(Game &game, psx::platform::BlobWriter &out) {
  const Sio0 &sio = game.sio;
  const Pad &pad = game.pad;
  out.u8(kBusLayoutVersion);
  out.u16(sio.mode);
  out.u16(sio.ctrl);
  out.u16(sio.baud);
  out.i32(sio.rx);
  out.i32(sio.pos);
  out.boolean(sio.irq);
  out.u64(sio.rxReadyTicks);
  out.u64(sio.ackTicks);
  out.u64(sio.ackPulseEndTicks);
  for (const psx::input::DualShock &shock : sio.pads) {
    writePad(out, shock);
  }
  const psx::input::Multitap &multitap = sio.multitap;
  out.boolean(multitap.allNext);
  out.boolean(multitap.all);
  for (const std::uint8_t byte : multitap.sent) {
    out.u8(byte);
  }
  for (const std::uint8_t byte : multitap.replies) {
    out.u8(byte);
  }
  out.u16(pad.buttons);
}

bool readSioSection(Game &game, psx::platform::BlobReader &in, std::string &error) {
  const std::optional<std::uint8_t> layout = busLayout(in, "sio", error);
  if (!layout) {
    return false;
  }
  Sio0 &sio = game.sio;
  const std::uint16_t mode = in.u16();
  const std::uint16_t ctrl = in.u16();
  const std::uint16_t baud = in.u16();
  const std::int32_t rx = in.i32();
  const std::int32_t pos = in.i32();
  const bool irq = in.boolean();
  const std::uint64_t rxReady = in.u64();
  const std::uint64_t ack = in.u64();
  const std::uint64_t ackPulseEnd = in.u64();
  std::array<psx::input::DualShock, psx::input::kMaxPadPorts> pads;
  if (*layout >= 10) {
    pads[0] = readPad(in);
  }
  psx::input::Multitap multitap;
  if (*layout >= kBusFourPadsLayout) {
    for (std::size_t player = 1; player < pads.size(); ++player) {
      pads[player] = readPad(in);
    }
    multitap.allNext = in.boolean();
    multitap.all = in.boolean();
    for (std::uint8_t &byte : multitap.sent) {
      byte = in.u8();
    }
    for (std::uint8_t &byte : multitap.replies) {
      byte = in.u8();
    }
  }
  Pad &pad = game.pad;
  const std::uint16_t buttons = in.u16();
  if (!in.decoded("sio", error)) {
    return false;
  }
  sio.mode = mode;
  sio.ctrl = ctrl;
  sio.baud = baud;
  sio.rx = rx;
  sio.pos = pos;
  sio.irq = irq;
  sio.rxReadyTicks = rxReady;
  sio.ackTicks = ack;
  sio.ackPulseEndTicks = ackPulseEnd;
  sio.pads = pads;
  sio.multitap = multitap;
  pad.buttons = buttons;
  // The button EDGE sampler is re-seeded from the restored mask rather than carrying its own state
  // across: an edge is a CHANGE, and restoring a stale "pressed" bit would make the first frame of
  // the loaded run invent a release the guest never saw.
  pad.resetButtonEdges(buttons);
  return true;
}

void writeCardSection(Game &game, psx::platform::BlobWriter &out, std::string &error) {
  out.u8(kBusLayoutVersion);
  // A guest that has not touched the card yet gets the one its first card call would open.
  game.memcard.init();
  if (!game.memcard.present()) {
    error =
        "the memory card is not open (" + std::string(game.memcard.path()) + "), so this run has no card state to save";
    return;
  }
  std::vector<std::uint8_t> card(Memcard::kSize, 0);
  for (std::uint32_t frame = 0; frame < Memcard::kFrames; ++frame) {
    if (!game.memcard.readFrame(frame, card.data() + static_cast<std::size_t>(frame) * Memcard::kFrameSize)) {
      error = "memory card frame " + std::to_string(frame) + " of " + std::to_string(Memcard::kFrames) +
              " could not be read from " + game.memcard.path();
      return;
    }
  }
  // Length-prefixed, so an EMPTY card image and a MISSING one cannot be confused on load.
  out.blob(card);
  // Open guest file descriptors: the BIOS file API hands the guest descriptor numbers, so a
  // restored run that kept the RAM but not the descriptor table would call the guest's next read
  // against the wrong card handle.
  out.u32(static_cast<std::uint32_t>(Memcard::kFdMax));
  for (int fd = 0; fd < Memcard::kFdMax; ++fd) {
    const McFd *entry = game.memcard.descriptorAt(fd);
    out.boolean(entry != nullptr && entry->used != 0);
    out.i32(entry != nullptr ? entry->block : 0);
    out.u32(entry != nullptr ? entry->pos : 0u);
    out.u32(entry != nullptr ? entry->size : 0u);
    out.boolean(entry != nullptr && entry->async);
  }
  // The directory-enumeration cursor: a guest caught mid-`nextfile` continues from here.
  out.u32(static_cast<std::uint32_t>(std::strlen(game.memcard.scanPattern())) + 1u);
  out.bytes(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t *>(game.memcard.scanPattern()),
                                          std::strlen(game.memcard.scanPattern()) + 1u));
  out.u32(game.memcard.scanBlock());
}

bool readCardSection(Game &game, psx::platform::BlobReader &in, std::string &error, bool contents) {
  const std::optional<std::uint8_t> layout = busLayout(in, "card", error);
  if (!layout) {
    return false;
  }
  game.memcard.init();
  if (!game.memcard.present()) {
    error = "the memory card is not open (" + std::string(game.memcard.path()) +
            "), so a state carrying card contents cannot be loaded";
    return false;
  }
  std::vector<std::uint8_t> card;
  if (!in.blob(card) || card.size() != Memcard::kSize) {
    error = "the card section carries " + std::to_string(card.size()) + " bytes of card image; " +
            std::to_string(Memcard::kSize) + " were needed";
    return false;
  }
  const std::uint32_t fdCount = in.u32();
  if (!in.ok() || fdCount != static_cast<std::uint32_t>(Memcard::kFdMax)) {
    error = "the card section declares " + std::to_string(fdCount) + " descriptors; this build has " +
            std::to_string(Memcard::kFdMax);
    return false;
  }
  // Written to the card only after every frame has been read back successfully, so a card write that
  // fails half way cannot leave the host file describing a machine that never existed. The card is
  // a host file the run OWNS, so this is the one place a load writes outside the state file itself.
  std::uint32_t written = 0;
  for (; contents && written < Memcard::kFrames; ++written) {
    if (!game.memcard.writeFrame(written, card.data() + static_cast<std::size_t>(written) * Memcard::kFrameSize)) {
      error = "memory card frame " + std::to_string(written) + " of " + std::to_string(Memcard::kFrames) +
              " could not be written to " + game.memcard.path();
      return false;
    }
  }
  if (contents) {
    game.memcard.adoptFileLayout();
  }
  for (int fd = 0; fd < Memcard::kFdMax; ++fd) {
    const bool used = in.boolean();
    const std::int32_t block = in.i32();
    const std::uint32_t pos = in.u32();
    const std::uint32_t size = in.u32();
    const bool async = *layout >= 9 && in.boolean();
    if (!in.ok()) {
      error = "the card section's descriptor table did not decode";
      return false;
    }
    McFd entry{};
    entry.used = used ? 1 : 0;
    entry.block = block;
    entry.pos = pos;
    entry.size = size;
    entry.async = async;
    game.memcard.restoreDescriptor(fd, entry);
  }
  const std::uint32_t patternLength = in.u32();
  if (!in.ok() || patternLength == 0 || patternLength > 64) {
    error = "the card section's enumeration cursor names a " + std::to_string(patternLength) +
            "-byte pattern; this build's slot is 64";
    return false;
  }
  std::array<char, 64> pattern{};
  if (!in.bytes(std::span<std::uint8_t>(reinterpret_cast<std::uint8_t *>(pattern.data()), patternLength))) {
    error = "the card section's enumeration pattern did not decode";
    return false;
  }
  const std::uint32_t scanBlock = in.u32();
  if (!in.ok()) {
    error = "the card section did not decode to its end";
    return false;
  }
  game.memcard.restoreScanCursor(pattern.data(), scanBlock);
  return true;
}

void writeCdSection(Game &game, psx::platform::BlobWriter &out) {
  const Cd &cd = game.cd;
  out.u8(kBusLayoutVersion);
  out.array(cd.stockResponse.bytes().data(), cd.stockResponse.bytes().size());
  out.boolean(cd.stockResponse.valid());
  out.i32(cd.setloc_lba);
  out.i32(cd.stock_reading);
  out.i32(cd.in_stock_read);
}

bool readCdSection(Game &game, psx::platform::BlobReader &in, std::string &error) {
  if (!busLayout(in, "cd", error)) {
    return false;
  }
  Cd &cd = game.cd;
  Cd::StockResponse::Bytes stockResponse{};
  in.array(stockResponse.data(), stockResponse.size());
  if (in.boolean()) {
    cd.stockResponse.set(stockResponse);
  } else {
    cd.stockResponse.clear();
  }
  cd.setloc_lba = in.i32();
  cd.stock_reading = in.i32();
  cd.in_stock_read = in.i32();
  if (!in.decoded("cd", error)) {
    return false;
  }
  if (cd.in_stock_read) {
    error = "the cd section claims a native stock read is IN PROGRESS; that is only true while the "
            "guest is inside the read call, and a state cannot be taken there";
    return false;
  }
  return true;
}

} // namespace psx::state
