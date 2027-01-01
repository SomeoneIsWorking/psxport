// gpu_perf.h — class GpuPerf — the product's cost and pacing meter (impl gpu_perf.cpp; REPL `debug perf`).
// Owned by Game. CPU work per logic frame by phase in a load-independent unit (WorkClock), GPU work per present
// (GpuWork), the planned present cadence, and the wall-clock present series of the play check. The name is stale:
// it meters CPU, GPU and pacing.
#pragma once
#include "frame_time_histogram.h"
#include "gpu_work.h"
#include "picture_history.h"

#include <lucent/count_histogram.h>
#include <lucent/log.h>
#include <lucent/operation_meter.h>
#include <lucent/work_clock.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>

namespace psx::present {
struct PresentNote;
}

class GpuPerf {
public:
  using clk_time_point = std::chrono::steady_clock::time_point;

  // The spans a title's frame driver brackets. A phase name states what the bracketed code IS; rename the phase
  // when the code it brackets changes. Phases nest: a phase's work excludes the phases opened inside it.
  enum class Phase : std::uint8_t {
    PadFence = 0,  // a per-frame input-edge fence, when the title has one
    Audio = 1,     // per-vblank sequencer tick + SPU field advance
    Present = 2,   // the CPU cost of presenting: VRAM upload + record/submit
    GameLogic = 3, // the per-frame game update itself
    Replay = 4,    // ReplayFrame's in-between runs of the title's draw section
  };

  // A phase for the extent of a scope.
  class PhaseScope {
  public:
    PhaseScope(GpuPerf &perf, Phase phase) : perf_(perf), phase_(phase) {
      perf_.phaseBegin(phase_);
    }
    ~PhaseScope() {
      perf_.phaseEnd(phase_);
    }
    PhaseScope(const PhaseScope &) = delete;
    PhaseScope &operator=(const PhaseScope &) = delete;
    PhaseScope(PhaseScope &&) = delete;
    PhaseScope &operator=(PhaseScope &&) = delete;

  private:
    GpuPerf &perf_;
    Phase phase_;
  };

  void frameBegin();            // top of the title FrameDriver: one logic frame begins
  void markPre();               // boundary between pre-tick host work and the guest tick
  void phaseBegin(Phase phase); // open a phase
  void phaseEnd(Phase phase);   // close it, charging its work to the phase
  void frameEnd();              // bottom of the title FrameDriver

  // Whether this frame is metered (the `perf` channel was on at its frameBegin).
  [[nodiscard]] bool counting() const {
    return mPerf > 0;
  }
  // Named work inside the phases, per call and per logic frame: the run-end `op` lines.
  lucent::perf::OperationMeter &operations() {
    return mOperations;
  }
  // The clock every product thread hands off on; a Coro takes it.
  lucent::perf::WorkClock &clock() {
    return mClock;
  }
  // The record rasterization of one present.
  void presentWork(const psx::render::GpuWork &work);
  // A present build's work on the render thread, handed over when the guest thread waits for it.
  void renderThreadWork(std::uint64_t work) {
    mRenderFrame += work;
  }
  // Diagnostic `gputime`: one present's GPU time by submit label, from GPU timestamps when `stamped`, else waited for
  // submit by submit.
  void presentGpuTime(std::span<const psx::render::SubmitTime> labels, bool stamped);

  // The next present holds its picture for `fields` more display fields: the deadline a pacer gave it.
  // Calls before one present add up.
  void heldFor(double fields) {
    mHeldFields += fields;
    mPlanHeldFields += fields;
  }
  // A present was scheduled with `note`, a display field lasting `fieldMs`: the planned cadence takes it.
  void planned(const psx::present::PresentNote &note, double fieldMs);
  // One picture reached the window at `at`. Always on: the play check reads it at run end. It is a miss
  // when it lands over half a period past the fields it was held for, one field when nothing paced it.
  // `vsyncPeriodMs` is the display's refresh period, 0 when unknown.
  void presented(clk_time_point at, double vsyncPeriodMs);
  // A scheduled present went out `lateMs` past its time (the work before it took too long), and handing it to the
  // display took `showMs` (the graphics driver held it). Always on, like the intervals.
  void shown(double lateMs, double showMs);
  // An in-between was not drawn because the GPU was still on the present before the last; an unmapped window draws it
  // all the same.
  void inBetweenDropped() {
    mPicture.dropped = true;
    ++mDroppedInBetweens;
    ++mSecond.dropped;
  }
  // The render thread took `ms` to make a present's GPU work.
  void builtIn(double ms) {
    mPicture.buildMs = std::max(mPicture.buildMs, ms);
    mSecond.worstBuildMs = std::max(mSecond.worstBuildMs, ms);
  }
  // Where the player is now; the pictures from here on carry it.
  void playerAt(const psx::debug::PlayerPlace &place) {
    mPlace = place;
  }
  // The last pictures, for a bug report.
  const psx::debug::PictureHistory &pictures() const {
    return mPictures;
  }
  // Forget the last present, so the next one opens no interval: the gap before a run's first step
  // is boot, not presentation, and so is the time a form held the game.
  void restartPresentSeries();
  // Run end: the wall-clock present series and the planned cadence on `playcheck`, the cost lines on `perf`.
  void report() const;

