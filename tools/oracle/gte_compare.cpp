// gte_compare — runs psxport's GTE (runtime/psx/cpu/gte/gte_engine.cpp) and Beetle's gte.c over the same register
// files and reports the first difference: commands a product run logged on the `gteops` channel, randomized
// commands, and randomized register-port sequences.
#include "beetle_gte.h"
#include "gte/gte_engine.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::size_t kPlaceWords = 18;
constexpr std::size_t kFileWords = 64 + 1 + kPlaceWords;

void usage(std::FILE *out) {
  std::fputs("usage: gte_compare [--log RUN.log]... [--random N] [--ports N] [--seed S]\n"
             "\n"
             "Compares psxport's GTE engine with Beetle's gte.c, op by op.\n"
             "  --log FILE   replay every 'gteop' line a run logged with PSXPORT_DEBUG=gteops: both GTEs run the\n"
             "               logged register file, and each result is compared with the other and with the run's\n"
             "  --random N   N commands over randomized register files, every opcode and field\n"
             "  --ports N    N randomized MTC2/CTC2/MFC2/CFC2/command steps on one register file\n"
             "  --seed S     random seed (default 1)\n"
             "Prints per-opcode counts and the first mismatches; exits 1 on any mismatch.\n",
             out);
}

std::array<std::uint32_t, kPlaceWords> placeWords(const GteRegs &regs) {
  std::array<std::uint32_t, kPlaceWords> words{};
  for (std::size_t e = 0; e < 3; ++e) {
    const GtePlace &p = regs.places[e];
    words[(e * 6) + 0] = std::bit_cast<std::uint32_t>(p.x);
    words[(e * 6) + 1] = std::bit_cast<std::uint32_t>(p.y);
    words[(e * 6) + 2] = std::bit_cast<std::uint32_t>(p.z);
    words[(e * 6) + 3] = std::bit_cast<std::uint32_t>(p.back);
    words[(e * 6) + 4] = p.model;
    words[(e * 6) + 5] = std::bit_cast<std::uint32_t>(p.nearer);
  }
  return words;
}

void setPlaceWords(GteRegs &regs, const std::uint32_t *words) {
  for (std::size_t e = 0; e < 3; ++e) {
    GtePlace &p = regs.places[e];
    p.x = std::bit_cast<float>(words[(e * 6) + 0]);
    p.y = std::bit_cast<float>(words[(e * 6) + 1]);
    p.z = std::bit_cast<float>(words[(e * 6) + 2]);
    p.back = std::bit_cast<float>(words[(e * 6) + 3]);
    p.model = words[(e * 6) + 4];
    p.nearer = std::bit_cast<float>(words[(e * 6) + 5]);
  }
}

std::string fieldName(std::size_t index) {
  if (index < 32) {
    return "DR" + std::to_string(index);
  }
  if (index < 64) {
    return "CR" + std::to_string(index - 32);
  }
  if (index == 64) {
    return "FLAGS";
  }
  static constexpr std::array<const char *, 6> kParts = {"x", "y", "z", "back", "model", "nearer"};
  const std::size_t place = index - 65;
  return "place" + std::to_string(place / 6) + "." + kParts[place % 6];
}

std::array<std::uint32_t, kFileWords> fileWords(const GteRegs &regs) {
  std::array<std::uint32_t, kFileWords> words{};
  std::copy_n(regs.REG, 64, words.begin());
  words[64] = regs.FLAGS;
  const auto places = placeWords(regs);
  std::copy(places.begin(), places.end(), words.begin() + 65);
  return words;
}

