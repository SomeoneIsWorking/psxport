// gpu_timer.cpp — GpuTimer, see gpu_timer.h.
#include "gpu_timer.h"

#include <lucent/log.h>

#include <algorithm>
#include <cstring>

namespace psx::render {

namespace {
// Slots in the ring: about 30 marks a present, so tens of presents can be in flight.
constexpr std::uint32_t kSlots = 4096;
} // namespace

GpuTimer::GpuTimer(SDL_GPUDevice *device) : device_(device) {
  if (SDL_GetBooleanProperty(SDL_GetGPUDeviceProperties(device), SDL_PROP_GPU_DEVICE_TIMESTAMPS_BOOLEAN, false)) {
    pool_ = SDL_CreateGPUTimestampPool(device, kSlots);
    values_.resize(kSlots);
  }
}

GpuTimer::~GpuTimer() {
  if (pool_ != nullptr) {
    SDL_ReleaseGPUTimestampPool(device_, pool_);
  }
}

void GpuTimer::add(LabelTimes &times, const char *label, std::uint64_t ns) {
  std::size_t slot = 0;
  while (slot + 1 < times.size() && times[slot].where != nullptr && std::strcmp(times[slot].where, label) != 0) {
    ++slot;
  }
  if (times[slot].where == nullptr) {
    times[slot].where = label;
  }
  times[slot].ns += ns;
  ++times[slot].submits;
}

std::uint32_t GpuTimer::write(SDL_GPUCommandBuffer *cmd) {
  while (used_ == kSlots) {
    resolveOldest(true);
  }
  const std::uint32_t slot = next_;
  next_ = (next_ + 1) % kSlots;
  ++used_;
  ++current_.slots;
  SDL_WriteGPUTimestamp(cmd, pool_, slot);
  return slot;
}

void GpuTimer::begin(SDL_GPUCommandBuffer *cmd) {
  if (pool_ == nullptr || cmd == nullptr) {
    return;
  }
  open_.push_back({cmd, write(cmd)});
}

void GpuTimer::mark(SDL_GPUCommandBuffer *cmd, const char *label) {
  if (pool_ == nullptr || cmd == nullptr) {
    return;
  }
  const auto open = std::find_if(open_.begin(), open_.end(), [&](const Open &entry) {
    return entry.cmd == cmd;
  });
  const std::uint32_t slot = write(cmd);
  if (open == open_.end()) {
    open_.push_back({cmd, slot});
    return;
  }
  current_.intervals.push_back({open->slot, slot, label});
  open->slot = slot;
}

void GpuTimer::forget(SDL_GPUCommandBuffer *cmd) {
  std::erase_if(open_, [&](const Open &entry) {
    return entry.cmd == cmd;
  });
}

void GpuTimer::charge(const char *label, std::uint64_t ns) {
  add(current_.charged, label, ns);
}

void GpuTimer::endPresent() {
  pending_.push_back(std::move(current_));
  current_ = {.first = next_};
  while (!pending_.empty() && resolveOldest(false)) {
  }
}

bool GpuTimer::resolveOldest(bool wait) {
  if (pending_.empty()) {
    return false;
  }
  Present &oldest = pending_.front();
  // A read leaves its slots unwritten, so each run of slots up to the ring's end is read exactly once.
  while (oldest.read != oldest.slots) {
    const std::uint32_t at = (oldest.first + oldest.read) % kSlots;
    const std::uint32_t count = std::min(oldest.slots - oldest.read, kSlots - at);
    if (SDL_GetGPUTimestamps(device_, pool_, at, count, &values_[at])) {
      oldest.read += count;
    } else if (!wait) {
      return false;
    }
  }
  LabelTimes times = oldest.charged;
  for (const Interval &interval : oldest.intervals) {
    add(times, interval.label, values_[interval.to] - values_[interval.from]);
  }
  used_ -= oldest.slots;
  resolved_.push_back(times);
  pending_.pop_front();
  return true;
}

std::vector<GpuTimer::LabelTimes> GpuTimer::takeResolved() {
  std::vector<LabelTimes> taken = std::move(resolved_);
  resolved_.clear();
  return taken;
}

} // namespace psx::render
