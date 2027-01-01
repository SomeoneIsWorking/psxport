// psx::debug::QuietReport — a bug report another program asked for (ReportEndpoint), saved while the game runs on: no
// form, no hold, nothing on the screen. It carries what the form's report does, the settings, the end of the log, and
// the next presents at full size with the time and frame of each.
//
// The guest thread only takes things into memory: the motion clip in pieces, at each present the picture (a GPU copy
// it does not wait for), at a frame's seal the draw list, at the field after that frame was shown the machine. A
// thread of low priority then writes the files and answers. Issue-sized: the pictures stop at kMostPictureBytes.
#pragma once

#include "guest_report.h"
#include "performance_report.h"

#include <lucent/bug_report.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <future>
#include <optional>
#include <string>
#include <vector>

class Core;

namespace psx::present {
class FrameRecord;
struct PresentNote;
} // namespace psx::present

namespace psx::debug {

class QuietReport {
public:
  QuietReport() = default;
  // Waits for a report being written; one still being taken is refused.
  ~QuietReport();
  QuietReport(const QuietReport &) = delete;
  QuietReport &operator=(const QuietReport &) = delete;

  // From the request until the report is saved.
  bool active() const {
    return mDraft.has_value() || mWriting.valid();
  }
  void begin(Core &core, lucent::bug_report::Draft draft, int presents);

  void frameSealed(Core &core, const psx::present::FrameRecord &record);
  void presented(Core &core, const psx::present::PresentNote &note);
  void atFieldBoundary(Core &core);

private:
  static constexpr std::size_t kMostPictureBytes = 512u << 20;

  void takeMachine(Core &core);
  void write(Core &core);

  std::optional<lucent::bug_report::Draft> mDraft;
  int mWanted = 0;                    // presents
  std::vector<std::string> mPresents; // each one's line of presents.jsonl
  std::optional<std::size_t> mScreen; // the present that shows the reference's frame whole
  std::chrono::steady_clock::time_point mBegan;
  int mFields = 0;
  bool mClipLeft = false;
  bool mMachineTaken = false;
  GuestReport mGuest;
  PerformanceReport mPerformance;
  // The guest thread's cost: the longest single step, and all of them.
  std::chrono::steady_clock::duration mLongest{};
  std::chrono::steady_clock::duration mSpent{};
  std::future<void> mWriting;
};

} // namespace psx::debug
