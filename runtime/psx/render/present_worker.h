// present_worker.h — PresentWorker: the thread a present's build runs on while the guest thread goes on.
#pragma once

#include <lucent/thread_work_counter.h>

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

namespace psx::render {

// One build at a time, in the order they are handed over.
class PresentWorker {
public:
  PresentWorker();
  ~PresentWorker();
  PresentWorker(const PresentWorker &) = delete;
  PresentWorker &operator=(const PresentWorker &) = delete;

  // `job` on the worker once the one before it is done; with `unit`, its work is counted in that unit.
  void run(std::function<void()> job, std::optional<lucent::perf::WorkUnit> unit);
  // Waits until no build runs; the work counted since the last settle.
  std::uint64_t settle();

private:
  void loop();

  std::mutex mutex_;
  std::condition_variable wake_;
  std::condition_variable idle_;
  std::function<void()> job_;
  std::optional<lucent::perf::WorkUnit> unit_;
  bool busy_ = false;
  bool stopping_ = false;
  std::uint64_t work_ = 0;
  std::optional<lucent::perf::ThreadWorkCounter> counter_; // the worker's alone
  std::thread thread_;                                     // last: started after the state it uses
};

} // namespace psx::render