class Report {
public:
  explicit Report(const char *what) : what_(what) {}
  void count(std::uint32_t instruction) {
    ++opcodes_[instruction & 0x3F];
  }
  // Compares two register files after `instruction`; prints the first few differences.
  void compare(const char *pair, std::size_t step, std::uint32_t instruction, const GteRegs &a, const GteRegs &b) {
    const auto wa = fileWords(a);
    const auto wb = fileWords(b);
    if (beetleBoundary(wa, wb)) {
      ++boundary_;
      if (boundary_ <= 3) {
        std::printf("BOUNDARY %s %s step %zu instruction %08x: FLAG %08x vs %08x\n",
                    what_,
                    pair,
                    step,
                    instruction,
                    wa[kFlagWord],
                    wb[kFlagWord]);
      }
      return;
    }
    for (std::size_t i = 0; i < kFileWords; ++i) {
      if (wa[i] == wb[i]) {
        continue;
      }
      ++mismatches_;
      if (mismatches_ <= 10) {
        std::printf("MISMATCH %s %s step %zu instruction %08x: %s %08x vs %08x\n",
                    what_,
                    pair,
                    step,
                    instruction,
                    fieldName(i).c_str(),
                    wa[i],
                    wb[i]);
      }
      return;
    }
  }
  void
  compareValue(const char *pair, std::size_t step, const char *port, unsigned reg, std::uint32_t a, std::uint32_t b) {
    if (a == b) {
      return;
    }
    ++mismatches_;
    if (mismatches_ <= 10) {
      std::printf("MISMATCH %s %s step %zu %s %u: %08x vs %08x\n", what_, pair, step, port, reg, a, b);
    }
  }
  bool finish(std::size_t steps) const {
    std::printf("%s: %zu steps, %llu mismatches, %llu at Beetle's 44-bit boundary; by opcode:",
                what_,
                steps,
                static_cast<unsigned long long>(mismatches_),
                static_cast<unsigned long long>(boundary_));
    for (const auto &[op, n] : opcodes_) {
      std::printf(" %02x:%llu", op, static_cast<unsigned long long>(n));
    }
    std::printf("\n");
    return mismatches_ == 0;
  }

private:
  static constexpr std::size_t kFlagWord = 32 + 31;
  static constexpr std::uint32_t kMacPositiveBits = 0x70000000u;
  // Beetle's i64_to_i44 flags a sum of exactly 2^43-1 as a positive MAC1-3 overflow; psx-spx flags only past it.
  static bool beetleBoundary(const std::array<std::uint32_t, kFileWords> &ours,
                             const std::array<std::uint32_t, kFileWords> &beetle) {
    const std::uint32_t extra = beetle[kFlagWord] & ~ours[kFlagWord];
    if ((extra & kMacPositiveBits) == 0 || (extra & ~(kMacPositiveBits | 0x80000000u)) != 0 ||
        (ours[kFlagWord] & ~beetle[kFlagWord]) != 0) {
      return false;
    }
    for (std::size_t i = 0; i < kFileWords; ++i) {
      if (i != kFlagWord && i != kFlagWord + 1 && ours[i] != beetle[i]) {
        return false;
      }
    }
    return true;
  }

  const char *what_;
  std::map<std::uint32_t, std::uint64_t> opcodes_;
  std::uint64_t mismatches_ = 0;
  std::uint64_t boundary_ = 0;
};

void runBeetle(GteRegs &regs, std::uint32_t instruction) {
  GTE_BindState(&regs);
  GTE_Instruction(instruction);
  GTE_BindState(nullptr);
}

void runOurs(GteRegs &regs, std::uint32_t instruction) {
  psx::cpu::GteEngine(regs).execute(instruction);
}

bool compareLog(const char *path) {
  std::ifstream in(path);
  if (!in) {
    std::fprintf(stderr, "gte_compare: cannot read %s\n", path);
    return false;
  }
  Report report(path);
  std::string line;
  std::size_t steps = 0;
  while (std::getline(in, line)) {
    const std::size_t at = line.find("gteop ");
    if (at == std::string::npos) {
      continue;
    }
    std::istringstream fields(line.substr(at + 6));
    std::vector<std::uint32_t> words;
    std::string token;
    while (fields >> token) {
      words.push_back(static_cast<std::uint32_t>(std::strtoul(token.c_str(), nullptr, 16)));
    }
    if (words.size() != 2 + (2 * kFileWords)) {
      std::fprintf(stderr, "gte_compare: %s: a gteop line has %zu fields\n", path, words.size());
      return false;
    }
    const std::uint32_t instruction = words[0];
    GteRegs before{};
    std::copy_n(words.data() + 2, 64, before.REG);
    before.FLAGS = words[66];
    setPlaceWords(before, words.data() + 67);
    before.exactPlaces = words[1];
    GteRegs logged = before;
    std::copy_n(words.data() + 2 + kFileWords, 64, logged.REG);
    logged.FLAGS = words[2 + kFileWords + 64];
    setPlaceWords(logged, words.data() + 2 + kFileWords + 65);

    GteRegs beetle = before;
    runBeetle(beetle, instruction);
    GteRegs ours = before;
    runOurs(ours, instruction);
    report.count(instruction);
    report.compare("ours/beetle", steps, instruction, ours, beetle);
    report.compare("ours/run", steps, instruction, ours, logged);
    ++steps;
  }
  if (steps == 0) {
    std::fprintf(stderr, "gte_compare: %s holds no gteop lines\n", path);
    return false;
  }
  return report.finish(steps);
}

class Random {
public:
  explicit Random(std::uint64_t seed) : state_(seed ? seed : 1) {}
  std::uint32_t next() {
    state_ ^= state_ << 13;
    state_ ^= state_ >> 7;
    state_ ^= state_ << 17;
    return static_cast<std::uint32_t>(state_ >> 11);
  }
  std::uint32_t below(std::uint32_t n) {
    return next() % n;
  }
  // A halfword drawn to reach the saturation and overflow edges as well as ordinary values.
  std::uint16_t half() {
    static constexpr std::array<std::uint16_t, 10> kEdges = {
        0x0000, 0x0001, 0x7FFF, 0x8000, 0xFFFF, 0x1000, 0xF000, 0x0FFF, 0x7FF0, 0x8001};
    switch (below(4)) {
    case 0:
      return kEdges[below(kEdges.size())];
    case 1:
      return static_cast<std::uint16_t>(static_cast<std::int16_t>(below(513)) - 256);
    case 2:
      return static_cast<std::uint16_t>(static_cast<std::int16_t>(below(8193)) - 4096);
    default:
      return static_cast<std::uint16_t>(next());
    }
  }
  std::uint32_t word() {
    switch (below(5)) {
    case 0:
      return next();
    case 1:
      return static_cast<std::uint32_t>(static_cast<std::int32_t>(below(1u << 20)) - (1 << 19));
    case 2: {
      static constexpr std::array<std::uint32_t, 6> kEdges = {
          0, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0x00010000, 0x01000000};
      return kEdges[below(kEdges.size())];
    }
    default:
      return half() | (static_cast<std::uint32_t>(half()) << 16);
    }
  }

private:
  std::uint64_t state_;
};

