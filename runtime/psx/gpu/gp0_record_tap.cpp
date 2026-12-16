// gp0_record_tap.cpp — GP0 framing by psx-spx's command word counts, decoded into FrameRecord entries.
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
// GP0(1F): sets GPUSTAT bit 24.
constexpr std::uint8_t kInterruptOpcode = 0x1F;

unsigned vertexWords(const Gp0Command &command) {
  const Gp0PrimitiveFlags flags = command.flags();
  return 1u + (flags.textured ? 1u : 0u) + (flags.gouraud ? 1u : 0u);
}

// Words before a command runs. psx-spx: a quad is two triangles, vertices 1-3 then 2-4, so it runs after its third.
unsigned firstDispatchWords(std::uint32_t word) {
  const Gp0Command command(word);
  const auto full = Gp0Command::packetWordCount(word);
  if (command.isPolygon() && command.polygonVertexCount() == 4) {
    return full - vertexWords(command);
  }
  return full;
}

} // namespace

Gp0RecordTap::Gp0RecordTap(VramMirror &mirror, VramReader &vram)
    : record_(nextSequence_++, true), mirror_(mirror), vram_(vram) {}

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

Gp0FifoState Gp0RecordTap::fifo() const {
  switch (mode_) {
  case Mode::Upload:
    return {.idle = false, .readyForCommand = true};
  case Mode::QuadTail:
  case Mode::PolyLine:
    return {.idle = false, .readyForCommand = false};
  case Mode::Host:
    // The device runs host words as one-word NOPs.
    return {};
  case Mode::Command:
    break;
  }
  if (words_.empty()) {
    return {};
  }
  // psx-spx GPUSTAT bit 28: a polygon or line clears it right after its command word; other commands only while they
  // run, which here is never while their words arrive.
  const Gp0Command command(words_[0]);
  return {.idle = false, .readyForCommand = !command.isPolygon() && !command.isLineOrPolyLine()};
}

void Gp0RecordTap::onGp0(std::uint32_t word, const Gp0Origin &origin) {
  if (consumeHostWord(word)) {
    return;
  }
  switch (mode_) {
  case Mode::Host:
    return;
  case Mode::Upload:
    consumeUploadWord(word);
    return;
  case Mode::PolyLine:
    notePlace(origin);
    consumePolyLineWord(word);
    return;
  case Mode::QuadTail:
    notePlace(origin);
    words_.push_back(word);
    if (words_.size() == need_) {
      finishQuad();
    }
    return;
  case Mode::Command:
    break;
  }
  if (words_.empty()) {
    packetSource_ = origin.sourceAddress;
    packetNode_ = origin.packet;
    packetOwner_ = origin.owner;
    packetCommand_ = static_cast<std::uint8_t>(word >> 24);
    packetMarginsOnly_ = origin.marginsOnly;
    need_ = firstDispatchWords(word);
  }
  notePlace(origin);
  words_.push_back(word);
  if (words_.size() == need_) {
    executeCommand();
  }
}

void Gp0RecordTap::takeCommand(std::span<const std::uint32_t> command, std::span<const WordSource> sources) {
  words_.assign(command.begin(), command.end());
  for (std::size_t i = 0; i < sources.size(); ++i) {
    places_[i] = sources[i].place != nullptr ? gte::WordPlace(*sources[i].place) : std::nullopt;
    placingSites_[i] = sources[i].site;
  }
}

