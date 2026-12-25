// pad_delivery.h — one pad frame's packet as the host hands it to the guest.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace psx::input {

// A DualShock's sticks as its analog packet carries them: one byte an axis, 0x80 centred, +x right, +y down.
struct AnalogSticks {
  std::uint8_t rightX = 0x80;
  std::uint8_t rightY = 0x80;
  std::uint8_t leftX = 0x80;
  std::uint8_t leftY = 0x80;

  bool operator==(const AnalogSticks &) const = default;
};

// A controller's response after the address byte: ID, data marker, the active-low buttons, then in analog mode
// (ID 0x73) the right and left sticks. A digital pad (ID 0x41) sends the first four bytes only.
struct PadPacket {
  static constexpr std::size_t kDigitalSize = 4;
  std::array<std::uint8_t, 8> bytes{};
  std::size_t size = 0;

  static PadPacket digital(std::uint16_t mask) {
    return {{0x00, 0x41, static_cast<std::uint8_t>(mask & 0xFFu), static_cast<std::uint8_t>(mask >> 8)}, kDigitalSize};
  }
  static PadPacket analog(std::uint16_t mask, AnalogSticks sticks) {
    return {{0x00,
             0x73,
             static_cast<std::uint8_t>(mask & 0xFFu),
             static_cast<std::uint8_t>(mask >> 8),
             sticks.rightX,
             sticks.rightY,
             sticks.leftX,
             sticks.leftY},
            8};
  }
  std::span<const std::uint8_t> view() const {
    return {bytes.data(), size};
  }
};

struct PadDelivery {
  PadPacket packet;
  // Port 2's packet; a disconnected port 2 answers nothing.
  PadPacket slot1Packet;
  bool slot1Connected = false;
};

// The console's controller ports, and the most a title can read, through a multitap; the host maps devices onto the
// ports the title declares.
inline constexpr std::uint32_t kPadPorts = 2;
inline constexpr std::uint32_t kMaxPadPorts = 4;

} // namespace psx::input
