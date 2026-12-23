// gp0_primitive_decode.h — a GP0 draw packet's words to a record primitive, shared by the record tap
// and by producer renders that build packets in host memory.
#pragma once

#include "frame_record.h"
#include "gp0_command.h"
#include "projected_vertex.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace psx::gpu {

present::RecordVertex colourVertex(std::uint32_t colourWord);
// The word holding the position of the polygon vertex polygonVertex reads at `index`.
std::size_t polygonPositionWord(std::size_t index, const Gp0PrimitiveFlags &flags, bool isFirst);
// `visit(index)` for each word of the whole command at `words[0]` that holds a vertex position: a polygon's, a
// line's two ends, a sprite's corner; none for a poly-line or any other command.
template <class Visit> void forEachVertexWord(const Gp0Command &command, Visit &&visit) {
  if (command.isRectangleOrSprite()) {
    visit(std::size_t{1});
    return;
  }
  if (command.isPolyLine() || !(command.isPolygon() || command.isLineOrPolyLine())) {
    return;
  }
  const Gp0PrimitiveFlags flags = command.flags();
  const int vertices = command.isPolygon() ? command.polygonVertexCount() : 2;
  // A line carries no texture word; its shaded ends are laid out as a polygon's.
  const bool textured = command.isPolygon() && flags.textured;
  std::size_t index = 0;
  for (int v = 0; v < vertices; ++v) {
    const std::size_t position = polygonPositionWord(index, flags, v == 0);
    visit(position);
    index = position + 1 + (textured ? 1u : 0u);
  }
}
// `visit(index)` for each word of `words`, GP0 commands from the first, that may keep a place: vertex words, a VRAM
// copy's rect words (decodeCopy), every word of a poly-line and every word past the last whole command.
template <class Visit> void forEachPlacedWord(std::span<const std::uint32_t> words, Visit &&visit) {
  std::size_t at = 0;
  while (at < words.size()) {
    const Gp0Command command(words[at]);
    const std::size_t count = Gp0Command::packetWordCount(words[at]);
    if (command.isPolyLine() || at + count > words.size()) {
      break;
    }
    if (command.isVramCopy()) {
      for (std::size_t word = 1; word < count; ++word) {
        visit(at + word);
      }
    }
    forEachVertexWord(command, [&](std::size_t word) {
      visit(at + word);
    });
    at += count;
  }
  for (; at < words.size(); ++at) {
    visit(at);
  }
}
// Every vertex position of the GP0 commands in `words` moved `dx` columns, as the halfword add a guest store makes, and
// a drawing area marked as standing at the drawn picture's edge on that side (Gp0Command::drawAreaEdge);
// false, with `words` untouched, when they end inside a command or a poly-line without its terminator.
bool moveVerticesX(std::span<std::uint32_t> words, int dx);
// The columns [left, right) everything the GP0 commands in `words` draw covers, before the draw offset; empty for
// commands that draw nothing.
struct PacketColumns {
  int left = INT_MAX;
  int right = INT_MIN;

  [[nodiscard]] bool empty() const {
    return left >= right;
  }
  void include(int first, int end) {
    left = std::min(left, first);
    right = std::max(right, end);
  }
};
PacketColumns packetColumns(std::span<const std::uint32_t> words);
// The polygon vertex at `words[index]`, advancing `index`; a flat polygon's later vertices take
// `first`'s colour. Position is as written, before the draw offset.
present::RecordVertex polygonVertex(std::span<const std::uint32_t> words,
                                    std::size_t &index,
                                    const Gp0PrimitiveFlags &flags,
                                    const present::RecordVertex &first,
                                    bool isFirst);
// A texpage attribute into texture page, texture mode and blend mode.
void applyTexPageAttribute(present::RecordDrawState &state, std::uint16_t attribute);

// A textured polygon's attributes: the CLUT (high bit dropped, as the GPU does) with vertex 0's UV, the texpage with
// vertex 1's.
struct PolygonTexture {
  std::uint16_t clut = 0;
  std::uint16_t texPage = 0;
};
PolygonTexture polygonTexture(std::span<const std::uint32_t> words);

// A packet's words, and the place of the vertex stored into each: one per word, or none at all for words that
// carry no place (the guest's GP0 stream). `marginsOnly`: a host packet drawn only in a canvas's margins, never into
// VRAM or a crop canvas, so it cannot change the guest's own picture.
struct PacketView {
  std::span<const std::uint32_t> words;
  std::span<const gte::WordPlace> places;
  bool marginsOnly = false;
};

