// gp0_record_tap.cpp — GP0 framing as gpu.c's ProcessFIFO does it, decoded into FrameRecord entries.
#include "gp0_record_tap.h"

#include "gp0_command.h"
#include "gp0_primitive_decode.h"
#include "host_entry_words.h"
#include "vram_pixel.h"

#include <lucent/log.h>

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace psx::gpu {
namespace {

constexpr std::uint32_t kInvalidClutTag = 0xFFFFFFFFu;

unsigned vertexWords(const Gp0Command &command) {
  const Gp0PrimitiveFlags flags = command.flags();
  return 1u + (flags.textured ? 1u : 0u) + (flags.gouraud ? 1u : 0u);
}

// Words gpu.c consumes before it dispatches a command; a quad dispatches its first triangle early.
unsigned firstDispatchWords(std::uint32_t word) {
  const Gp0Command command(word);
  const auto full = Gp0Command::packetWordCount(word);
  if (command.isPolygon() && command.polygonVertexCount() == 4) {
    return full - vertexWords(command);
  }
  return full;
}

[[noreturn]] void
refuseDrawStateDivergence(std::uint32_t command, const Gp0DrawRegisters &tap, const Gp0DrawRegisters &device) {
  lucent::error("record-tap",
                "draw state after GP0 0x{:08X} decodes as [{}] but the device holds [{}]",
                command,
                describe(tap),
                describe(device));
  std::abort();
}

[[noreturn]] void
refuseClutContentDivergence(std::uint32_t tag, std::size_t entry, std::uint16_t ours, std::uint16_t device) {
  lucent::error("record-tap",
                "CLUT cache 0x{:08X} entry {} reads 0x{:04X} from VRAM but the device cached 0x{:04X}",
                tag,
                entry,
                ours,
                device);
  std::abort();
}

[[noreturn]] void
refuseMirrorDivergence(const char *what, VramRect rect, std::size_t index, std::uint16_t mirror, std::uint16_t device) {
  lucent::error("record-tap",
                "{} {}x{} at {},{}: pixel {} is 0x{:04X} in the mirror but 0x{:04X} on the device",
                what,
                rect.width,
                rect.height,
                rect.x,
                rect.y,
                index,
                mirror,
                device);
  std::abort();
}

[[noreturn]] void refuseClutDivergence(std::uint16_t clutWord, int texMode, std::uint32_t deviceTag) {
  lucent::error("record-tap",
                "CLUT 0x{:04X} at texture mode {} decoded but the device cached 0x{:08X}",
                clutWord,
                texMode,
                deviceTag);
  std::abort();
}

} // namespace

Gp0RecordTap::Gp0RecordTap(VramMirror &mirror) : record_(nextSequence_++, true), mirror_(mirror) {}

void Gp0RecordTap::resetFraming() {
  mode_ = Mode::Command;
  words_.clear();
  host_.clear();
  need_ = 0;
  uploadRemaining_ = 0;
  uploadDone_ = 0;
  uploadPixels_.clear();
}

void Gp0RecordTap::desync(const char *why) const {
  lucent::error("record-tap",
                "{} after command {:#010x} (mode {}, {} words held): the record cannot follow the device",
                why,
                lastCommand_,
                static_cast<int>(mode_),
                words_.size());
  std::abort();
}

void Gp0RecordTap::flushUpload() {
  const auto width = static_cast<std::size_t>(upload_.width);
  std::size_t next = 0;
  while (next < uploadPixels_.size()) {
    const std::size_t at = uploadDone_ + next;
    const std::size_t row = at / width;
    const std::size_t column = at % width;
    const std::size_t left = uploadPixels_.size() - next;
    present::VramUpload piece = upload_;
    piece.x = upload_.x + static_cast<int>(column);
    piece.y = upload_.y + static_cast<int>(row);
    if (column == 0 && left >= width) {
      piece.height = static_cast<int>(left / width);
    } else {
      piece.width = static_cast<int>(std::min(width - column, left));
      piece.height = 1;
    }
    const std::size_t count = static_cast<std::size_t>(piece.width) * static_cast<std::size_t>(piece.height);
    const auto pixels = std::span(uploadPixels_).subspan(next, count);
    mirror_.upload(piece, pixels);
    record_.appendUpload(piece, pixels);
    next += count;
  }
  uploadDone_ += uploadPixels_.size();
  uploadPixels_.clear();
}

void Gp0RecordTap::resyncIfIdle(const DeviceProbe &probe) {
  if (probe.command == DeviceCommandState::None && probe.fifoDepth == 0) {
    synced_ = true;
    resetFraming();
    // The words skipped while unsynced may have set the environment.
    drawState_ = Gp0DrawState(probe.draw);
  }
}

void Gp0RecordTap::onGp0(std::uint32_t word, const Gp0Origin &origin, const DeviceProbe &probe) {
  if (!synced_) {
    resyncIfIdle(probe);
    return;
  }
  expectedDispatches_ = 0;
  if (consumeHostWord(word)) {
    verify(probe);
    return;
  }
  switch (mode_) {
  case Mode::Host:
    break;
  case Mode::Read:
    // gpu.c queues words behind an unfinished VRAM read and runs them later.
    desync("a GP0 word behind an unfinished VRAM read");
  case Mode::Upload:
    consumeUploadWord(word);
    break;
  case Mode::PolyLine:
    notePlace(origin);
    consumePolyLineWord(word, probe);
    break;
  case Mode::QuadTail:
    notePlace(origin);
    words_.push_back(word);
    if (words_.size() == need_) {
      finishQuad(probe);
    }
    break;
  case Mode::Command:
    if (words_.empty()) {
      packetSource_ = origin.sourceAddress;
      packetNode_ = origin.packet;
      packetOwner_ = origin.owner;
      packetCommand_ = static_cast<std::uint8_t>(word >> 24);
      need_ = firstDispatchWords(word);
    }
    notePlace(origin);
    words_.push_back(word);
    if (words_.size() == need_) {
      executeCommand(probe);
    }
    break;
  }
  verify(probe);
}

bool Gp0RecordTap::consumeHostWord(std::uint32_t word) {
  if (mode_ == Mode::Host && HostEntryWords::continues(word)) {
    host_.push_back(word);
  } else if (mode_ == Mode::Command && words_.empty() && HostEntryWords::length(word) != 0) {
    host_.assign(1, word);
    mode_ = Mode::Host;
  } else {
    if (mode_ == Mode::Host) {
      host_.clear();
      mode_ = Mode::Command;
    }
    return false;
  }
  expectedDispatches_ = 1;
  if (host_.size() == HostEntryWords::length(host_.front())) {
    // Whole: every word continued the header.
    if (const std::optional<present::RecordEntry> entry = HostEntryWords::decode(host_, drawState_.state())) {
      record_.append(*entry);
    }
    host_.clear();
    mode_ = Mode::Command;
  }
  return true;
}

void Gp0RecordTap::onDeviceStep(const DeviceProbe &probe) {
  if (!synced_) {
    resyncIfIdle(probe);
    return;
  }
  if (mode_ == Mode::Read && probe.command != DeviceCommandState::Read) {
    mode_ = Mode::Command;
  }
  drawState_.setControl(probe.draw.texDisableAllowed, probe.draw.displaySkipParity);
  expectedDispatches_ = 0;
  verify(probe);
}

void Gp0RecordTap::onSoftReset(const DeviceProbe &probe) {
  clutCacheTag_ = kInvalidClutTag;
  feedback_.invalidate();
  drawState_.softReset();
  feedback_.texturePage(drawState_.state(), drawState_.registers().texDisable);
  checkDrawState(probe);
}

void Gp0RecordTap::onCommandReset(const DeviceProbe &probe) {
  if (mode_ == Mode::Upload) {
    // The device kept the pixels it already wrote.
    flushUpload();
  }
  resetFraming();
  clutTag_ = kInvalidClutTag;
  if (!synced_) {
    resyncIfIdle(probe);
  }
}

void Gp0RecordTap::onStateReplaced(const DeviceProbe &probe) {
  record_.markIncomplete();
  feedback_.invalidateAll();
  drawState_ = Gp0DrawState(probe.draw);
  feedback_.texturePage(drawState_.state(), drawState_.registers().texDisable);
  resetFraming();
  clutTag_ = kInvalidClutTag;
  mirror_.seed(probe.vram.all());
  // The cache came with the device's state.
  clutCacheTag_ = probe.clutTag;
  std::copy(probe.clut.begin(), probe.clut.end(), clutCache_.begin());
  synced_ = false;
  resyncIfIdle(probe);
}

void Gp0RecordTap::save(psx::platform::BlobWriter &out) const {
  out.u64(record_.sequence());
  out.u64(nextSequence_);
  const bool resumable = synced_ && mode_ == Mode::Command && words_.empty() && record_.complete();
  out.boolean(resumable);
  if (resumable) {
    record_.save(out);
    feedback_.save(out);
  }
}

bool Gp0RecordTap::read(psx::platform::BlobReader &in, TapResume &resume, std::string &error) {
  resume.recordSequence = in.u64();
  resume.nextSequence = in.u64();
  if (!in.ok() || resume.nextSequence <= resume.recordSequence) {
    error = "record tap: its sequences do not decode";
    return false;
  }
  if (!in.boolean()) {
    return in.ok();
  }
  present::FrameRecord &record = resume.record.emplace();
  if (!record.load(in, error)) {
    return false;
  }
  if (record.sequence() != resume.recordSequence || !resume.feedback.load(in)) {
    error = "record tap: the record in progress or its texture writes do not decode";
    return false;
  }
  return true;
}

void Gp0RecordTap::resume(TapResume &&resume) {
  nextSequence_ = resume.nextSequence;
  if (resume.record && synced_) {
    record_ = std::move(*resume.record);
    feedback_ = resume.feedback;
    return;
  }
  record_.reset(resume.recordSequence, false);
}

void Gp0RecordTap::seal(present::FrameRecord &into) {
  if (mode_ == Mode::Upload) {
    // The pixels so far land in this record; the rest of the upload in the next.
    flushUpload();
  }
  std::swap(into, record_);
  mirror_.sealed();
  weld_.weld(into);
  record_.reset(nextSequence_++, synced_);
  clutTag_ = kInvalidClutTag;
  clutOffset_ = present::kNoClut;
}

void Gp0RecordTap::enterSlot(const std::optional<present::OtSlot> &slot,
                             bool descending,
                             const present::RecordDrawState &state) {
  if (slot == slot_) {
    return;
  }
  if (slot_ && (!slot || slot->table != slot_->table)) {
    record_.exitTable(slot_->table, state);
  }
  slot_ = slot;
  if (slot) {
    record_.beginSlot(*slot, descending, state);
  }
}

void Gp0RecordTap::notePlace(const Gp0Origin &origin) {
  if (words_.size() < places_.size()) {
    places_[words_.size()] = origin.place ? gte::WordPlace(origin.place->place) : std::nullopt;
    placingSites_[words_.size()] = origin.place ? origin.place->site : 0u;
  }
}

PacketView Gp0RecordTap::placedWords() const {
  return {.words = words_, .places = std::span(places_).first(std::min(words_.size(), places_.size()))};
}

std::uint32_t Gp0RecordTap::placingSite() const {
  std::optional<std::uint32_t> site;
  for (std::size_t i = 0; i < std::min(words_.size(), places_.size()); i++) {
    if (!places_[i]) {
      continue;
    }
    if (site && *site != placingSites_[i]) {
      return 0;
    }
    site = placingSites_[i];
  }
  return site.value_or(0u);
}

void Gp0RecordTap::placeVertex(present::DrawPrimitive &primitive,
                               int v,
                               present::RecordVertex vertex,
                               std::size_t position) const {
  const gte::WordPlace noted = position < places_.size() ? places_[position] : std::nullopt;
  if (noted) {
    applyPlace(vertex, *noted);
  }
  const std::uint32_t site = noted ? placingSites_[position] : 0u;
  if (v == 0) {
    primitive.site = site;
  } else if (primitive.site != site) {
    primitive.site = 0;
  }
  primitive.vertices[static_cast<std::size_t>(v)] = vertex;
}

void Gp0RecordTap::stampPacket(present::DrawPrimitive &primitive) {
  const RecordRect bounds = drawBounds(primitive);
  const present::RecordDrawState &state = primitive.state;
  mirror_.drew({std::max(bounds.x0, state.clipX0),
                std::max(bounds.y0, state.clipY0),
                std::min(bounds.x1, state.clipX1 + 1),
                std::min(bounds.y1, state.clipY1 + 1)});
  primitive.slot = slot_;
  primitive.packet = packetNode_;
  primitive.owner = packetOwner_;
  primitive.command = packetCommand_;
}

void Gp0RecordTap::verify(const DeviceProbe &probe) {
  bool agrees = !probe.wordDropped && probe.dispatched == expectedDispatches_;
  const auto queued = static_cast<unsigned>(words_.size());
  switch (mode_) {
  case Mode::Command:
    agrees = agrees && probe.command == DeviceCommandState::None && probe.fifoDepth == queued;
    break;
  case Mode::QuadTail:
    agrees = agrees && probe.command == DeviceCommandState::Quad && probe.fifoDepth == queued;
    break;
  case Mode::PolyLine:
    agrees = agrees && probe.command == DeviceCommandState::PolyLine && probe.fifoDepth == queued;
    break;
  case Mode::Upload:
    agrees = agrees && probe.command == DeviceCommandState::Upload && probe.fifoDepth == 0;
    break;
  case Mode::Read:
    agrees = agrees && probe.command == DeviceCommandState::Read;
    break;
  case Mode::Host:
    agrees = agrees && probe.command == DeviceCommandState::None && probe.fifoDepth == 0;
    break;
  }
  if (!agrees) {
    desync("the device's command state disagrees with the tap's framing");
  }
  checkDrawState(probe);
}

void Gp0RecordTap::checkDrawState(const DeviceProbe &probe) const {
  if (drawState_.registers() != probe.draw) {
    refuseDrawStateDivergence(lastCommand_, drawState_.registers(), probe.draw);
  }
}

std::uint32_t Gp0RecordTap::captureClut(std::uint16_t clutWord, const DeviceProbe &probe) {
  const int texMode = drawState_.state().texMode;
  if (texMode >= 2) {
    return present::kNoClut;
  }
  // gpu.c Update_CLUT_Cache's tag; the GPU ignores the word's top bit.
  const std::uint32_t tag = (clutWord & 0x7FFFu) | (static_cast<std::uint32_t>(texMode) << 16);
  if (probe.clutTag != tag) {
    refuseClutDivergence(clutWord, texMode, probe.clutTag);
  }
  loadClutCache(tag, probe);
  if (tag != clutTag_ || clutOffset_ == present::kNoClut) {
    clutOffset_ = record_.appendClut(std::span(clutCache_).first(clutEntryCount(static_cast<TexDepth>(texMode))));
    clutTag_ = tag;
  }
  return clutOffset_;
}

void Gp0RecordTap::loadClutCache(std::uint32_t tag, const DeviceProbe &probe) {
  if (tag == clutCacheTag_) {
    return;
  }
  const std::size_t count = clutEntryCount(static_cast<TexDepth>(tag >> 16u));
  const int x = static_cast<int>(tag & 0x3Fu) * 16;
  const int y = static_cast<int>((tag >> 6u) & 0x1FFu);
  const VramRect rect{x, y, static_cast<int>(count), 1};
  probe.vram.read(rect, std::span(clutCache_).first(count));
  clutCacheTag_ = tag;
  if (!mirror_.anyDrawn(rect)) {
    std::array<std::uint16_t, 256> mirrored{};
    mirror_.read(rect, std::span(mirrored).first(count));
    for (std::size_t entry = 0; entry < count; ++entry) {
      if (mirrored[entry] != clutCache_[entry]) {
        refuseMirrorDivergence("CLUT", rect, entry, mirrored[entry], clutCache_[entry]);
      }
    }
  }
  for (std::size_t entry = 0; entry < count; ++entry) {
    if (clutCache_[entry] != probe.clut[entry]) {
      refuseClutContentDivergence(tag, entry, clutCache_[entry], probe.clut[entry]);
    }
  }
}

void Gp0RecordTap::executeCommand(const DeviceProbe &probe) {
  const Gp0Command command(words_[0]);
  expectedDispatches_ = 1;
  lastCommand_ = words_[0];
  drawState_.execute(words_);
  feedback_.texturePage(drawState_.state(), drawState_.registers().texDisable);
  if (command.isPolygon()) {
    recordPolygon(probe);
    if (command.polygonVertexCount() == 4) {
      quadOpcode_ = words_[0];
      mode_ = Mode::QuadTail;
      need_ = vertexWords(command);
    } else {
      settleLast(probe);
    }
    words_.clear();
    return;
  }
  if (command.isLineOrPolyLine()) {
    const bool gouraud = command.flags().gouraud;
    present::RecordVertex from;
    present::RecordVertex to;
    decodePlacedLineEnds(placedWords(), from, to);
    drawState_.offset(from);
    drawState_.offset(to);
    polyLineSite_ = placingSite();
    polyLinePointSite_ = wordSite(words_.size() - 1);
    recordLineSegment(from, to, gouraud, command.flags().semiTransparent, probe);
    if (command.isPolyLine()) {
      mode_ = Mode::PolyLine;
      polyLinePoint_ = to;
      polyLineOpcode_ = words_[0];
      polyLineSource_ = packetSource_;
      polyLineOwner_ = packetOwner_;
      polyLineNode_ = packetNode_;
      need_ = gouraud ? 2u : 1u;
    }
    words_.clear();
    return;
  }
  if (command.isRectangleOrSprite()) {
    recordSprite(probe);
    words_.clear();
    return;
  }
  if (command.opcodeByte() == static_cast<std::uint8_t>(Gp0Opcode::FillRect)) {
    const present::VramFill fill = decodeFill(words_, drawState_.state());
    mirror_.fill(fill);
    feedback_.written({fill.x, fill.y, fill.x + fill.width, fill.y + fill.height});
    record_.append(fill);
    words_.clear();
    return;
  }
  if (command.isVramCopy()) {
    present::VramCopy copy = decodeCopy(placedWords(), drawState_.state());
    copy.slot = slot_;
    mirror_.copy(copy);
    feedback_.invalidate();
    record_.append(copy);
    words_.clear();
    return;
  }
  if (command.isCpuToVramUpload()) {
    const Gp0VramRect target = Gp0Command::transferRegion({words_[1], words_[2]});
    upload_ = present::VramUpload{};
    upload_.x = target.x;
    upload_.y = target.y;
    upload_.width = target.width;
    upload_.height = target.height;
    upload_.maskSet = drawState_.state().maskSet;
    upload_.maskCheck = drawState_.state().maskCheck;
    upload_.sourceAddress = packetSource_;
    uploadRemaining_ = static_cast<std::uint32_t>(target.width) * static_cast<std::uint32_t>(target.height);
    uploadPixels_.clear();
    uploadDone_ = 0;
    feedback_.invalidate();
    mode_ = Mode::Upload;
    words_.clear();
    return;
  }
  if (command.isVramToCpuRead()) {
    feedback_.invalidate();
    mode_ = probe.command == DeviceCommandState::Read ? Mode::Read : Mode::Command;
    words_.clear();
    return;
  }
  if (command.opcode() == Gp0Opcode::ClearCache) {
    clutTag_ = kInvalidClutTag;
    clutCacheTag_ = kInvalidClutTag;
    feedback_.invalidate();
  }
  words_.clear();
}

void Gp0RecordTap::recordPolygon(const DeviceProbe &probe) {
  const Gp0Command command(words_[0]);
  const Gp0PrimitiveFlags flags = command.flags();
  present::DrawPrimitive primitive;
  primitive.kind = present::PrimitiveKind::Polygon;
  primitive.vertexCount = 3;
  primitive.textured = flags.textured;
  primitive.gouraud = flags.gouraud;
  primitive.semiTransparent = flags.semiTransparent;
  primitive.modulate = flags.textured && !flags.rawTexel;
  primitive.sourceAddress = packetSource_;
  std::size_t index = 0;
  for (int v = 0; v < 3; v++) {
    const std::size_t position = polygonPositionWord(index, flags, v == 0);
    placeVertex(primitive, v, polygonVertex(words_, index, flags, primitive.vertices[0], v == 0), position);
  }
  drawState_.apply(primitive);
  if (flags.textured) {
    primitive.clutWord = polygonTexture(words_).clut;
    primitive.clutOffset = captureClut(primitive.clutWord, probe);
  }
  stampPacket(primitive);
  record_.append(primitive);
}

void Gp0RecordTap::finishQuad(const DeviceProbe &probe) {
  const Gp0Command command(quadOpcode_);
  const Gp0PrimitiveFlags flags = command.flags();
  expectedDispatches_ = 1;
  present::RecordEntry *last = record_.last();
  auto *primitive = last != nullptr ? std::get_if<present::DrawPrimitive>(last) : nullptr;
  if (primitive != nullptr && primitive->kind == present::PrimitiveKind::Polygon && primitive->vertexCount == 3) {
    std::size_t index = 0;
    const std::size_t position = polygonPositionWord(index, flags, false);
    placeVertex(*primitive, 3, polygonVertex(words_, index, flags, primitive->vertices[0], false), position);
    drawState_.offset(primitive->vertices[3]);
    primitive->vertexCount = 4;
    settleLast(probe);
  }
  mode_ = Mode::Command;
  words_.clear();
}

void Gp0RecordTap::recordLineSegment(const present::RecordVertex &from,
                                     const present::RecordVertex &to,
                                     bool gouraud,
                                     bool semi,
                                     const DeviceProbe &probe) {
  present::DrawPrimitive primitive;
  primitive.kind = present::PrimitiveKind::Line;
  primitive.vertexCount = 2;
  primitive.gouraud = gouraud;
  primitive.semiTransparent = semi;
  primitive.vertices[0] = from;
  primitive.vertices[1] = to;
  primitive.state = drawState_.state();
  primitive.sourceAddress = packetSource_;
  primitive.site = polyLineSite_;
  stampPacket(primitive);
  record_.append(primitive);
  settleLast(probe);
}

void Gp0RecordTap::consumePolyLineWord(std::uint32_t word, const DeviceProbe &probe) {
  if (words_.empty() && Gp0Command::isPolyLineTerminator(word)) {
    mode_ = Mode::Command;
    return;
  }
  words_.push_back(word);
  if (words_.size() < need_) {
    return;
  }
  const Gp0Command command(polyLineOpcode_);
  const bool gouraud = command.flags().gouraud;
  present::RecordVertex to = polyLinePoint(placedWords(), 0, gouraud ? 1 : 0, polyLinePoint_);
  drawState_.offset(to);
  // A later segment has a site only when the same one placed both its ends.
  const std::uint32_t pointSite = wordSite(gouraud ? 1 : 0);
  polyLineSite_ = pointSite == polyLinePointSite_ ? pointSite : 0u;
  polyLinePointSite_ = pointSite;
  expectedDispatches_ = 1;
  packetSource_ = polyLineSource_;
  packetOwner_ = polyLineOwner_;
  packetNode_ = polyLineNode_;
  packetCommand_ = static_cast<std::uint8_t>(polyLineOpcode_ >> 24);
  recordLineSegment(polyLinePoint_, to, gouraud, command.flags().semiTransparent, probe);
  polyLinePoint_ = to;
  words_.clear();
}

void Gp0RecordTap::recordSprite(const DeviceProbe &probe) {
  std::optional<present::DrawPrimitive> decoded = decodePacketPrimitive(placedWords());
  if (!decoded) {
    desync("a sprite packet that does not decode");
  }
  present::DrawPrimitive &primitive = *decoded;
  primitive.sourceAddress = packetSource_;
  primitive.site = placingSite();
  drawState_.apply(primitive);
  if (primitive.textured) {
    primitive.clutOffset = captureClut(primitive.clutWord, probe);
  }
  stampPacket(primitive);
  record_.append(primitive);
  settleLast(probe);
}

void Gp0RecordTap::settleLast(const DeviceProbe &probe) {
  present::RecordEntry *last = record_.last();
  const auto *primitive = last != nullptr ? std::get_if<present::DrawPrimitive>(last) : nullptr;
  if (primitive == nullptr || !feedback_.drawn(*primitive)) {
    return;
  }
  const RecordRect rect = drawBounds(*primitive);
  if (rect.x1 <= rect.x0 || rect.y1 <= rect.y0) {
    return;
  }
  present::VramUpload upload;
  upload.x = rect.x0;
  upload.y = rect.y0;
  upload.width = rect.x1 - rect.x0;
  upload.height = rect.y1 - rect.y0;
  upload.sourceAddress = primitive->sourceAddress;
  settledPixels_.clear();
  const std::span<const std::uint16_t> vram = probe.vram.settled({rect.x0, rect.y0, upload.width, upload.height});
  for (int y = rect.y0; y < rect.y1; y++) {
    const auto row = vram.subspan(static_cast<std::size_t>(y) * kVramWidth + static_cast<std::size_t>(rect.x0),
                                  static_cast<std::size_t>(upload.width));
    settledPixels_.insert(settledPixels_.end(), row.begin(), row.end());
  }
  record_.dropLast();
  record_.appendUpload(upload, settledPixels_);
}

void Gp0RecordTap::consumeUploadWord(std::uint32_t word) {
  for (int half = 0; half < 2 && uploadRemaining_ > 0; half++) {
    uploadPixels_.push_back(static_cast<std::uint16_t>(half == 0 ? word & 0xFFFFu : word >> 16));
    uploadRemaining_--;
  }
  if (uploadRemaining_ == 0) {
    flushUpload();
    uploadDone_ = 0;
    mode_ = Mode::Command;
  }
}

} // namespace psx::gpu
