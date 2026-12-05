// gp0_draw_state.cpp — the draw environment commands GP0(E1-E6) and a textured primitive's texpage (psx-spx).
#include "gp0_draw_state.h"

#include "gp0_command.h"
#include "gp0_primitive_decode.h"
#include "host_entry_words.h"

#include <lucent/log.h>

#include <algorithm>
#include <optional>

namespace psx::gpu {
namespace {

constexpr std::uint32_t kDitherBit = 1u << 9;
constexpr std::uint32_t kDrawToDisplayBit = 1u << 10;
constexpr std::uint32_t kTexDisableBit = 1u << 11;
constexpr std::uint32_t kSpriteFlipXBit = 1u << 12;
constexpr std::uint32_t kSpriteFlipYBit = 1u << 13;
// psx-spx: texpage colour mode 3 is reserved and draws as 15-bit (2).
constexpr int kDirectTexMode = 2;
constexpr std::uint16_t kTexPageBits = 0x1FFu;
constexpr std::uint32_t kAreaAxisMask = 0x3FFu;
constexpr std::uint32_t kOffsetAxisMask = 0x7FFu;

std::uint32_t environmentWord(Gp0Opcode opcode, std::uint32_t operand) {
  return (static_cast<std::uint32_t>(opcode) << 24) | operand;
}

bool decodePacket(const CapturedPacket &packet,
                  std::span<const std::uint32_t> words,
                  std::span<const gte::WordPlace> places,
                  Gp0DrawState &state,
                  std::vector<present::RecordEntry> &into) {
  std::size_t at = 0;
  while (at < words.size()) {
    if (const std::optional<present::RecordEntry> entry = HostEntryWords::decode(words.subspan(at), state.state())) {
      into.push_back(*entry);
      at += HostEntryWords::length(words[at]);
      continue;
    }
    const Gp0Command head(words[at]);
    const std::span<const std::uint32_t> rest = words.subspan(at);
    const std::span<const gte::WordPlace> restPlaces = places.size() > at ? places.subspan(at) : places.last(0);
    const auto source = static_cast<std::uint32_t>(packet.address + 4u * (at + 1u));
    if (head.isPolyLine()) {
      return decodePolyLine({.words = rest, .places = restPlaces}, [&](present::DrawPrimitive segment) {
        state.apply(segment);
        segment.sourceAddress = source;
        segment.packet = packet.address;
        segment.site = packet.site;
        into.emplace_back(segment);
      });
    }
    const std::size_t count = Gp0Command::packetWordCount(words[at]);
    if (count > rest.size()) {
      return false;
    }
    const std::span<const std::uint32_t> command = rest.first(count);
    if (head.isDrawEnvironmentCommand()) {
      state.execute(command);
    } else if (head.isDrawable()) {
      std::optional<present::DrawPrimitive> primitive =
          decodePacketPrimitive({.words = command, .places = restPlaces.first(std::min(count, restPlaces.size()))});
      if (!primitive) {
        return false;
      }
      state.execute(command);
      state.apply(*primitive);
      primitive->sourceAddress = source;
      primitive->packet = packet.address;
      primitive->site = packet.site;
      into.emplace_back(*primitive);
    } else if (head.opcode() == Gp0Opcode::FillRect) {
      into.emplace_back(decodeFill(command, state.state()));
    } else if (head.isVramCopy()) {
      into.emplace_back(decodeCopy({.words = command, .places = restPlaces.first(std::min(count, restPlaces.size()))},
                                   state.state()));
    } else if (!head.isDiscardedNoOp()) {
      return false;
    }
    at += count;
  }
  return true;
}

} // namespace

std::string describe(const Gp0DrawRegisters &registers) {
  const present::RecordDrawState &s = registers.state;
  return lucent::format("area ({},{})-({},{}) offset ({},{}) page ({},{}) mode {} blend {} window {}/{} {}/{} "
                        "mask set {} check {} skip {} texDisable {}/{} flip {}{} dfe {} displaySkip {}",
                        s.clipX0,
                        s.clipY0,
                        s.clipX1,
                        s.clipY1,
                        s.offsetX,
                        s.offsetY,
                        s.texPageX,
                        s.texPageY,
                        s.texMode,
                        s.blendMode,
                        s.windowMaskX,
                        s.windowMaskY,
                        s.windowOffsetX,
                        s.windowOffsetY,
                        s.maskSet,
                        s.maskCheck,
                        s.skipRowParity,
                        registers.texDisable,
                        registers.texDisableAllowed,
                        registers.spriteFlipX ? "x" : "-",
                        registers.spriteFlipY ? "y" : "-",
                        registers.drawToDisplay,
                        registers.displaySkipParity);
}

Gp0DrawState::Gp0DrawState(const Gp0DrawRegisters &seed) : registers_(seed) {}

Gp0DrawState::Gp0DrawState(const present::RecordDrawState &atStart) {
  registers_.state = atStart;
  registers_.displaySkipParity = atStart.skipRowParity;
}

void Gp0DrawState::execute(std::span<const std::uint32_t> command) {
  if (command.empty()) {
    return;
  }
  const Gp0Command head(command[0]);
  present::RecordDrawState &state = registers_.state;
  switch (head.opcode()) {
  case Gp0Opcode::SetDrawMode:
    setTexPage(head.lowHalfWord());
    registers_.spriteFlipX = (command[0] & kSpriteFlipXBit) != 0;
    registers_.spriteFlipY = (command[0] & kSpriteFlipYBit) != 0;
    registers_.drawToDisplay = (command[0] & kDrawToDisplayBit) != 0;
    registers_.dither = (command[0] & kDitherBit) != 0;
    updateSkipParity();
    return;
  case Gp0Opcode::SetTextureWindow: {
    const Gp0TextureWindow window = head.textureWindow();
    state.windowMaskX = window.maskX;
    state.windowMaskY = window.maskY;
    state.windowOffsetX = window.offsetX;
    state.windowOffsetY = window.offsetY;
    return;
  }
  case Gp0Opcode::SetDrawAreaTopLeft: {
    const Gp0VramPos corner = head.drawAreaCorner();
    state.clipX0 = corner.x;
    state.clipY0 = corner.y;
    return;
  }
  case Gp0Opcode::SetDrawAreaBottomRight: {
    const Gp0VramPos corner = head.drawAreaCorner();
    state.clipX1 = corner.x;
    state.clipY1 = corner.y;
    return;
  }
  case Gp0Opcode::SetDrawOffset: {
    const Gp0VertexPos offset = head.drawOffset();
    state.offsetX = offset.x;
    state.offsetY = offset.y;
    return;
  }
  case Gp0Opcode::SetMaskBits: {
    const Gp0MaskBits mask = head.maskBits();
    state.maskSet = mask.setMask;
    state.maskCheck = mask.checkMask;
    return;
  }
  default:
    break;
  }
  if (head.isPolygon() && head.flags().textured) {
    setTexPage(polygonTexture(command).texPage);
  }
}

std::array<std::uint32_t, 6> environmentWords(const Gp0DrawRegisters &registers) {
  const present::RecordDrawState &s = registers.state;
  const auto bit = [](bool on, std::uint32_t mask) {
    return on ? mask : 0u;
  };
  const auto axis = [](int value, std::uint32_t mask, unsigned shift) {
    return (static_cast<std::uint32_t>(value) & mask) << shift;
  };
  return {
      environmentWord(Gp0Opcode::SetDrawMode,
                      registers.texPage | bit(registers.dither, kDitherBit) |
                          bit(registers.drawToDisplay, kDrawToDisplayBit) | bit(registers.texDisable, kTexDisableBit) |
                          bit(registers.spriteFlipX, kSpriteFlipXBit) | bit(registers.spriteFlipY, kSpriteFlipYBit)),
      environmentWord(Gp0Opcode::SetTextureWindow,
                      axis(s.windowMaskX, 0x1Fu, 0) | axis(s.windowMaskY, 0x1Fu, 5) | axis(s.windowOffsetX, 0x1Fu, 10) |
                          axis(s.windowOffsetY, 0x1Fu, 15)),
      environmentWord(Gp0Opcode::SetDrawAreaTopLeft,
                      axis(s.clipX0, kAreaAxisMask, 0) | axis(s.clipY0, kAreaAxisMask, 10)),
      environmentWord(Gp0Opcode::SetDrawAreaBottomRight,
                      axis(s.clipX1, kAreaAxisMask, 0) | axis(s.clipY1, kAreaAxisMask, 10)),
      environmentWord(Gp0Opcode::SetDrawOffset,
                      axis(s.offsetX, kOffsetAxisMask, 0) | axis(s.offsetY, kOffsetAxisMask, 11)),
      environmentWord(Gp0Opcode::SetMaskBits, bit(s.maskSet, 1u) | bit(s.maskCheck, 2u)),
  };
}

void Gp0DrawState::restore(const std::array<std::uint32_t, 6> &words, bool texDisableAllowed, int displaySkipParity) {
  registers_ = Gp0DrawRegisters{};
  // E1's texture-disable bit was kept whatever GP1(09) says now.
  setControl(true, displaySkipParity);
  for (const std::uint32_t word : words) {
    execute(std::span(&word, 1));
  }
  setControl(texDisableAllowed, displaySkipParity);
}

void Gp0DrawState::softReset() {
  registers_ = Gp0DrawRegisters{};
}

void Gp0DrawState::setControl(bool texDisableAllowed, int displaySkipParity) {
  registers_.texDisableAllowed = texDisableAllowed;
  registers_.displaySkipParity = displaySkipParity;
  updateSkipParity();
}

void Gp0DrawState::offset(present::RecordVertex &vertex) const {
  vertex.x += registers_.state.offsetX;
  vertex.y += registers_.state.offsetY;
}

void Gp0DrawState::apply(present::DrawPrimitive &primitive) const {
  primitive.state = registers_.state;
  if (primitive.kind != present::PrimitiveKind::Sprite) {
    for (int v = 0; v < primitive.vertexCount; v++) {
      offset(primitive.vertices[static_cast<std::size_t>(v)]);
    }
    return;
  }
  present::RecordVertex &vertex = primitive.vertices[0];
  vertex.x = Gp0Command::signedAxis(static_cast<std::uint32_t>(vertex.x + registers_.state.offsetX));
  vertex.y = Gp0Command::signedAxis(static_cast<std::uint32_t>(vertex.y + registers_.state.offsetY));
  if (primitive.textured) {
    primitive.flipX = registers_.spriteFlipX;
    primitive.flipY = registers_.spriteFlipY;
  }
}

void Gp0DrawState::setTexPage(std::uint16_t attribute) {
  applyTexPageAttribute(registers_.state, attribute);
  registers_.texPage = attribute & kTexPageBits;
  registers_.state.texMode = std::min(registers_.state.texMode, kDirectTexMode);
  if (registers_.texDisableAllowed) {
    registers_.texDisable = (attribute & kTexDisableBit) != 0;
  }
}

void Gp0DrawState::updateSkipParity() {
  registers_.state.skipRowParity = registers_.drawToDisplay ? -1 : registers_.displaySkipParity;
}

bool decodePackets(std::span<const std::uint32_t> words,
                   std::span<const gte::WordPlace> places,
                   std::span<const CapturedPacket> packets,
                   const present::RecordDrawState &start,
                   std::vector<present::RecordEntry> &into) {
  Gp0DrawState state(start);
  for (const CapturedPacket &packet : packets) {
    const std::span<const gte::WordPlace> packetPlaces =
        places.empty() ? places : places.subspan(packet.offset, packet.count);
    if (!decodePacket(packet, words.subspan(packet.offset, packet.count), packetPlaces, state, into)) {
      return false;
    }
  }
  return true;
}

} // namespace psx::gpu