// A packet a producer builds in its own storage, keeping the place of each vertex stored into it.
template <std::size_t Count> class PacketBuffer {
public:
  PacketBuffer() = default;
  // `words` copied in, none of them a placed vertex.
  explicit PacketBuffer(std::span<const std::uint32_t, Count> words) {
    std::ranges::copy(words, words_.begin());
  }
  void store(std::size_t index, std::uint32_t word) {
    words_[index] = word;
    places_[index].reset();
  }
  void storeVertex(std::size_t index, const gte::ProjectedVertex &vertex) {
    words_[index] = vertex.word();
    places_[index] = vertex.place();
  }
  [[nodiscard]] std::uint32_t word(std::size_t index) const {
    return words_[index];
  }
  [[nodiscard]] PacketView view() const {
    return {words_, places_};
  }

private:
  std::array<std::uint32_t, Count> words_{};
  std::array<gte::WordPlace, Count> places_{};
};

// The vertex of a poly-line point after `previous`: its colour from the word at `colourWord` (a gouraud line's),
// or `previous`'s, and its position and place from the word at `positionWord`.
present::RecordVertex polyLinePoint(PacketView packet,
                                    std::size_t colourWord,
                                    std::size_t positionWord,
                                    const present::RecordVertex &previous);
// The first two points of a line packet (not a poly-line), position as written, before the draw offset, with their
// places; a flat line's ends share the first colour.
void decodePlacedLineEnds(PacketView packet, present::RecordVertex &from, present::RecordVertex &to);
// A line primitive of `command` from `from` to `to`, as the record tap records each segment.
present::DrawPrimitive
lineSegment(const Gp0Command &command, const present::RecordVertex &from, const present::RecordVertex &to);

// Each segment of a poly-line packet as written, before the draw offset, first to last, through
// `segment(DrawPrimitive)`; false, having emitted the segments before it, when the packet ends before its
// terminator.
template <class Segment> bool decodePolyLine(PacketView packet, Segment &&segment) {
  const std::span<const std::uint32_t> words = packet.words;
  const Gp0Command command(words[0]);
  const bool gouraud = command.flags().gouraud;
  const std::size_t stride = gouraud ? 2u : 1u;
  const std::size_t third = gouraud ? 4u : 3u; // the word after the first two points
  if (words.size() < third) {
    return false;
  }
  present::RecordVertex from;
  present::RecordVertex to;
  decodePlacedLineEnds(packet, from, to);
  segment(lineSegment(command, from, to));
  for (std::size_t index = third; index < words.size(); index += stride) {
    if (Gp0Command::isPolyLineTerminator(words[index])) {
      return true;
    }
    if (index + stride > words.size()) {
      return false;
    }
    const present::RecordVertex next = polyLinePoint(packet, index, index + stride - 1u, to);
    segment(lineSegment(command, to, next));
    to = next;
  }
  return false;
}

// GP0(02) at its 16-pixel-aligned rect.
present::VramFill decodeFill(std::span<const std::uint32_t> words);
// GP0(80) drawn under `state`, placed past its whole pixels where its words kept a place; no key, slot or owner.
present::VramCopy decodeCopy(PacketView packet, const present::RecordDrawState &state);
// `vertex`, decoded before the draw offset from a word stored with `place`, takes its depth and, within two pixels of
// its whole pixel, its offset past it; farther, the GPU wrapped the word and the vertex keeps its pixel.
void applyPlace(present::RecordVertex &vertex, const GtePlace &place);

// One polygon or sprite packet as written, before the draw offset: positions, colours, UVs, and for a
// textured polygon its texpage and CLUT attributes. A sprite's or line's texture page and blend mode are the
// draw environment's. A vertex stored with a place lies that far past its whole pixel (subX/subY).
// Nullopt for any other command, and for a poly-line.
std::optional<present::DrawPrimitive> decodePacketPrimitive(PacketView packet);

} // namespace psx::gpu

namespace psx::present {

// The draw mode GP0(E1) packets set, in submission order. A textured polygon carries its own texpage;
// every other primitive is drawn under the last mode set.
class DrawModeTracker {
public:
  // True when `words` is a GP0(E1) packet, which then sets the mode.
  bool take(std::span<const std::uint32_t> words);
  void apply(DrawPrimitive &primitive) const;

private:
  std::uint16_t attribute_ = 0;
};

} // namespace psx::present
