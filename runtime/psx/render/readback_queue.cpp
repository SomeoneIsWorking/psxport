#include "readback_queue.h"

#include "render_device.h"

#include <lucent/log.h>

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <utility>

namespace psx::render {
namespace {

// A GPU that has not finished a copy after this long has stopped; the render device's own bound latches the fault.
constexpr Uint64 kLongestWaitMs = 5000;

} // namespace

ReadbackQueue::~ReadbackQueue() {
  stop();
}

ReadbackQueue::Buffer ReadbackQueue::freeBuffer(std::uint32_t bytes) {
  {
    const std::lock_guard lock(mutex_);
    const auto found = std::ranges::find(free_, bytes, &Buffer::bytes);
    if (found != free_.end()) {
      const Buffer buffer = *found;
      free_.erase(found);
      return buffer;
    }
  }
  return {device_.makeTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, bytes), bytes};
}

void ReadbackQueue::submit(SDL_GPUCommandBuffer *cmd,
                           SDL_GPUTexture *texture,
                           const std::vector<std::uint32_t> &layers,
                           present::PixelSize size,
                           const char *where) {
  const std::uint32_t layerBytes = static_cast<std::uint32_t>(size.width) * static_cast<std::uint32_t>(size.height) * 4;
  Job job{.buffer = freeBuffer(layerBytes * static_cast<std::uint32_t>(layers.size()))};
  if (job.buffer.transfer != nullptr) {
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    for (std::size_t i = 0; i < layers.size(); ++i) {
      SDL_GPUTextureRegion source = {};
      source.texture = texture;
      source.layer = layers[i];
      source.w = static_cast<Uint32>(size.width);
      source.h = static_cast<Uint32>(size.height);
      source.d = 1;
      SDL_GPUTextureTransferInfo destination = {};
      destination.transfer_buffer = job.buffer.transfer;
      destination.offset = layerBytes * static_cast<std::uint32_t>(i);
      destination.pixels_per_row = static_cast<Uint32>(size.width);
      destination.rows_per_layer = static_cast<Uint32>(size.height);
      SDL_DownloadFromGPUTexture(copy, &source, &destination);
    }
    SDL_EndGPUCopyPass(copy);
  }
  job.fence = device_.submitFenced(cmd, where);
  job.failed = job.buffer.transfer == nullptr || device_.faulted();
  {
    const std::lock_guard lock(mutex_);
    waiting_.push_back(job);
    ++open_;
  }
  if (!thread_.joinable()) {
    thread_ = std::thread([this] {
      loop();
    });
  }
  changed_.notify_all();
}

bool ReadbackQueue::drained() const {
  const std::lock_guard lock(mutex_);
  return open_ == 0;
}

std::vector<std::vector<std::uint8_t>> ReadbackQueue::take() {
  stop();
  return std::exchange(pictures_, {});
}

// The thread finishes what was submitted first; the device's own release calls stay on the guest thread.
void ReadbackQueue::stop() {
  if (thread_.joinable()) {
    {
      const std::lock_guard lock(mutex_);
      stopping_ = true;
    }
    changed_.notify_all();
    thread_.join();
    stopping_ = false;
  }
  for (Buffer &buffer : free_) {
    device_.release(buffer.transfer);
  }
  free_.clear();
  for (SDL_GPUFence *&fence : spent_) {
    device_.release(fence);
  }
  spent_.clear();
}

void ReadbackQueue::loop() {
  std::unique_lock lock(mutex_);
  for (;;) {
    changed_.wait(lock, [this] {
      return stopping_ || !waiting_.empty();
    });
    if (waiting_.empty()) {
      return;
    }
    const Job job = waiting_.front();
    waiting_.pop_front();
    lock.unlock();
    std::vector<std::uint8_t> picture;
    if (!copyOut(job, picture)) {
      picture.clear();
      lucent::warn("readback", "the GPU gave no picture");
    }
    lock.lock();
    pictures_.push_back(std::move(picture));
    if (job.buffer.transfer != nullptr) {
      free_.push_back(job.buffer);
    }
    if (job.fence != nullptr) {
      spent_.push_back(job.fence);
    }
    --open_;
  }
}

bool ReadbackQueue::copyOut(const Job &job, std::vector<std::uint8_t> &out) {
  if (job.failed || stopped_) {
    return false;
  }
  const Uint64 until = SDL_GetTicks() + kLongestWaitMs;
  while (!device_.retired(job.fence)) {
    if (SDL_GetTicks() >= until) {
      stopped_ = true;
      return false;
    }
    SDL_Delay(1);
  }
  const MappedTransfer mapped(device_.handle(), job.buffer.transfer);
  if (!mapped) {
    return false;
  }
  out.assign(mapped.bytes(), mapped.bytes() + job.buffer.bytes);
  return true;
}

} // namespace psx::render
