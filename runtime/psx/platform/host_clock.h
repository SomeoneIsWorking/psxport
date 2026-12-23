// host_clock.h — the host's monotonic wall clock.
#pragma once

#include <SDL3/SDL_timer.h>

#include <chrono>
#include <cstdint>

namespace psx::platform {

using HostClock = std::chrono::steady_clock;

inline std::uint64_t hostNowNs() {
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(HostClock::now().time_since_epoch()).count());
}

// `at` in the ms hostNowMs counts.
inline double hostMs(HostClock::time_point at) {
  return std::chrono::duration<double, std::milli>(at.time_since_epoch()).count();
}

inline double hostNowMs() {
  return hostMs(HostClock::now());
}

// Sleeps until the host clock reaches `dueMs`; a deadline already passed returns at once. SDL's delay, not
// std::this_thread: the Windows C++ library sleeps in whole milliseconds, which makes every present late by a
// different amount (issue 0275).
inline void sleepUntilMs(double dueMs) {
  const double waitMs = dueMs - hostNowMs();
  if (waitMs > 0.0) {
    SDL_DelayNS(static_cast<Uint64>(waitMs * 1.0e6));
  }
}

inline double msBetween(HostClock::time_point from, HostClock::time_point to) {
  return std::chrono::duration<double, std::milli>(to - from).count();
}

} // namespace psx::platform
