// gp0_record_tap.h — appends each GP0 command the GPU device executes to the FrameRecord.
#pragma once

#include "device_vram.h"
#include "frame_record.h"
#include "gp0_draw_state.h"
#include "gp0_primitive_decode.h"
#include "gpu_registers.h"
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

// Where a GP0 word came from: its guest address (0 when it came from no packet) and the writer of the packet it
// belongs to.
struct Gp0Origin {
  std::uint32_t sourceAddress = 0;
  std::uint32_t packet = 0; // guest address of the ordering-table packet carrying the word, 0 when none
  present::OwnerHandle owner = present::kNoOwner;
  std::optional<cpu::PlacedWord> place; // where a draw site stored this word's vertex (VertexPlaces)
  bool marginsOnly = false;             // its packet's (PacketView::marginsOnly)
};

// A packet as the OT walk sends it: its words as drawn, its first word's guest address, its node, its writer, and
// where the places of its words are noted (none for words that carry no place). A host packet (HostPackets) has no
// guest address (0) and carries its own places, one per word, all `site`'s.
struct Gp0Packet {
  std::span<const std::uint32_t> words;
  std::uint32_t firstAddress = 0;
  std::uint32_t node = 0;
  present::OwnerHandle owner = present::kNoOwner;
  const cpu::VertexPlaces *places = nullptr;
  std::span<const gte::WordPlace> hostPlaces;
  std::uint32_t site = 0;
  bool marginsOnly = false;

  [[nodiscard]] std::uint32_t address(std::size_t i) const {
    return firstAddress != 0 ? firstAddress + (4u * static_cast<std::uint32_t>(i)) : 0u;
  }
  // Word `i` as onGp0 takes it. A moved vertex is no longer the word its draw site stored, so it keeps no place.
  [[nodiscard]] Gp0Origin origin(std::size_t i) const {
    Gp0Origin origin{.sourceAddress = address(i), .packet = node, .owner = owner, .marginsOnly = marginsOnly};
    if (!hostPlaces.empty()) {
      if (hostPlaces[i]) {
        origin.place = cpu::PlacedWord{.place = *hostPlaces[i], .site = site};
      }
    } else if (places != nullptr) {
      if (const cpu::PlacedWord *noted = places->find(address(i), words[i])) {
        origin.place = *noted;
      }
    }
    return origin;
  }
};

// Frames the GP0 word stream by each command's word count (psx-spx) and decodes it with Gp0Command: draws,
// fills, copies and uploads go to the record and the mirror, E1-E6 to the draw environment.
// The tap as a machine state carries it: the next sequences, the draw environment, the CLUT cache and, when its record
// is complete, the record in progress.
struct TapResume {
  std::uint64_t recordSequence = 0;
  std::uint64_t nextSequence = 1;
  std::array<std::uint32_t, 6> environment{};
  std::uint32_t clutCacheTag = 0xFFFFFFFFu;
  std::array<std::uint16_t, 256> clutCache{};
  std::optional<present::FrameRecord> record;
};

class Gp0RecordTap {
public:
  // `vram` answers CLUT loads: the mirror with drawn pixels resolved.
  Gp0RecordTap(VramMirror &mirror, VramReader &vram);

