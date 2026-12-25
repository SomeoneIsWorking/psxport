// Core — one whole PSX machine instance; every boundary receives it explicitly.
#pragma once
#include "dma_irq.h"
#include "executable_write_source.h"
#include "game_runtime.h"
#include "guest_address_range.h"
#include "guest_memory_map.h"
#include "host_turn.h"
#include "irq_edge.h"
#include "r3000.h"
#include "render_substrate.h" // Core owns a RenderSubstrate (host-only per-Core render substrate)
#include "spin_detector.h"
#include "store_watch.h"
#include "write_rollback.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus

#include "cpu_divide.h"
#include "depth_test.h"
#include "dispatch_epoch.h"
#include "frame_pacer.h"
#include "ground_cover.h"
#include "gte.h"
#include "guest_call_attribution.h"
#include "guest_call_census.h"
#include "guest_executor.h"
#include "guest_writer_latch.h"
#include "host_packets.h"
#include "invalidation.h"
#include "ordering_table.h"
#include "owner_ledger.h"
#include "shadow_scene.h"
#include "vertex_places.h"
#include <array>
#include <cstring>
#include <lucent/log.h>
#include <memory>
#include <optional>
#include <span>

class Game; // whole-machine owner; Core::game provides explicit access to its device owners

namespace psx::gpu {
class GpuDevice;
}

namespace psx::cpu {
class ExecutionControl;
class ImageCatalog;
struct ImageIdentity;
class NativeDispatcher;
class SideEffectJournal;
} // namespace psx::cpu

class Core : public R3000 {
public:
  uint8_t ram[psx::kMainRamBytes];
  uint8_t scratch[psx::kScratchpadBytes];

  Game *game = nullptr; // back-pointer to the owning Game (set by Game's constructor)

  psx::game::GameRuntime &runtime; // the title interface

  // ---- Per-Core host-only rendering state. ----
  psx::present::RenderSubstrate rsub;
  // Nested-call attribution, owned per Core.
  psx::cpu::GuestCallAttribution callAttribution;
  // The run's resumable-guest-call tally. Per-Core like every other counter here: a process that runs
  // several machines must not fold their calls into one number.
  psx::cpu::GuestCallCensus guestCallCensus_;

  psx::cpu::Gte &gte() {
    return gte_;
  }
  const psx::cpu::Gte &gte() const {
    return gte_;
  }

  psx::dma::DmaRegisters dma;
  // A restored DMA state reports a pending MDEC stall afresh.
  void forgetMdecReports() {
    mdecStallReported_ = false;
    mdecDeferNote_ = 0;
  }
  // The GPU the guest reads and writes: VRAM, GPUSTAT, GPUREAD, display.
  psx::gpu::GpuDevice &gpuDevice() {
    return *gpuDevice_;
  }
  // The code a store runs in (block-entry PC, call target), for naming an unowned writer.
  psx::cpu::GuestWriterLatch writerLatch;
  // Advanced by every input of a host-dispatch verdict (dispatch_epoch.h).
  psx::cpu::DispatchEpoch dispatchEpoch;
  // The writer that stored every main-RAM word.
  psx::present::OwnerLedger owners{*this};
  // The ordering tables the title named; the walk tags each recorded primitive with its bucket.
  psx::gpu::OtTables otTables;
  // The tables whose last DrawOTag walk ended at a revisit.
  psx::gpu::DrawListCycles drawListCycles;
  // Packets the title draws inside a walk without guest RAM.
  psx::gpu::HostPackets hostPackets;
  // The producers whose opaque polygons test depth against each other.
  psx::present::DepthTest depthTest;
  // What each present's shadows are cast from (ShadowAim).
  psx::present::ShadowScenes shadowScenes;
  psx::present::CoverViews coverViews;

  // Transient continuation used by the cooperative task owner at an executor boundary.
  uint32_t pending_guest_redirect = 0;

  // Address of the currently active native override, used to suppress recursive self-interception.
  uint32_t active_native_address = 0;
  // The override whose host code is waiting on an original guest body it called (native_dispatch), 0 for none.
  uint32_t native_original_address = 0;

  // An override's own host code is running, not an original body it called: interrupts and pending work wait.
  [[nodiscard]] bool inNativeHostCode() const {
    return active_native_address != 0 && active_native_address != native_original_address;
  }

  // The override differential's journal for the path currently executing, or null (the product
  // state). Non-owning; set and restored only by `psx::cpu::SideEffectJournal::Scope`. The device
  // funnel below, host-service dispatch, syscalls, pending work and guest-time accounting consult it.
  psx::cpu::SideEffectJournal *sideEffectJournal = nullptr;
  // Armed while a run whose stores are put back afterwards executes (present/guest_redraw.h).
  psx::WriteRollback writeRollback;
  // The places of projected vertices the guest and native draw sites stored into guest words.
  psx::cpu::VertexPlaces vertexPlaces{writeRollback};
  // The innermost armed run keeps its stores to the guest storage `span` and the vertex places noted there.
  void keepStores(GuestSpan span);
  // The innermost armed run puts the guest storage `span` back whole rather than store by store.
  void restoreWhole(GuestSpan span);