std::size_t Gp0RecordTap::onPacket(const Gp0Packet &packet) {
  const std::span<const std::uint32_t> words = packet.words;
  std::size_t at = 0;
  while (at < words.size() && mode_ == Mode::Command && words_.empty() && HostEntryWords::length(words[at]) == 0) {
    const Gp0Command command(words[at]);
    // Uploads, reads, interrupts and poly-lines keep the word path, which the device answers between words.
    const bool framed = (command.isDrawable() && !command.isPolyLine()) || command.isVramCopy() ||
                       command.opcode() == Gp0Opcode::FillRect || command.isDrawEnvironmentCommand() ||
                       command.isDiscardedNoOp();
    const std::size_t count = Gp0Command::packetWordCount(words[at]);
    if (!framed || at + count > words.size() || count > places_.size()) {
      break;
    }
    packetSource_ = packet.address(at);
    packetNode_ = packet.node;
    packetOwner_ = packet.owner;
    packetCommand_ = static_cast<std::uint8_t>(words[at] >> 24);
    packetMarginsOnly_ = packet.marginsOnly;
    const std::size_t first = firstDispatchWords(words[at]);
    const std::span<const std::uint32_t> commandWords = words.subspan(at, count);
    // Each word's place, looked up once for the whole command: a host packet's every word keeps its own, a guest
    // packet's only the words that may keep one (forEachPlacedWord).
    std::array<WordSource, std::tuple_size_v<decltype(places_)>> sources{};
    if (!packet.hostPlaces.empty()) {
      for (std::size_t i = 0; i < count; ++i) {
        if (const gte::WordPlace &place = packet.hostPlaces[at + i]) {
          sources[i] = {.place = &*place, .site = packet.site};
        }
      }
    } else if (packet.places != nullptr) {
      forEachPlacedWord(commandWords, [&](std::size_t i) {
        if (const cpu::PlacedWord *noted = packet.places->find(packet.address(at + i), commandWords[i])) {
          sources[i] = {.place = &noted->place, .site = noted->site};
        }
      });
    }
    takeCommand(commandWords.first(first), std::span(sources).first(first));
    executeCommand();
    if (mode_ == Mode::QuadTail) {
      takeCommand(commandWords.subspan(first), std::span(sources).subspan(first, count - first));
      finishQuad();
    }
    at += count;
  }
  return at;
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

void Gp0RecordTap::onSoftReset() {
  clutCacheTag_ = kInvalidClutTag;
  drawState_.softReset();
}

void Gp0RecordTap::onCommandReset() {
  if (mode_ == Mode::Upload) {
    // The device kept the pixels it already wrote.
    flushUpload();
  }
  resetFraming();
  clutTag_ = kInvalidClutTag;
  // psx-spx GP1(01): resets the command buffer and the CLUT cache.
  clutCacheTag_ = kInvalidClutTag;
}

void Gp0RecordTap::onStateReplaced() {
  record_.markIncomplete();
  resetFraming();
  clutTag_ = kInvalidClutTag;
  // The state carries the cache and the environment (resume).
  clutCacheTag_ = kInvalidClutTag;
}

void Gp0RecordTap::save(psx::platform::BlobWriter &out) const {
  out.u64(record_.sequence());
  out.u64(nextSequence_);
  for (const std::uint32_t word : drawState_.environmentWords()) {
    out.u32(word);
  }
  out.u32(clutCacheTag_);
  for (const std::uint16_t entry : clutCache_) {
    out.u16(entry);
  }
  const bool resumable = record_.complete();
  out.boolean(resumable);
  if (resumable) {
    record_.save(out);
  }
}

bool Gp0RecordTap::read(psx::platform::BlobReader &in, TapResume &resume, std::string &error) {
  resume.recordSequence = in.u64();
  resume.nextSequence = in.u64();
  for (std::uint32_t &word : resume.environment) {
    word = in.u32();
  }
  resume.clutCacheTag = in.u32();
  for (std::uint16_t &entry : resume.clutCache) {
    entry = in.u16();
  }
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
  if (record.sequence() != resume.recordSequence) {
    error = "record tap: the record in progress does not decode";
    return false;
  }
  return true;
}

void Gp0RecordTap::resume(TapResume &&resume, bool texDisableAllowed) {
  nextSequence_ = resume.nextSequence;
  drawState_.restore(resume.environment, texDisableAllowed);
  clutCacheTag_ = resume.clutCacheTag;
  clutCache_ = resume.clutCache;
  if (resume.record) {
    record_ = std::move(*resume.record);
    replayWrites();
    return;
  }
  record_.reset(resume.recordSequence, false);
}

void Gp0RecordTap::replayWrites() {
  for (const present::RecordEntry &entry : record_.entries()) {
    if (const auto *primitive = std::get_if<present::DrawPrimitive>(&entry)) {
      mirror_.drew(drawBounds(*primitive));
    } else if (const auto *fill = std::get_if<present::VramFill>(&entry)) {
      mirror_.fill(*fill);
    } else if (const auto *copy = std::get_if<present::VramCopy>(&entry)) {
      mirror_.copy(*copy);
    } else if (const auto *upload = std::get_if<present::VramUpload>(&entry)) {
      mirror_.upload(*upload, record_.pixels(*upload));
    } else if (const auto *recolour = std::get_if<present::Recolour>(&entry)) {
      mirror_.drew(clampedVramRect({recolour->x, recolour->y, recolour->width, recolour->height}));
    }
  }
}

void Gp0RecordTap::recolour(const present::Recolour &recolour) {
  record_.append(recolour);
  mirror_.drew(clampedVramRect({recolour.x, recolour.y, recolour.width, recolour.height}));
}

void Gp0RecordTap::seal(present::FrameRecord &into) {
  if (mode_ == Mode::Upload) {
    // The pixels so far land in this record; the rest of the upload in the next.
    flushUpload();
  }
  std::swap(into, record_);
  mirror_.sealed();
  weld_.weld(into);
  record_.reset(nextSequence_++, true);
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
  if (!packetMarginsOnly_) {
    mirror_.drew(drawBounds(primitive));
  }
  primitive.marginsOnly = packetMarginsOnly_;
  primitive.slot = slot_;
  primitive.packet = packetNode_;
  primitive.owner = packetOwner_;
  primitive.command = packetCommand_;
}

std::uint32_t Gp0RecordTap::captureClut(std::uint16_t clutWord) {
  const int texMode = drawState_.state().texMode;
  if (texMode >= 2) {
    return present::kNoClut;
  }
  // psx-spx CLUT attribute: X/16 in bits 0-5, Y in 6-14, bit 15 unused; the cache also keys on the depth.
  const std::uint32_t tag = (clutWord & 0x7FFFu) | (static_cast<std::uint32_t>(texMode) << 16);
  loadClutCache(tag);
  if (tag != clutTag_ || clutOffset_ == present::kNoClut) {
    clutOffset_ = record_.appendClut(std::span(clutCache_).first(clutEntryCount(static_cast<TexDepth>(texMode))));
    clutTag_ = tag;
  }
  return clutOffset_;
}

void Gp0RecordTap::loadClutCache(std::uint32_t tag) {
  if (tag == clutCacheTag_) {
    return;
  }
  const std::size_t count = clutEntryCount(static_cast<TexDepth>(tag >> 16u));
  const int x = static_cast<int>(tag & 0x3Fu) * 16;
  const int y = static_cast<int>((tag >> 6u) & 0x1FFu);
  const VramRect rect{x, y, static_cast<int>(count), 1};
  vram_.read(rect, std::span(clutCache_).first(count));
  clutCacheTag_ = tag;
}

void Gp0RecordTap::executeCommand() {
  const Gp0Command command(words_[0]);
  lastCommand_ = words_[0];
  drawState_.execute(words_);
  if (command.isPolygon()) {
    recordPolygon();
    if (command.polygonVertexCount() == 4) {
      quadOpcode_ = words_[0];
      mode_ = Mode::QuadTail;
      need_ = vertexWords(command);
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
    recordLineSegment(from, to, gouraud, command.flags().semiTransparent);
    if (command.isPolyLine()) {
      mode_ = Mode::PolyLine;
      polyLinePoint_ = to;
      polyLineOpcode_ = words_[0];
      polyLineSource_ = packetSource_;
      polyLineOwner_ = packetOwner_;
      polyLineNode_ = packetNode_;
      polyLineMarginsOnly_ = packetMarginsOnly_;
      need_ = gouraud ? 2u : 1u;
    }
    words_.clear();
    return;
  }
  if (command.isRectangleOrSprite()) {
    recordSprite();
    words_.clear();
    return;
  }
  if (command.opcodeByte() == static_cast<std::uint8_t>(Gp0Opcode::FillRect)) {
    const present::VramFill fill = decodeFill(words_);
    mirror_.fill(fill);
    record_.append(fill);
    words_.clear();
    return;
  }
  if (command.isVramCopy()) {
    present::VramCopy copy = decodeCopy(placedWords(), drawState_.state());
    copy.slot = slot_;
    mirror_.copy(copy);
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
    mode_ = Mode::Upload;
    words_.clear();
    return;
  }
  if (command.isVramToCpuRead()) {
    readRequest_ = Gp0RectWords{words_[1], words_[2]};
    words_.clear();
    return;
  }
  if (command.opcodeByte() == kInterruptOpcode) {
    interruptRequest_ = true;
  }
  if (command.opcode() == Gp0Opcode::ClearCache) {
    clutTag_ = kInvalidClutTag;
    clutCacheTag_ = kInvalidClutTag;
  }
  words_.clear();
}

void Gp0RecordTap::recordPolygon() {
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
    primitive.clutOffset = captureClut(primitive.clutWord);
  }
  stampPacket(primitive);
  record_.append(primitive);
}

void Gp0RecordTap::finishQuad() {
  const Gp0Command command(quadOpcode_);
  const Gp0PrimitiveFlags flags = command.flags();
  present::RecordEntry *last = record_.last();
  auto *primitive = last != nullptr ? std::get_if<present::DrawPrimitive>(last) : nullptr;
  if (primitive != nullptr && primitive->kind == present::PrimitiveKind::Polygon && primitive->vertexCount == 3) {
    std::size_t index = 0;
    const std::size_t position = polygonPositionWord(index, flags, false);
    placeVertex(*primitive, 3, polygonVertex(words_, index, flags, primitive->vertices[0], false), position);
    drawState_.offset(primitive->vertices[3]);
    primitive->vertexCount = 4;
  }
  mode_ = Mode::Command;
  words_.clear();
}

void Gp0RecordTap::recordLineSegment(const present::RecordVertex &from,
                                     const present::RecordVertex &to,
                                     bool gouraud,
                                     bool semi) {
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
}

void Gp0RecordTap::consumePolyLineWord(std::uint32_t word) {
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
  packetSource_ = polyLineSource_;
  packetOwner_ = polyLineOwner_;
  packetNode_ = polyLineNode_;
  packetMarginsOnly_ = polyLineMarginsOnly_;
  packetCommand_ = static_cast<std::uint8_t>(polyLineOpcode_ >> 24);
  recordLineSegment(polyLinePoint_, to, gouraud, command.flags().semiTransparent);
  polyLinePoint_ = to;
  words_.clear();
}

void Gp0RecordTap::recordSprite() {
  std::optional<present::DrawPrimitive> decoded = decodePacketPrimitive(placedWords());
  if (!decoded) {
    desync("a sprite packet that does not decode");
  }
  present::DrawPrimitive &primitive = *decoded;
  primitive.sourceAddress = packetSource_;
  primitive.site = placingSite();
  drawState_.apply(primitive);
  if (primitive.textured) {
    primitive.clutOffset = captureClut(primitive.clutWord);
  }
  stampPacket(primitive);
  record_.append(primitive);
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
