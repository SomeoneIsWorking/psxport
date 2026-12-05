// gp0_record_tap.h — appends each GP0 command the GPU device executes to the FrameRecord.
#pragma once

#include "device_vram.h"
#include "frame_record.h"
#include "gp0_draw_state.h"
#include "gp0_primitive_decode.h"
#include "owner_ledger.h"
#include "vertex_places.h"
#include "vram_mirror.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace psx::gpu {

// gpu.c after a step that consumed no draw word: GP1, GPUREAD, GPUSTAT, a state load.
struct DeviceProbe {
  bool idle = false;    // no command in progress and an empty FIFO
  bool reading = false; // a VRAM read (GP0 C0) still has words to send
  Gp0DrawRegisters draw;
};

// Where a GP0 word came from: its guest address (0 when it came from no packet) and the writer of the packet it
// belongs to.
struct Gp0Origin {
  std::uint32_t sourceAddress = 0;
  std::uint32_t packet = 0; // guest address of the ordering-table packet carrying the word, 0 when none
  present::OwnerHandle owner = present::kNoOwner;
  std::optional<cpu::NotedPlace> place; // where a draw site stored this word's vertex (VertexPlaces)
};

// Frames the GP0 word stream exactly as gpu.c's ProcessFIFO does and decodes each command with Gp0Command. Draws go
// to the record alone; gpu.c gets every other word and keeps the registers, GPUSTAT and the CPU side's VRAM.
// The tap as a machine state carries it: the next sequences and, when the tap stood between packets with its record
// complete, the record in progress.
struct TapResume {
  std::uint64_t recordSequence = 0;
  std::uint64_t nextSequence = 1;
  std::uint32_t clutCacheTag = 0xFFFFFFFFu;
  std::array<std::uint16_t, 256> clutCache{};
  std::optional<present::FrameRecord> record;
};

class Gp0RecordTap {
public:
  // `vram` answers CLUT loads: the mirror with drawn pixels resolved.
  Gp0RecordTap(VramMirror &mirror, VramReader &vram);

  // True when gpu.c takes `word`: everything but draw words, and every word while unsynced.
  bool onGp0(std::uint32_t word, const Gp0Origin &origin);
  // The rect a VRAM read (GP0 C0) just started on, once: gpu.c answers it from its VRAM, which holds no draws.
  std::optional<VramRect> takeReadRect() {
    return std::exchange(readRect_, std::nullopt);
  }
  // The texpage a textured polygon just set, once: gpu.c's SetTPage, which GPUSTAT shows.
  std::optional<std::uint16_t> takePolygonTexPage() {
    return std::exchange(polygonTexPage_, std::nullopt);
  }
  void noteDrawEntry(std::uint32_t field) {
    record_.markDrawEntry(field);
  }
  void noteSectionEntry(std::uint32_t field) {
    record_.markSectionEntry(field);
  }
  // Places a host read-back declaration at this point of the record.
  void declareReadBack(const present::ReadBackTexture &texture) {
    record_.append(texture);
  }
  // The walk reached `slot` of a table walked high to low when `descending`, under `state`, or left
  // every named table (nullopt).
  void enterSlot(const std::optional<present::OtSlot> &slot, bool descending, const present::RecordDrawState &state);
  // One DrawOTag walk from `head` starts under `state`, or ends.
  void beginChain(std::uint32_t head, const present::RecordDrawState &state) {
    record_.beginChain(head, state);
  }
  void endChain() {
    record_.endChain();
  }
  // A device step that consumed no GP0 word: GP1, GPUREAD, GPUSTAT.
  void onDeviceStep(const DeviceProbe &probe);
  // GP1(00): gpu.c GPU_SoftReset, which also invalidates the texture cache.
  void onSoftReset();
  // GP1(00) or GP1(01): the device dropped its FIFO and any command in progress.
  void onCommandReset(const DeviceProbe &probe);
  // The device's whole state was replaced; nothing recorded so far describes it.
  void onStateReplaced(const DeviceProbe &probe);
  void save(psx::platform::BlobWriter &out) const;
  static bool read(psx::platform::BlobReader &in, TapResume &resume, std::string &error);
  // After onStateReplaced and the mirror's seed: the saved sequences, and the saved record in progress when the device
  // is idle, its writes replayed into the mirror.
  void resume(TapResume &&resume);

  // The record being built since the last seal.
  [[nodiscard]] const present::FrameRecord &inProgress() const {
    return record_;
  }
  // Seals the current record into `into` and starts the next in `into`'s old storage.
  void seal(present::FrameRecord &into);

private:
  // Host: inside a host entry's words (HostEntryWords), which the device runs as NOPs.
  enum class Mode : std::uint8_t { Command, QuadTail, PolyLine, Upload, Read, Host };

