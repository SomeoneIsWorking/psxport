#include "host_machine.h"

#include <SDL3/SDL_cpuinfo.h>
#include <SDL3/SDL_platform.h>
#include <lucent/log.h>

#if defined(__x86_64__)
#include <cpuid.h>
#endif

#include <array>
#include <cstring>

namespace psx::platform {
namespace {

// The processor's own name, for a player's log.
std::string processorName() {
#if defined(__x86_64__)
  std::array<unsigned, 13> words{}; // 48 characters and a terminator
  if (__get_cpuid_max(0x80000000u, nullptr) >= 0x80000004u) {
    for (unsigned leaf = 0; leaf < 3; ++leaf) {
      unsigned *const at = words.data() + (leaf * 4u);
      __get_cpuid(0x80000002u + leaf, at, at + 1, at + 2, at + 3);
    }
  }
  std::array<char, sizeof words> text{};
  std::memcpy(text.data(), words.data(), sizeof words);
  std::string name = text.data(); // padded with spaces
  name.erase(name.find_last_not_of(' ') + 1);
  return name;
#else
  return "unnamed processor";
#endif
}

} // namespace

std::string hostMachine() {
  return lucent::format("{}, {}, {} threads, {} MiB of memory",
                        SDL_GetPlatform(),
                        processorName(),
                        SDL_GetNumLogicalCPUCores(),
                        SDL_GetSystemRAM());
}

} // namespace psx::platform
