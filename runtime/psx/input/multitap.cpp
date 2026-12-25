#include "multitap.h"

namespace psx::input {

DualShock::Reply
Multitap::exchange(std::uint32_t step, std::uint8_t sentByte, std::span<const Slot, kMultitapSlots> slots) {
  if (step == 0) {
    all = allNext;
    if (all) {
      // The ID goes out before the command is known. Anything but a poll is refused, and libpad needs that: it tries
      // 0x43 on the adapter once, and only after the refusal does it configure the controllers behind it.
      const bool poll = sentByte == 0x42u;
      if (poll) {
        askSlots(slots);
      }
      return {.byte = 0x80, .acknowledged = poll};
    }
  } else if (step == 1) {
    allNext = sentByte == 1u;
  }
  if (!all) {
    const Slot &first = slots[0];
    return first.connected ? first.pad->exchange(step, sentByte, first.held) : DualShock::Reply{};
  }
  if (step == 1) {
    return {.byte = 0x5A, .acknowledged = true};
  }
  const std::uint32_t at = step - 2u;
  if (at >= replies.size()) {
    return {};
  }
  sent[at] = sentByte;
  return {.byte = replies[at], .acknowledged = step + 1 < kReplyBytes};
}

void Multitap::askSlots(std::span<const Slot, kMultitapSlots> slots) {
  replies.fill(0xFF);
  for (std::uint32_t slot = 0; slot < kMultitapSlots; ++slot) {
    if (!slots[slot].connected) {
      continue;
    }
    for (std::uint32_t step = 0; step < kSlotBytes; ++step) {
      const std::uint32_t at = slot * kSlotBytes + step;
      const DualShock::Reply reply = slots[slot].pad->exchange(step, sent[at], slots[slot].held);
      replies[at] = reply.byte;
      if (!reply.acknowledged) {
        break;
      }
    }
  }
}

} // namespace psx::input