constexpr std::array<std::uint32_t, 24> kOpcodes = {0x00, 0x01, 0x06, 0x0C, 0x10, 0x11, 0x12, 0x13,
                                                    0x14, 0x16, 0x1A, 0x1B, 0x1C, 0x1E, 0x20, 0x28,
                                                    0x29, 0x2A, 0x2D, 0x2E, 0x30, 0x3D, 0x3E, 0x3F};

std::uint32_t randomInstruction(Random &random) {
  const std::uint32_t op = random.below(8) == 0 ? random.below(64) : kOpcodes[random.below(kOpcodes.size())];
  return 0x4A000000u | (random.next() & 0x01FFFFC0u) | op;
}

GteRegs randomFile(Random &random) {
  GteRegs regs{};
  for (std::uint32_t &word : regs.REG) {
    word = random.word();
  }
  // H usually a real projection distance, so projections take the divider rather than its overflow.
  if (random.below(4) != 0) {
    regs.REG[32 + 26] = 100 + random.below(900);
  }
  regs.FLAGS = random.next();
  for (GtePlace &place : regs.places) {
    place = GtePlace{static_cast<float>(static_cast<std::int32_t>(random.below(2048)) - 1024),
                     0.5f,
                     100.0f,
                     0.0f,
                     random.next(),
                     0.0f};
  }
  regs.exactPlaces = random.below(2);
  return regs;
}

bool compareRandom(std::size_t count, std::uint64_t seed) {
  Random random(seed);
  Report report("random");
  for (std::size_t step = 0; step < count; ++step) {
    const GteRegs before = randomFile(random);
    const std::uint32_t instruction = randomInstruction(random);
    GteRegs beetle = before;
    runBeetle(beetle, instruction);
    GteRegs ours = before;
    runOurs(ours, instruction);
    report.count(instruction);
    report.compare("ours/beetle", step, instruction, ours, beetle);
  }
  return report.finish(count);
}

bool comparePorts(std::size_t count, std::uint64_t seed) {
  Random random(seed);
  Report report("ports");
  GteRegs beetle = randomFile(random);
  GteRegs ours = beetle;
  psx::cpu::GteEngine engine(ours);
  for (std::size_t step = 0; step < count; ++step) {
    const unsigned reg = random.below(32);
    const std::uint32_t value = random.word();
    GTE_BindState(&beetle);
    switch (random.below(5)) {
    case 0:
      GTE_WriteDR(reg, value);
      engine.writeData(reg, value);
      break;
    case 1:
      GTE_WriteCR(reg, value);
      engine.writeControl(reg, value);
      break;
    case 2:
      report.compareValue("ours/beetle", step, "MFC2", reg, engine.readData(reg), GTE_ReadDR(reg));
      break;
    case 3:
      report.compareValue("ours/beetle", step, "CFC2", reg, engine.readControl(reg), GTE_ReadCR(reg));
      break;
    default: {
      const std::uint32_t instruction = randomInstruction(random);
      GTE_Instruction(instruction);
      engine.execute(instruction);
      report.count(instruction);
      break;
    }
    }
    GTE_BindState(nullptr);
    report.compare("ours/beetle", step, 0, ours, beetle);
  }
  return report.finish(count);
}

} // namespace

int main(int argc, char **argv) {
  std::vector<const char *> logs;
  std::size_t randomCount = 0;
  std::size_t portCount = 0;
  std::uint64_t seed = 1;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--help" || arg == "-h") {
      usage(stdout);
      return 0;
    }
    if (i + 1 >= argc) {
      usage(stderr);
      return 2;
    }
    const char *value = argv[++i];
    if (arg == "--log") {
      logs.push_back(value);
    } else if (arg == "--random") {
      randomCount = std::strtoull(value, nullptr, 10);
    } else if (arg == "--ports") {
      portCount = std::strtoull(value, nullptr, 10);
    } else if (arg == "--seed") {
      seed = std::strtoull(value, nullptr, 10);
    } else {
      usage(stderr);
      return 2;
    }
  }
  if (logs.empty() && randomCount == 0 && portCount == 0) {
    usage(stderr);
    return 2;
  }
  GTE_Init();
  bool same = true;
  for (const char *log : logs) {
    same = compareLog(log) && same;
  }
  if (randomCount != 0) {
    same = compareRandom(randomCount, seed) && same;
  }
  if (portCount != 0) {
    same = comparePorts(portCount, seed) && same;
  }
  return same ? 0 : 1;
}