  struct PresentSeries {
    std::uint64_t intervals = 0;
    std::uint64_t missed = 0; // intervals over half a refresh past their held fields
    std::uint64_t longestMissRun = 0;
    double vsyncPeriodMs = 0.0;
  };
  PresentSeries presentSeries() const {
    return mPresents;
  }
  const psx::frame::FrameTimeHistogram &presentIntervals() const {
    return mFrames;
  }

private:
  // What went wrong with the pictures of about one second. A second with trouble is one `playcheck` line, written as it
  // ends, so a run that is killed still says when and why the picture rate fell.
  struct Second {
    clk_time_point start{};
    std::uint32_t logic = 0; // the logic frame it ends at
    int pictures = 0;
    int missed = 0;  // as PresentSeries::missed
    int late = 0;    // ready over kLateMs past their time
    int held = 0;    // handed to the display in over kLateMs
    int dropped = 0; // in-betweens skipped for a GPU behind
    int alone = 0;   // logic frames planned with no in-between
    double worstLateMs = 0.0;
    double worstHeldMs = 0.0;
    double worstBuildMs = 0.0;
  };
  static constexpr double kLateMs = psx::debug::PictureTime::kUnevenMs;
  void endSecond(clk_time_point now);
  Second mSecond;
  bool mInBetweensPlanned = false; // the run has planned one, so their absence says something

  psx::debug::PictureHistory mPictures;
  psx::debug::PictureTime mPicture; // the next one to be shown
  psx::debug::PlayerPlace mPlace;
  std::optional<clk_time_point> mLastShown;

  std::string presentSummary() const;
  std::string cadenceSummary() const;
  std::string lateSummary() const;
  void reportCost() const;
  void showOnVblank(std::optional<double> moment);

  // Where a frame's work is charged: the title's phases, the work before markPre, and the rest of the frame.
  enum class Span : std::uint8_t { Pre, PadFence, Audio, GameLogic, Present, Replay, Other, Count };
  static constexpr std::size_t kSpans = static_cast<std::size_t>(Span::Count);
  static Span spanOf(Phase phase);
  void charge();

  // Cached channel state, re-checked lazily: present()/native_step run from BOOT, long before the
  // REPL `debug perf` line is processed, so a one-shot latch would pin it OFF. Re-read every N frames.
  int mPerf = -1; // -1 = unknown, 0/1 cached
  long mPerfRecheck = 0;
  lucent::Channel mFrameChannel{"perfframe"};

  lucent::perf::WorkClock mClock;
  lucent::perf::OperationMeter mOperations{mClock};
  std::uint64_t mFrameStart = 0;
  std::uint64_t mLast = 0; // the clock at the last boundary
  std::array<std::uint64_t, kSpans> mFrame{};
  static constexpr std::size_t kMaxDepth = 4;
  std::array<Span, kMaxDepth> mOpen{};
  std::size_t mDepth = 0;
  Span mOutside = Span::Pre; // charged while no phase is open
  std::array<lucent::perf::CountHistogram, kSpans> mSpanWork;
  lucent::perf::CountHistogram mFrameWork;
  std::uint64_t mRenderFrame = 0; // the render thread's, since the last logic frame ended
  lucent::perf::CountHistogram mRenderWork;
  lucent::perf::CountHistogram mThreadsWork; // the guest thread's frame and the render thread's
  std::uint64_t mMeteredFrames = 0;

  static constexpr std::size_t kGpuCounts = 13; // kGpuCountNames
  std::array<lucent::perf::CountHistogram, kGpuCounts> mGpuWork;
  lucent::perf::CountHistogram mGpuTime; // ns per present
  bool mGpuTimeStamped = false;
  static constexpr std::size_t kGpuLabels = 16;
  std::array<psx::render::SubmitTime, kGpuLabels> mGpuLabelTime{};

  // The planned schedule shown on a simulated 60.00 Hz display: each vblank shows the newest present due by it.
  double mPlanHeldFields = 0.0;
  std::optional<double> mPlanDueMs; // the last planned present's
  std::optional<double> mPlanMoment;
  double mNextVblankMs = 0.0;
  bool mHaveShown = false;
  std::optional<double> mShownMoment;
  std::uint64_t mVblankIndex = 0; // since the plan restarted
  std::uint64_t mVblanks = 0;
  std::uint64_t mPlannedPresents = 0;
  std::uint64_t mUnknownSteps = 0;
  std::map<int, std::uint64_t> mSteps; // hundredths of a logic tick advanced per vblank

  // Present-to-present intervals for the whole run. Only the distribution of what reached the window says
  // whether any frame missed.
  psx::frame::FrameTimeHistogram mFrames;
  psx::frame::FrameTimeHistogram mLate;
  psx::frame::FrameTimeHistogram mShow;
  std::uint64_t mDroppedInBetweens = 0;
  PresentSeries mPresents;
  std::uint64_t mMissRun = 0;
  clk_time_point mLastPresent{};
  bool mHavePresent = false;
  double mHeldFields = 0.0;        // paced since the last present
  double mFieldMs = 1000.0 / 60.0; // a display field, by the last plan

  int perfOn();
};
