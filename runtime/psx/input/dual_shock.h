// dual_shock.h — class DualShock: one controller on the SIO0 bus, byte by byte.
//
// After the address byte it answers a command with its ID, 0x5A and the data. It powers up digital (ID 0x41, two
// button bytes); in analog mode the ID is 0x73 and the four stick bytes follow. A driver switches it as libpad does,
// through the configuration commands (psx-spx, "Controllers - Configuration Commands"): 0x43 enters and leaves
// configuration mode (ID 0xF3, six data bytes a reply), 0x44 sets digital or analog, 0x45/0x46/0x47/0x4C identify the
// pad, 0x4D maps the rumble motors. The last byte of a reply is not acknowledged, which is how a driver learns the
// exchange ended.
#pragma once
#include "pad_delivery.h"

#include <array>
#include <cstdint>

namespace psx::input {

// What the player holds, and the mode the title fixes for the pad.
struct PadHeld {
  std::uint16_t buttons = 0xFFFFu; // active-low
  AnalogSticks sticks;
  bool alwaysAnalog = false;
  bool answersDigital = false;
};

class DualShock {
public:
  struct Reply {
    std::uint8_t byte = 0xFF;
    bool acknowledged = false;
  };

  // Byte `step` after the address byte (0 the command): what comes back, and whether another byte is expected.
  Reply exchange(std::uint32_t step, std::uint8_t sent, const PadHeld &held);

  bool analog = false;
  bool configuring = false;
  // The exchange in progress.
  std::uint8_t command = 0;
  std::array<std::uint8_t, 6> params{};
  // Power-on: no motor mapped to any byte.
  static constexpr std::array<std::uint8_t, 6> kRumbleMapOff{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  std::array<std::uint8_t, 6> rumbleMap = kRumbleMapOff;

private:
  bool sendsAnalog(const PadHeld &held) const;
  // The reply's byte `step`: 0 the ID, 1 the 0x5A marker.
  std::uint8_t replyByte(std::uint32_t step, const PadHeld &held) const;
  // The command's effect, once its last byte is exchanged.
  void finishCommand();
};

} // namespace psx::input
