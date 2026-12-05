#include "gte_op_log.h"

#include <array>
#include <bit>
#include <string>

namespace psx::cpu {

namespace {

void appendHex(std::string &line, std::uint32_t value) {
  static constexpr std::array<char, 16> kDigits = {
      '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'};
  line.push_back(' ');
  for (int shift = 28; shift >= 0; shift -= 4) {
    line.push_back(kDigits[(value >> shift) & 0xFu]);
  }
}

void appendFile(std::string &line, const GteRegs &regs) {
  for (const std::uint32_t word : regs.REG) {
    appendHex(line, word);
  }
  appendHex(line, regs.FLAGS);
  for (const GtePlace &place : regs.places) {
    appendHex(line, std::bit_cast<std::uint32_t>(place.x));
    appendHex(line, std::bit_cast<std::uint32_t>(place.y));
    appendHex(line, std::bit_cast<std::uint32_t>(place.z));
    appendHex(line, std::bit_cast<std::uint32_t>(place.back));
    appendHex(line, place.model);
    appendHex(line, std::bit_cast<std::uint32_t>(place.nearer));
  }
}

} // namespace

void GteOpLog::record(std::uint32_t instruction, const GteRegs &before, const GteRegs &after) {
  ++commands_;
  const bool first = seen_.insert(instruction).second;
  if (lines_ >= kMaxLines || (!first && commands_ % kSampleEvery != 0)) {
    return;
  }
  ++lines_;
  std::string line = "gteop";
  line.reserve(1600);
  appendHex(line, instruction);
  appendHex(line, before.exactPlaces);
  appendFile(line, before);
  appendFile(line, after);
  lucent::debug(channel_, "{}", line);
}

} // namespace psx::cpu