  // Deferred work checked at guest-service points: PW_IRQ an interrupt may be deliverable, PW_HOST
  // the host field clock owes a turn.
  enum : std::uint8_t { PW_IRQ = 1, PW_HOST = 2 };
  int pending_work = 0;

  psx::cpu::HostTurnClock hostTurn;
  psx::debug::StoreWatch storeWatch;

  psx::platform::SpinDetectorState spin;

  uint32_t cop0[16] = {};

  explicit Core(psx::game::GameRuntime &runtime);
  ~Core();

  psx::cpu::ExecutionControl &executionControl();
  const psx::cpu::ExecutionControl &executionControl() const;
  psx::cpu::ImageCatalog &imageCatalog();
  const psx::cpu::ImageCatalog &imageCatalog() const;
  psx::cpu::GuestExecutor &executor() {
    return *executor_;
  }
  psx::cpu::NativeDispatcher &nativeDispatcher() {
    return *nativeDispatcher_;
  }
  psx::cpu::GuestCallCensus &guestCallCensus() {
    return guestCallCensus_;
  }
  const psx::cpu::GuestCallCensus &guestCallCensus() const {
    return guestCallCensus_;
  }
  // Resolve a contiguous guest span to its physical main-RAM bytes using the same mapping as
  // mem_r*/mem_w*. Scratchpad, I/O, zero-length, and mirror-straddling spans have no such range.
  std::optional<GuestAddressRange> mappedMainRamRange(uint32_t address, uint32_t bytes);
  // True when the whole span is guest storage (main RAM, its mirrors, or the scratchpad), so a read
  // of it reaches no device register and cannot fault.
  bool isGuestStorage(uint32_t address, uint32_t bytes) {
    return host_ptr({address, bytes}) != nullptr;
  }

  // Maps `bytes` of zeroed data storage at Expansion Region 1 (guest 0x1F000000/0x9F000000) for a title-owned
  // asset that does not fit main RAM, and returns it for the title to fill. Mapped once; never code. Rebuilt: its
  // owner fills it the same way every run. Saved: what guest code wrote there is part of the machine state. Unmapped,
  // the region stays open bus.
  enum class TitleData : uint8_t { Rebuilt, Saved };
  std::span<uint8_t> mapTitleData(uint32_t bytes, TitleData kind = TitleData::Rebuilt);
  std::span<uint8_t> titleData() {
    return {titleData_.get(), titleDataBytes_};
  }
  // The window when the machine state carries it, empty otherwise.
  std::span<uint8_t> savedTitleData() {
    return titleDataKind_ == TitleData::Saved ? titleData() : std::span<uint8_t>{};
  }

  // Memory access (delegates to host_ptr / the I/O map). PSX is little-endian == host.
  uint8_t mem_r8(uint32_t a) {
    return load<uint8_t>(a);
  }
  uint16_t mem_r16(uint32_t a) {
    return load<uint16_t>(a);
  }
  uint32_t mem_r32(uint32_t a) {
    return load<uint32_t>(a);
  }
  // MIPS `lh` / `lb`.
  int32_t mem_r16s(uint32_t a) {
    return (int32_t)(int16_t)mem_r16(a);
  }
  int32_t mem_r8s(uint32_t a) {
    return (int32_t)(int8_t)mem_r8(a);
  }
  // The optional source labels the executable-write notification each store issues: the guest
  // executor passes Cpu (a guest store), native and device paths keep the default.
  void
  mem_w8(uint32_t a, uint8_t v, psx::cpu::ExecutableWriteSource source = psx::cpu::ExecutableWriteSource::MappedStore) {
    writeGuestMemory(a, v, source);
  }
  void mem_w16(uint32_t a,
               uint16_t v,
               psx::cpu::ExecutableWriteSource source = psx::cpu::ExecutableWriteSource::MappedStore) {
    writeGuestMemory(a, v, source);
  }
  void mem_w32(uint32_t a,
               uint32_t v,
               psx::cpu::ExecutableWriteSource source = psx::cpu::ExecutableWriteSource::MappedStore) {
    writeGuestMemory(a, v, source);
  }
  // A store the guest executor runs, compiled into it: a frame has some hundred thousand.
  template <class Value> [[gnu::always_inline]] void storeFromGuest(uint32_t a, Value v) {
    putGuestMemory<Value, true>(a, v, psx::cpu::ExecutableWriteSource::Cpu);
  }
  // Without the executable-write notification: the caller notifies the whole burst afterwards.
  void mem_w32_unnotified(uint32_t a, uint32_t v) {
    writeGuestMemory<uint32_t, false>(a, v, psx::cpu::ExecutableWriteSource::MappedStore);
  }
  void mem_w8_unnotified(uint32_t a, uint8_t v) {
    writeGuestMemory<uint8_t, false>(a, v, psx::cpu::ExecutableWriteSource::MappedStore);
  }
  // A burst of bytes at `a` (a CD or module load), with one executable-write notification over it.
  void mem_write(uint32_t a, std::span<const uint8_t> bytes, psx::cpu::ExecutableWriteSource source);
  // A NUL-terminated guest string into `out`, at most cap-1 bytes, always terminated.
  void readCString(uint32_t address, char *out, size_t cap);
  // The guest bytes at `address` into `out`; one copy when they are guest storage.
  void readBytes(uint32_t address, std::span<std::byte> out);

