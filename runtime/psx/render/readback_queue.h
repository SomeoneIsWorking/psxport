// readback_queue.h — ReadbackQueue: GPU pictures copied to host memory while the game runs on. The guest thread records
// each copy into its own submit and goes on; a thread of the queue's own waits for the GPU and copies the pixels out,
// so a few transfer buffers serve any number of pictures.
#pragma once
#include "pixel_size.h"

#include <SDL3/SDL_gpu.h>

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace psx::render {

class RenderDevice;

class ReadbackQueue {
public:
  explicit ReadbackQueue(RenderDevice &device) : device_(device) {}
  ~ReadbackQueue();
  ReadbackQueue(const ReadbackQueue &) = delete;
  ReadbackQueue &operator=(const ReadbackQueue &) = delete;

  // Layers `layers` of the 4-byte `texture`, in that order, as the next picture. `cmd` draws what they hold; it is
  // submitted here.
  void submit(SDL_GPUCommandBuffer *cmd,
              SDL_GPUTexture *texture,
              const std::vector<std::uint32_t> &layers,
              present::PixelSize size,
              const char *where);
  // Every submitted picture is in host memory.
  bool drained() const;
  // The pictures in the order they were submitted, a refused one empty; waits for them, then lets every buffer go.
  std::vector<std::vector<std::uint8_t>> take();

private:
  struct Buffer {
    SDL_GPUTransferBuffer *transfer = nullptr;
    std::uint32_t bytes = 0;
  };
  struct Job {
    Buffer buffer;
    SDL_GPUFence *fence = nullptr; // null when the submit already waited, or failed
    bool failed = false;
  };

  Buffer freeBuffer(std::uint32_t bytes);
  void loop();
  bool copyOut(const Job &job, std::vector<std::uint8_t> &out);
  void stop();

  RenderDevice &device_;
  mutable std::mutex mutex_;
  std::condition_variable changed_;
  std::deque<Job> waiting_;
  std::size_t open_ = 0; // submitted, not yet in host memory
  std::vector<Buffer> free_;
  std::vector<SDL_GPUFence *> spent_;
  std::vector<std::vector<std::uint8_t>> pictures_;
  bool stopping_ = false;
  bool stopped_ = false; // the GPU finished no copy in time: the rest are not waited for
  std::thread thread_;
};

} // namespace psx::render
