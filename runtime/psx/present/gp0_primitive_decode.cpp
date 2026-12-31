// gp0_primitive_decode.cpp — GP0 draw packet decoding.
#include "gp0_primitive_decode.h"

#include "record_geometry.h"
#include "vram_pixel.h"

#include <algorithm>
#include <cmath>
#include <lucent/log.h>
#include <tuple>
#include <utility>

namespace psx::gpu {
namespace {

// Where the GTE's screen words saturate.
constexpr float kScreenLow = -1024.0f;
constexpr float kScreenHigh = 1023.0f;
// The farthest a place is drawn from the picture: the triangle setup's fixed point holds it at every scale.
constexpr float kFarthest = 16384.0f;

// A vertex word's 11 bits.
constexpr float kWordRange = 2048.0f;

// A place lies within one rounding of its whole pixel each way; farther, the GPU wrapped the 11-bit word.
bool placesWhole(int whole, float place) {
  return std::abs(place - static_cast<float>(whole)) < 2.0f;
}

// The same for a word that wrapped: its place lies whole turns of its 11 bits away.
bool placesWrapped(int whole, float place) {
  return std::abs(std::remainder(place - static_cast<float>(whole), kWordRange)) < 2.0f;
}

// The vertex decoded from the word at `word` takes the place stored there.
void place(present::RecordVertex &vertex, const PacketView &packet, std::size_t word) {
  if (word >= packet.places.size()) {
    return;
  }
  if (const gte::WordPlace &at = packet.places[word]) {
    applyPlace(vertex, *at);
  }
}

// A line packet's two ends from its words alone; a flat line's ends share the first colour.
void decodeLineEnds(std::span<const std::uint32_t> words, present::RecordVertex &from, present::RecordVertex &to) {
  const bool gouraud = Gp0Command(words[0]).flags().gouraud;
  from = colourVertex(words[0]);
  const Gp0VertexPos p0 = Gp0Command(words[1]).vertexPos();
  from.x = p0.x;
  from.y = p0.y;
  to = gouraud ? colourVertex(words[2]) : from;
  const Gp0VertexPos p1 = Gp0Command(words[gouraud ? 3 : 2]).vertexPos();
  to.x = p1.x;
  to.y = p1.y;
}

// Calls `command(at, length)` for each GP0 command in `words` and `point(at)` for each position word of a poly-line;
// false when they end inside a command or a poly-line without its terminator.
template <class Command, class Point>
bool walkPacket(std::span<const std::uint32_t> words, Command &&command, Point &&point) {
  for (std::size_t at = 0; at < words.size();) {
    const Gp0Command head(words[at]);
    if (!head.isPolyLine()) {
      const std::size_t length = Gp0Command::packetWordCount(words[at]);
      if (at + length > words.size()) {
        return false;
      }
      command(at, length);
      at += length;
      continue;
    }
    // Colour, point, then a point per word (flat) or a colour and point per pair (shaded), up to the terminator.
    const bool gouraud = head.flags().gouraud;
    std::size_t word = 1;
    bool terminated = false;
    for (; at + word < words.size(); ++word) {
      if (Gp0Command::isPolyLineTerminatorSlot(static_cast<unsigned>(word), gouraud) &&
          Gp0Command::isPolyLineTerminator(words[at + word])) {
        terminated = true;
        break;
      }
      if (!gouraud || (word & 1u) != 0u) {
        point(at + word);
      }
    }
    if (!terminated) {
      return false;
    }
    at += word + 1;
  }
  return true;
}

} // namespace

void applyPlace(present::RecordVertex &vertex, const GtePlace &place) {
  vertex.depth = place.z;
  vertex.back = place.back;
  vertex.model = place.model;
  vertex.nearer = place.nearer;
  vertex.subU = place.u;
  vertex.subV = place.v;
  vertex.placed = place.placed != 0;
  // A word stops at the GTE's screen limits, or wrapped when a packet was moved past them; the corner of a projection
  // is drawn where it lies.
  float x = std::clamp(place.x, kScreenLow, kScreenHigh);
  float y = std::clamp(place.y, kScreenLow, kScreenHigh);
  const bool projected = place.focal > 0.0f && place.z > (place.placed != 0 ? 0.0f : place.focal * 0.5f);
  const auto fits = [projected](int whole, float limited, float at) {
    return placesWhole(whole, limited) || (projected && placesWrapped(whole, at));
  };
  if (!fits(vertex.x, x, place.x) || !fits(vertex.y, y, place.y)) {
    return;
  }
  vertex.focal = place.focal;
  if (projected) {
    x = std::clamp(place.x, -kFarthest, kFarthest);
    y = std::clamp(place.y, -kFarthest, kFarthest);
  }
  vertex.subX = x - static_cast<float>(vertex.x);
  vertex.subY = y - static_cast<float>(vertex.y);
  vertex.centreX = place.centreX;
  vertex.centreY = place.centreY;
}

present::RecordVertex colourVertex(std::uint32_t colourWord) {
  const Gp0Colour colour = Gp0Command(colourWord).colour();
  present::RecordVertex vertex;
  vertex.r = colour.red;
  vertex.g = colour.green;
  vertex.b = colour.blue;
  return vertex;
}

std::size_t polygonPositionWord(std::size_t index, const Gp0PrimitiveFlags &flags, bool isFirst) {
  return index + ((isFirst || flags.gouraud) ? 1u : 0u);
}

bool moveVerticesX(std::span<std::uint32_t> words, int dx) {
  // Positions first, so a refused packet is left as it was.
  std::array<std::size_t, 256> positions{};
  std::size_t count = 0;
  std::array<std::size_t, 256> areas{};
  std::size_t areaCount = 0;
  const bool whole = walkPacket(
      words,
      [&](std::size_t at, std::size_t /*length*/) {
        const Gp0Command command(words[at]);
        if (command.opcode() == Gp0Opcode::SetDrawAreaTopLeft ||
            command.opcode() == Gp0Opcode::SetDrawAreaBottomRight) {
          areas[areaCount++] = at;
        }
        forEachVertexWord(command, [&](std::size_t word) {
          positions[count++] = at + word;
        });
      },
      [&](std::size_t point) {
        positions[count++] = point;
      });
  if (!whole) {
    return false;
  }
  for (std::size_t i = 0; i < count; ++i) {
    std::uint32_t &word = words[positions[i]];
    const auto x = static_cast<std::uint16_t>(static_cast<std::int16_t>(word & 0xFFFFu) + dx);
    word = (word & 0xFFFF0000u) | x;
  }
  for (std::size_t i = 0; i < areaCount; ++i) {
    words[areas[i]] |= Gp0Command::drawAreaEdgeBits(dx);
  }
  return true;
}

PacketColumns packetColumns(std::span<const std::uint32_t> words) {
  PacketColumns columns;
  walkPacket(
      words,
      [&](std::size_t at, std::size_t length) {
        if (const auto primitive = decodePacketPrimitive({.words = words.subspan(at, length), .places = {}})) {
          const RecordRect bounds = primitiveBounds(*primitive);
          columns.include(bounds.x0, bounds.x1);
        }
      },
      [&](std::size_t point) {
        const int x = Gp0Command(words[point]).vertexPos().x;
        columns.include(x, x + 1);
      });
  return columns;
}

present::RecordVertex polygonVertex(std::span<const std::uint32_t> words,
                                    std::size_t &index,
                                    const Gp0PrimitiveFlags &flags,
                                    const present::RecordVertex &first,
                                    bool isFirst) {
  present::RecordVertex vertex = (isFirst || flags.gouraud) ? colourVertex(words[index++]) : first;
  const Gp0VertexPos position = Gp0Command(words[index++]).vertexPos();
  vertex.x = position.x;
  vertex.y = position.y;
  // A flat polygon's later vertex takes the first one's colour, not its place.
  vertex.subX = 0.0f;
  vertex.subY = 0.0f;
  vertex.depth = 0.0f;
  vertex.back = 0.0f;
  vertex.model = 0;
  vertex.nearer = 0.0f;
  if (flags.textured) {
    const Gp0TextureCoord coord = Gp0Command(words[index++]).textureCoord();
    vertex.u = static_cast<std::uint8_t>(coord.u);
    vertex.v = static_cast<std::uint8_t>(coord.v);
  }
  return vertex;
}

void decodePlacedLineEnds(PacketView packet, present::RecordVertex &from, present::RecordVertex &to) {
  decodeLineEnds(packet.words, from, to);
  place(from, packet, 1);
  place(to, packet, Gp0Command(packet.words[0]).flags().gouraud ? 3 : 2);
}

present::RecordVertex polyLinePoint(PacketView packet,
                                    std::size_t colourWord,
                                    std::size_t positionWord,
                                    const present::RecordVertex &previous) {
  present::RecordVertex vertex = colourWord != positionWord ? colourVertex(packet.words[colourWord]) : previous;
  const Gp0VertexPos position = Gp0Command(packet.words[positionWord]).vertexPos();
  vertex.x = position.x;
  vertex.y = position.y;
  vertex.subX = 0.0f;
  vertex.subY = 0.0f;
  place(vertex, packet, positionWord);
  return vertex;
}

present::DrawPrimitive
lineSegment(const Gp0Command &command, const present::RecordVertex &from, const present::RecordVertex &to) {
  present::DrawPrimitive primitive;
  primitive.kind = present::PrimitiveKind::Line;
  primitive.vertexCount = 2;
  primitive.gouraud = command.flags().gouraud;
  primitive.semiTransparent = command.flags().semiTransparent;
  primitive.vertices[0] = from;
  primitive.vertices[1] = to;
  return primitive;
}

void applyTexPageAttribute(present::RecordDrawState &state, std::uint16_t attribute) {
  const TexPage page = decodeTexPage(attribute);
  state.texPageX = page.x;
  state.texPageY = page.y;
  state.blendMode = page.blend;
  state.texMode = static_cast<int>(page.depth);
}

// Shows a fill in magenta: what the game leaves undrawn then stands out, a black sky too (plan 0333).
constexpr lucent::Channel kHolesChannel{"holes"};

present::VramFill decodeFill(std::span<const std::uint32_t> words) {
  const Gp0VramRect rect = Gp0Command::fillRectRegion({words[1], words[2]});
  const Gp0Colour colour = Gp0Command(words[0]).colour();
  present::VramFill fill;
  fill.x = rect.x;
  fill.y = rect.y;
  fill.width = rect.width;
  fill.height = rect.height;
  fill.value = kHolesChannel ? toVram555(0xFF, 0, 0xFF) : toVram555(colour.red, colour.green, colour.blue);
  return fill;
}

present::VramCopy decodeCopy(PacketView packet, const present::RecordDrawState &state) {
  const std::span<const std::uint32_t> words = packet.words;
  const Gp0VramPos source = Gp0Command(words[1]).rectCorner();
  const Gp0VramRect target = Gp0Command::transferRegion({words[2], words[3]});
  present::VramCopy copy;
  copy.srcX = source.x;
  copy.srcY = source.y;
  copy.dstX = target.x;
  copy.dstY = target.y;
  copy.width = target.width;
  copy.height = target.height;
  copy.maskSet = state.maskSet;
  copy.maskCheck = state.maskCheck;
  // Each of words 1-3 may keep the place of its two fields past their whole pixels (GuestRedraw::writeCopy).
  const auto part = [&](std::size_t word, std::pair<int, int> whole) -> std::pair<float, float> {
    if (word >= packet.places.size() || !packet.places[word]) {
      return {0.0f, 0.0f};
    }
    const float px = packet.places[word]->x - static_cast<float>(whole.first);
    const float py = packet.places[word]->y - static_cast<float>(whole.second);
    return {std::abs(px) < 1.0f ? px : 0.0f, std::abs(py) < 1.0f ? py : 0.0f};
  };
  std::tie(copy.place.srcX, copy.place.srcY) = part(1, {copy.srcX, copy.srcY});
  std::tie(copy.place.dstX, copy.place.dstY) = part(2, {copy.dstX, copy.dstY});
  std::tie(copy.place.width, copy.place.height) = part(3, {copy.width, copy.height});
  return copy;
}

PolygonTexture polygonTexture(std::span<const std::uint32_t> words) {
  // Words: command, xy0, uv0 + CLUT, [colour1], xy1, uv1 + texpage.
  constexpr std::size_t uv0 = 2u;
  const std::size_t stride = Gp0Command(words[0]).flags().gouraud ? 3u : 2u;
  return {static_cast<std::uint16_t>(Gp0Command(words[uv0]).textureCoord().selector & 0x7FFFu),
          Gp0Command(words[uv0 + stride]).textureCoord().selector};
}

std::optional<present::DrawPrimitive> decodePacketPrimitive(PacketView packet) {
  const std::span<const std::uint32_t> words = packet.words;
  if (words.empty() || words.size() < Gp0Command::packetWordCount(words[0])) {
    return std::nullopt;
  }
  const Gp0Command command(words[0]);
  const Gp0PrimitiveFlags flags = command.flags();
  present::DrawPrimitive primitive;
  primitive.textured = flags.textured;
  primitive.gouraud = flags.gouraud;
  primitive.semiTransparent = flags.semiTransparent;
  primitive.modulate = flags.textured && !flags.rawTexel;
  if (command.isPolygon()) {
    primitive.kind = present::PrimitiveKind::Polygon;
    primitive.vertexCount = command.polygonVertexCount();
    std::size_t index = 0;
    for (int v = 0; v < primitive.vertexCount; v++) {
      const std::size_t position = polygonPositionWord(index, flags, v == 0);
      present::RecordVertex &vertex = primitive.vertices[static_cast<std::size_t>(v)];
      vertex = polygonVertex(words, index, flags, primitive.vertices[0], v == 0);
      place(vertex, packet, position);
    }
    if (flags.textured) {
      const PolygonTexture texture = polygonTexture(words);
      primitive.clutWord = texture.clut;
      applyTexPageAttribute(primitive.state, texture.texPage);
    }
    return primitive;
  }
  if (command.isLineOrPolyLine()) {
    if (command.isPolyLine()) {
      return std::nullopt;
    }
    present::RecordVertex from;
    present::RecordVertex to;
    decodePlacedLineEnds(packet, from, to);
    return lineSegment(command, from, to);
  }
  if (command.isRectangleOrSprite()) {
    primitive.kind = present::PrimitiveKind::Sprite;
    primitive.vertexCount = 1;
    present::RecordVertex vertex = colourVertex(words[0]);
    const Gp0VertexPos position = Gp0Command(words[1]).vertexPos();
    vertex.x = position.x;
    vertex.y = position.y;
    std::size_t index = 2;
    if (flags.textured) {
      const Gp0TextureCoord coord = Gp0Command(words[index++]).textureCoord();
      vertex.u = static_cast<std::uint8_t>(coord.u);
      vertex.v = static_cast<std::uint8_t>(coord.v);
      primitive.clutWord = coord.selector & 0x7FFFu;
    }
    const int fixedSize = command.rectangleFixedSize();
    const Gp0VramRect region = Gp0Command::spriteRegion({words[1], fixedSize == 0 ? words[index] : 0u}, fixedSize);
    primitive.width = region.width;
    primitive.height = region.height;
    primitive.vertices[0] = vertex;
    place(primitive.vertices[0], packet, 1);
    return primitive;
  }
  return std::nullopt;
}

} // namespace psx::gpu

namespace psx::present {

bool DrawModeTracker::take(std::span<const std::uint32_t> words) {
  if (words.empty() || gpu::Gp0Command(words[0]).opcode() != gpu::Gp0Opcode::SetDrawMode) {
    return false;
  }
  attribute_ = static_cast<std::uint16_t>(words[0]);
  return true;
}

void DrawModeTracker::apply(DrawPrimitive &primitive) const {
  if (primitive.kind != PrimitiveKind::Polygon || !primitive.textured) {
    gpu::applyTexPageAttribute(primitive.state, attribute_);
  }
}

} // namespace psx::present
