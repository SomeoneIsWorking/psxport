// multitap.h — class Multitap: the adapter that puts four controllers on one port (psx-spx, "Multitap").
//
// It passes slot A's controller through until a driver sends 1 as the byte after the command. The exchange after that
// one is the adapter's own: ID 0x80, 0x5A, then eight bytes a slot, padded with 0xFF, and all 0xFF for an empty slot.
// The eight bytes a driver sends a slot are kept and reach its controller in the next such exchange, so a command's
// reply is one exchange late; libpad's multitap driver counts on that (it matches replies with the command before).
#pragma once
#include "dual_shock.h"

#include <array>
#include <cstdint>
#include <span>

namespace psx::input {

inline constexpr std::uint32_t kMultitapSlots = 4;

class Multitap {
public:
  static constexpr std::uint32_t kSlotBytes = 8;
  // The ID, the marker and the slots.
  static constexpr std::uint32_t kReplyBytes = 2 + kMultitapSlots * kSlotBytes;

  struct Slot {
    DualShock *pad = nullptr;
    PadHeld held;
    bool connected = false;
  };

  // Byte `step` after the address byte.
  DualShock::Reply exchange(std::uint32_t step, std::uint8_t sent, std::span<const Slot, kMultitapSlots> slots);

  // The next exchange is the adapter's own.
  bool allNext = false;
  // The exchange in progress is.
  bool all = false;
  // What each slot is sent in the next exchange.
  using SlotBytes = std::array<std::uint8_t, kMultitapSlots * kSlotBytes>;
  static constexpr SlotBytes pollEverySlot() {
    SlotBytes bytes{};
    for (std::uint32_t slot = 0; slot < kMultitapSlots; ++slot) {
      bytes[slot * kSlotBytes] = 0x42u;
    }
    return bytes;
  }
  SlotBytes sent = pollEverySlot();
  SlotBytes replies{};

private:
  void askSlots(std::span<const Slot, kMultitapSlots> slots);
};

} // namespace psx::input
