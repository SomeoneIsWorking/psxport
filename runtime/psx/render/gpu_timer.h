// gpu_timer.h — the `gputime` meter's GPU time per submit label (docs/presentation.md Cost and cadence).
//
// Where the device has timestamps (SDL_PROP_GPU_DEVICE_TIMESTAMPS_BOOLEAN), a command buffer gets one when acquired
// and one at the end of each label's work; a present's label times are read a few presents later, without waiting.
// Elsewhere RenderDevice waits on each submit and charges the wait.
#pragma once

#include "gpu_work.h"

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

namespace psx::render {

class GpuTimer {
public:
  static constexpr std::size_t kLabels = 16;
  using LabelTimes = std::array<SubmitTime, kLabels>;

  explicit GpuTimer(SDL_GPUDevice *device);
  ~GpuTimer();
  GpuTimer(const GpuTimer &) = delete;
  GpuTimer &operator=(const GpuTimer &) = delete;
  GpuTimer(GpuTimer &&) = delete;
  GpuTimer &operator=(GpuTimer &&) = delete;

  [[nodiscard]] bool stamps() const {
    return pool_ != nullptr;
  }
  // A command buffer just acquired: its first label starts here.
  void begin(SDL_GPUCommandBuffer *cmd);
  // The work recorded into `cmd` since its last mark is `label`'s; outside any pass.
  void mark(SDL_GPUCommandBuffer *cmd, const char *label);
  // `cmd` was submitted with no label.
  void forget(SDL_GPUCommandBuffer *cmd);
  // Without timestamps: `ns` of GPU time waited for `label`.
  void charge(const char *label, std::uint64_t ns);
  // The labels since the last endPresent are one present's.
  void endPresent();
  // The presents whose times are known, oldest first, each taken once.
  [[nodiscard]] std::vector<LabelTimes> takeResolved();

private:
  struct Interval {
    std::uint32_t from;
    std::uint32_t to;
    const char *label;
  };
  // A present's slots are the `slots` written after `first`, in ring order; `read` of them are in values_.
  struct Present {
    std::vector<Interval> intervals;
    std::uint32_t first = 0;
    std::uint32_t slots = 0;
    std::uint32_t read = 0;
    LabelTimes charged{};
  };
  struct Open {
    SDL_GPUCommandBuffer *cmd;
    std::uint32_t slot;
  };
  static void add(LabelTimes &times, const char *label, std::uint64_t ns);
  std::uint32_t write(SDL_GPUCommandBuffer *cmd);
  // The oldest pending present, read when the GPU has finished it, or waited for when `wait`.
  bool resolveOldest(bool wait);

  SDL_GPUDevice *device_;
  SDL_GPUTimestampPool *pool_ = nullptr;
  std::uint32_t next_ = 0;
  std::uint32_t used_ = 0;
  std::vector<Open> open_;
  // Each slot's time once read; an interval may start in an earlier present, already read.
  std::vector<std::uint64_t> values_;
  Present current_;
  std::deque<Present> pending_;
  std::vector<LabelTimes> resolved_;
};

} // namespace psx::render