  void onGp0(std::uint32_t word, const Gp0Origin &origin);
  // `packet`'s words from the first, as onGp0 of each in turn would take them, each whole drawing, fill, copy or
  // environment command decoded once from the packet with places looked up only for its vertex (and copy) words. The
  // index of the first word not taken: the device sends it and the rest through onGp0.
  std::size_t onPacket(const Gp0Packet &packet);
  // The rect words of a VRAM read (GP0 C0) just framed, once: the device's read port answers it.
  std::optional<Gp0RectWords> takeReadRequest() {
    return std::exchange(readRequest_, std::nullopt);
  }
  // A GP0(1F) just framed, once.
  bool takeInterruptRequest() {
    return std::exchange(interruptRequest_, false);
  }
  // GPUSTAT bits 26 and 28 after the words so far.
  [[nodiscard]] Gp0FifoState fifo() const;
  // No command partly framed: a machine state can carry the tap.
  [[nodiscard]] bool betweenCommands() const {
    return mode_ == Mode::Command && words_.empty();
  }
  [[nodiscard]] const Gp0DrawRegisters &drawRegisters() const {
    return drawState_.registers();
  }
  // The GP1 side of the draw environment: GP1(09).
  void setControl(bool texDisableAllowed) {
    drawState_.setControl(texDisableAllowed);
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
  // Places a host recolour of displayed pixels at this point of the record; the pixels count as drawn.
  void recolour(const present::Recolour &recolour);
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
  // GP1(00): the draw environment cleared (psx-spx: as GP0(E1-E6) 0).
  void onSoftReset();
  // GP1(00) or GP1(01): the device dropped its FIFO and any command in progress.
  void onCommandReset();
  // The device's whole state was replaced; nothing recorded so far describes it.
  void onStateReplaced();
  // Between commands only (betweenCommands).
  void save(psx::platform::BlobWriter &out) const;
  static bool read(psx::platform::BlobReader &in, TapResume &resume, std::string &error);
  // After onStateReplaced and the mirror's seed: the saved sequences and draw environment under the GP1 side given,
  // and the saved record in progress, its writes replayed into the mirror.
  void resume(TapResume &&resume, bool texDisableAllowed);

  // The record being built since the last seal.
  [[nodiscard]] const present::FrameRecord &inProgress() const {
    return record_;
  }
  // Seals the current record into `into` and starts the next in `into`'s old storage.
  void seal(present::FrameRecord &into);

private:
  // Host: inside a host entry's words (HostEntryWords), which the device runs as NOPs.
  enum class Mode : std::uint8_t { Command, QuadTail, PolyLine, Upload, Host };

  void executeCommand();
  void recordPolygon();
  void finishQuad();
  void recordLineSegment(const present::RecordVertex &from, const present::RecordVertex &to, bool gouraud, bool semi);
  void recordSprite();
  // False when `word` neither starts nor continues a host entry, which a cut-short one drops.
  bool consumeHostWord(std::uint32_t word);
  void consumeUploadWord(std::uint32_t word);
  void consumePolyLineWord(std::uint32_t word);
  // The pixels of the upload in progress not yet recorded, as uploads of whole rows and row parts.
  void flushUpload();
  // The CLUT `clutWord` selects, as the device's cache holds it.
  std::uint32_t captureClut(std::uint16_t clutWord);
  // The cache holds `tag`'s entries, read from VRAM when it held another.
  void loadClutCache(std::uint32_t tag);
  [[noreturn]] void desync(const char *why) const;
  void resetFraming();
  // The record in progress's uploads, fills, copies and draws into the mirror, as recording them did.
  void replayWrites();
  // The packet's writer and command onto `primitive`, with its slot.
  void stampPacket(present::DrawPrimitive &primitive);
  // Keeps the place of the word about to join words_.
  void notePlace(const Gp0Origin &origin);
  // A word's place as a packet holds it, and the draw site that stored it; null and 0 for none.
  struct WordSource {
    const GtePlace *place = nullptr;
    std::uint32_t site = 0;
  };
  // words_ become `command`, each placed as `sources` says (as many as places_ holds).
  void takeCommand(std::span<const std::uint32_t> command, std::span<const WordSource> sources);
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
  bool packetMarginsOnly_ = false;
  std::optional<present::OtSlot> slot_;
  std::optional<Gp0RectWords> readRequest_;
  bool interruptRequest_ = false;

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
  bool polyLineMarginsOnly_ = false;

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
  // The GPU's CLUT cache: reloaded from VRAM when a textured draw's CLUT differs, emptied by GP0(01) and GP1(00/01)
  // (psx-spx; testprog `clut-drawn` shows a CLUT redrawn in place is not seen without GP0(01)), so it outlives seals.
  std::array<std::uint16_t, 256> clutCache_{};
  std::uint32_t clutCacheTag_ = 0xFFFFFFFFu;
};

} // namespace psx::gpu
