// present_worker.cpp — see present_worker.h.
#include "present_worker.h"

#include <utility>

namespace psx::render {

PresentWorker::PresentWorker()
    : thread_([this] {
        loop();
      }) {}

PresentWorker::~PresentWorker() {
  {
    const std::lock_guard lock(mutex_);
    stopping_ = true;
  }
  wake_.notify_one();
  thread_.join();
}

void PresentWorker::run(std::function<void()> job, std::optional<lucent::perf::WorkUnit> unit) {
  std::unique_lock lock(mutex_);
  idle_.wait(lock, [this] {
    return !busy_;
  });
  job_ = std::move(job);
  unit_ = unit;
  busy_ = true;
  lock.unlock();
  wake_.notify_one();
}

std::uint64_t PresentWorker::settle() {
  std::unique_lock lock(mutex_);
  idle_.wait(lock, [this] {
    return !busy_;
  });
  return std::exchange(work_, 0);
}

void PresentWorker::loop() {
  std::unique_lock lock(mutex_);
  for (;;) {
    wake_.wait(lock, [this] {
      return busy_ || stopping_;
    });
    if (!busy_) {
      return;
    }
    std::function<void()> job = std::move(job_);
    const std::optional<lucent::perf::WorkUnit> unit = unit_;
    lock.unlock();
    if (unit && (!counter_ || counter_->unit() != *unit)) {
      counter_.reset();
      counter_.emplace(*unit);
    }
    const bool counted = unit && counter_->valid();
    const std::uint64_t before = counted ? counter_->read() : 0;
    job();
    const std::uint64_t work = counted ? counter_->read() - before : 0;
    job = nullptr;
    lock.lock();
    work_ += work;
    busy_ = false;
    idle_.notify_all();
  }
}

} // namespace psx::render
