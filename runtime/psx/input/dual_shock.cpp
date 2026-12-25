#include "dual_shock.h"

#include <lucent/log.h>

namespace psx::input {

bool DualShock::sendsAnalog(const PadHeld &held) const {
  return (analog || held.alwaysAnalog) && !held.answersDigital;
}

DualShock::Reply DualShock::exchange(std::uint32_t step, std::uint8_t sent, const PadHeld &held) {
  // The ID is shifted out WHILE the command byte is shifted in, so it cannot depend on the command;
  // whether the command is accepted controls the ACK that follows.
  if (step == 0) {
    command = sent;
    params.fill(0);
  } else if (step >= 2 && step - 2u < params.size()) {
    params[step - 2u] = sent;
  }
  const bool accepted = configuring ? (command & 0xF0u) == 0x40u : command == 0x42u || command == 0x43u;
  const std::uint32_t length = configuring || sendsAnalog(held) ? 8u : 4u;
  if (step >= length) {
    return {};
  }
  const Reply reply{.byte = replyByte(step, held), .acknowledged = accepted && step + 1 < length};
  if (accepted && step + 1 == length) {
    finishCommand();
  }
  return reply;
}

std::uint8_t DualShock::replyByte(std::uint32_t step, const PadHeld &held) const {
  if (step == 0) {
    return configuring ? 0xF3u : sendsAnalog(held) ? 0x73u : 0x41u;
  }
  if (step == 1) {
    return 0x5Au;
  }
  const std::uint32_t data = step - 2u;
  if (!configuring || command == 0x42u) {
    return PadPacket::analog(held.buttons, held.sticks).bytes[step];
  }
  // Replies in configuration mode; a parameter sent with the first data byte is known from the second on.
  static constexpr std::array<std::uint8_t, 6> kStatus{0x01, 0x02, 0x00, 0x02, 0x01, 0x00};
  static constexpr std::array<std::uint8_t, 6> kActuators0{0x00, 0x00, 0x01, 0x02, 0x00, 0x0A};
  static constexpr std::array<std::uint8_t, 6> kActuators1{0x00, 0x00, 0x01, 0x01, 0x01, 0x14};
  static constexpr std::array<std::uint8_t, 6> kCombinations{0x00, 0x00, 0x02, 0x00, 0x01, 0x00};
  static constexpr std::array<std::uint8_t, 6> kModes0{0x00, 0x00, 0x00, 0x04, 0x00, 0x00};
  static constexpr std::array<std::uint8_t, 6> kModes1{0x00, 0x00, 0x00, 0x07, 0x00, 0x00};
  const std::uint8_t param = params[0];
  switch (command) {
  case 0x45u:
    return data == 2u ? (analog ? 0x01u : 0x00u) : kStatus[data];
  case 0x46u:
    return param == 0u ? kActuators0[data] : param == 1u ? kActuators1[data] : 0x00u;
  case 0x47u:
    return param == 0u ? kCombinations[data] : 0x00u;
  case 0x4Cu:
    return param == 0u ? kModes0[data] : param == 1u ? kModes1[data] : 0x00u;
  case 0x4Du:
    return rumbleMap[data];
  default:
    return 0x00u;
  }
}

void DualShock::finishCommand() {
  switch (command) {
  case 0x43u:
    if (params[0] <= 1u) {
      configuring = params[0] == 1u;
    }
    break;
  case 0x44u:
    if (configuring && params[0] <= 1u) {
      analog = params[0] == 1u;
    }
    break;
  case 0x4Du:
    if (configuring) {
      rumbleMap = params;
    }
    break;
  default:
    break;
  }
  lucent::debug("sio",
                "pad command {:02X} {:02X} {:02X}: {} mode{}",
                command,
                params[0],
                params[1],
                analog ? "analog" : "digital",
                configuring ? ", configuring" : "");
}

} // namespace psx::input