  // Folds pending peripheral edges into I_STAT, then reads it.
  uint32_t irqStatLatch();
  // Latches `bit` in I_STAT and arms PW_IRQ.
  void raiseInterrupt(IrqBit bit);
  // I_STAT & I_MASK, after latching.
  uint32_t irqPendingEnabled();
  bool irqPendingEnabled(IrqBit bit);

  // Logs every GPR that points at a printable string in mapped RAM, for the unmapped-access report.
  void dumpStringishRegs();

private:
  psx::cpu::Gte gte_{*this};
  std::unique_ptr<psx::gpu::GpuDevice> gpuDevice_;
  std::unique_ptr<psx::cpu::ExecutionControl> executionControl_;
  std::unique_ptr<psx::cpu::ImageCatalog> imageCatalog_;
  std::unique_ptr<psx::cpu::GuestExecutor> executor_;
  std::unique_ptr<psx::cpu::NativeDispatcher> nativeDispatcher_;
  std::unique_ptr<uint8_t[]> titleData_;
  uint32_t titleDataBytes_ = 0;
  TitleData titleDataKind_ = TitleData::Rebuilt;
  // RAM is mirrored four times through the low 8 MiB; Spider-Man's stack lives in the top mirror.
  uint8_t *host_ptr(GuestSpan span) {
    const uint32_t p = psx::physical(span.address);
    if (const std::optional<uint32_t> offset = psx::mainRamOffset(p)) {
      return *offset + span.bytes <= psx::kMainRamBytes ? &ram[*offset] : nullptr;
    }
    if (p >= psx::kScratchpadPhysicalBase && p + span.bytes <= psx::kScratchpadPhysicalBase + psx::kScratchpadBytes) {
      return &scratch[p - psx::kScratchpadPhysicalBase];
    }
    if (p >= psx::kExpansion1PhysicalBase && p + span.bytes <= psx::kExpansion1PhysicalBase + titleDataBytes_) {
      return &titleData_[p - psx::kExpansion1PhysicalBase];
    }
    return nullptr;
  }
  template <class Value> Value load(uint32_t a) {
    constexpr auto width = static_cast<uint32_t>(sizeof(Value));
    if (const uint8_t *p = host_ptr({a, width})) {
      Value value;
      std::memcpy(&value, p, width);
      return value;
    }
    return static_cast<Value>(deviceRead(a, width));
  }
  uint32_t io_read(uint32_t a, uint32_t bytes);
  void io_write(uint32_t a, uint32_t v, uint32_t bytes);
  // Every unmapped access, native or translated, passes here so the differential journal sees it.
  uint32_t deviceRead(uint32_t a, uint32_t bytes);
  void deviceWrite(uint32_t a, uint32_t v, uint32_t bytes);
  // The bookkeeping of one store into guest storage at `p` (null for a device); false when the write rollback will put
  // it back, so it names no writer and changes no code.
  [[gnu::always_inline]] bool bookStore(uint8_t *p, GuestSpan store) {
    // Inside a replay the forget goes back with the store.
    vertexPlaces.forget(store.address, store.bytes);
    // A store every open run keeps outlives them, so it is booked as any other.
    if (p && writeRollback.armed() && !writeRollback.note(p, store.bytes)) {
      return false;
    }
    // Packet-pool store attribution for `debug otattr`.
    rsub.otAttr.trackStore(this, store);
    owners.noteStore(store);
    return true;
  }
  template <class Value, bool NotifyExecutable = true>
  void writeGuestMemory(uint32_t a, Value v, psx::cpu::ExecutableWriteSource source) {
    putGuestMemory<Value, NotifyExecutable>(a, v, source);
  }
  template <class Value, bool NotifyExecutable>
  [[gnu::always_inline]] void putGuestMemory(uint32_t a, Value v, psx::cpu::ExecutableWriteSource source) {
    constexpr auto width = static_cast<uint32_t>(sizeof(Value));
    uint8_t *p = host_ptr({a, width});
    if (storeWatch.armed()) {
      storeWatch.observe(*this, {a, static_cast<uint32_t>(v), width});
    }
    const bool booked = bookStore(p, {a, width});
    if (!p) {
      deviceWrite(a, v, width);
      return;
    }
    std::memcpy(p, &v, width);
    if constexpr (NotifyExecutable) {
      if (booked && executor_->storeReachesCode(a, width)) {
        psx::cpu::notifyExecutableWrite(*this, {a, a + width}, source);
      }
    }
  }

  // The DMA0/DMA1 ping-pong around the decoder; a start that cannot complete stays pending.
  void mdec_dma_pump();
  bool mdecStallReported_ = false;
  uint32_t mdecDeferNote_ = 0; // last traced deferral (reason<<24 | count), so a poll loop logs once
  std::array<uint32_t, 0x10000> dmaBuffer_{};
  lucent::Channel spuDmaChannel_{"spudma"};
};

#endif // __cplusplus