  void executeCommand();
  void recordPolygon();
  void finishQuad();
  void recordLineSegment(const present::RecordVertex &from, const present::RecordVertex &to, bool gouraud, bool semi);
  void recordSprite();
  // False when `word` neither starts nor continues a host entry, which a cut-short one drops.
  bool consumeHostWord(std::uint32_t word);
  void consumeUploadWord(std::uint32_t word);
  void consumePolyLineWord(std::uint32_t word);
  void resyncIfIdle(const DeviceProbe &probe);
  // The pixels of the upload in progress not yet recorded, as uploads of whole rows and row parts.
  void flushUpload();
  // The CLUT `clutWord` selects, as the device's cache holds it.
  std::uint32_t captureClut(std::uint16_t clutWord);
  // gpu.c Update_CLUT_Cache: the cache holds `tag`'s entries, read from VRAM when it held another.
  void loadClutCache(std::uint32_t tag);
  [[noreturn]] void desync(const char *why) const;
  void resetFraming();
  // The record in progress's uploads, fills, copies and draws into the mirror, as recording them did.
  void replayWrites();
  // The packet's writer and command onto `primitive`, with its slot.
  void stampPacket(present::DrawPrimitive &primitive);
  // Keeps the place of the word about to join words_.
  void notePlace(const Gp0Origin &origin);
  // Vertex `v` of `primitive` decoded from words_[position], as written, placed where it was stored.
  void placeVertex(present::DrawPrimitive &primitive, int v, present::RecordVertex vertex, std::size_t position) const;
  // words_ with the place of each.
  [[nodiscard]] PacketView placedWords() const;
  // The draw site that stored every placed word of words_, 0 when they differ or none is placed.
  [[nodiscard]] std::uint32_t placingSite() const;
  // The draw site that stored words_[i], 0 when it is not placed.
  [[nodiscard]] std::uint32_t wordSite(std::size_t i) const {
    return i < places_.size() && places_[i] ? placingSites_[i] : 0u;
  }

  std::uint64_t nextSequence_ = 1; // 0 is the presenter's empty record
  present::FrameRecord record_;
  present::PlaceWeld weld_;
  bool synced_ = true;

  Mode mode_ = Mode::Command;
  std::vector<std::uint32_t> words_;
  std::vector<std::uint32_t> host_;
  std::array<gte::WordPlace, 16> places_{};      // of words_ by index
  std::array<std::uint32_t, 16> placingSites_{}; // the draw site that stored each, 0 for none
  unsigned need_ = 0;
  std::uint32_t packetSource_ = 0;
  std::uint32_t packetNode_ = 0;
  present::OwnerHandle packetOwner_ = present::kNoOwner;
  std::uint8_t packetCommand_ = 0;
  std::optional<present::OtSlot> slot_;
  bool forwarding_ = false; // the command being framed goes to gpu.c
  std::optional<VramRect> readRect_;
  std::optional<std::uint16_t> polygonTexPage_;

  // A quad's first triangle, kept for its second.
  std::uint32_t quadOpcode_ = 0;
  // The previous point of a poly-line.
  present::RecordVertex polyLinePoint_{};
  std::uint32_t polyLineSite_ = 0;      // the segment being recorded's
  std::uint32_t polyLinePointSite_ = 0; // the last point's
  std::uint32_t polyLineOpcode_ = 0;
  std::uint32_t polyLineSource_ = 0;
  present::OwnerHandle polyLineOwner_ = present::kNoOwner;
  std::uint32_t polyLineNode_ = 0;

  present::VramUpload upload_{};
  std::uint32_t uploadRemaining_ = 0;
  std::size_t uploadDone_ = 0;              // pixels of the upload in progress already recorded
  std::vector<std::uint16_t> uploadPixels_; // pixels received and not yet recorded

  VramMirror &mirror_; // VRAM as the commands decoded so far left it
  VramReader &vram_;
  Gp0DrawState drawState_;
  std::uint32_t lastCommand_ = 0; // the last command word executed

  // The record's last CLUT and its offset in the record.
  std::uint32_t clutTag_ = 0xFFFFFFFFu;
  std::uint32_t clutOffset_ = present::kNoClut;
  // gpu.c's CLUT cache (CLUT_Cache, CLUT_Cache_VB): reloaded from VRAM when a textured draw's tag differs, emptied only
  // by GP0(01), GP1(00) and power, so it outlives seals.
  std::array<std::uint16_t, 256> clutCache_{};
  std::uint32_t clutCacheTag_ = 0xFFFFFFFFu;
};

} // namespace psx::gpu
