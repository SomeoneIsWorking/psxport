// gpu_perf.cpp — the cost lines on `perf` (run end) and `perfframe` (per frame and present), the planned cadence and
// the wall-clock present series on `playcheck`.

#include "gpu_perf.h"

#include "display_presenter.h"

#include <cmath>
#include <cstdlib>
#include <format>
#include <string>
#include <string_view>

namespace {

using psx::render::GpuWork;

inline double ms_between(std::chrono::steady_clock::time_point a, std::chrono::steady_clock::time_point b) {
  return std::chrono::duration<double, std::milli>(b - a).count();
}

constexpr double kVblankMs = 1000.0 / 60.0; // the simulated display, 60.00 Hz

constexpr std::array<const char *, 7> kSpanNames{
    "pre", "padfence", "audio", "game-logic", "present", "replay", "other"};

struct GpuCount {
  const char *name;
  std::uint64_t GpuWork::*field;
  double scale;
  const char *unit;
};
constexpr std::array<GpuCount, 13> kGpuCountNames{{
    {"draws", &GpuWork::draws, 1.0, "draws"},
    {"pipeline binds", &GpuWork::pipelineBinds, 1.0, "binds"},
    {"render passes", &GpuWork::renderPasses, 1.0, "passes"},
    {"target syncs", &GpuWork::syncs, 1.0, "syncs"},
    {"texture copies", &GpuWork::textureCopies, 1.0, "copies"},
    {"triangles", &GpuWork::triangles, 1e-3, "ktri"},
    {"replaced triangles", &GpuWork::replacedTriangles, 1e-3, "ktri"},
    {"smooth triangles", &GpuWork::smoothTriangles, 1e-3, "ktri"},
    {"pixels", &GpuWork::pixels, 1e-6, "Mpx"},
    {"shaded pixels", &GpuWork::shadedPixels, 1e-6, "Mpx"},
    {"copy pixels", &GpuWork::copyPixels, 1e-6, "Mpx"},
    {"upload", &GpuWork::uploadBytes, 1.0 / 1024.0, "KiB"},
    {"in-betweens refused", &GpuWork::inBetweensRefused, 1.0, "in-betweens"},
}};

// Per-frame work is printed in millions of the clock's unit.
const char *workUnit(lucent::perf::WorkUnit unit) {
  return unit == lucent::perf::WorkUnit::instructions ? "Minsn" : "cpu-ms";
}

const char *workSource(lucent::perf::WorkUnit unit) {
  return unit == lucent::perf::WorkUnit::instructions
             ? "user-space instructions retired (perf_event, per product thread)"
             : "thread CPU time (no instruction counter on this host), NOT instructions";
}

} // namespace

GpuPerf::Span GpuPerf::spanOf(Phase phase) {
  switch (phase) {
  case Phase::PadFence:
    return Span::PadFence;
  case Phase::Audio:
    return Span::Audio;
  case Phase::Present:
    return Span::Present;
  case Phase::GameLogic:
    return Span::GameLogic;
  case Phase::Replay:
    return Span::Replay;
  }
  return Span::Other;
}

int GpuPerf::perfOn() {
  if (--mPerfRecheck <= 0) {
    mPerf = lucent::channel_on("perf");
    mPerfRecheck = 30;
  }
  return mPerf;
}

void GpuPerf::charge() {
  const std::uint64_t now = mClock.now();
  const Span span = mDepth != 0 ? mOpen[mDepth - 1] : mOutside;
  mFrame[static_cast<std::size_t>(span)] += now - mLast;
  mLast = now;
}

void GpuPerf::frameBegin() {
  if (!perfOn()) {
    mClock.stop();
    return;
  }
  if (mDepth != 0) {
    lucent::error("perf", "a logic frame began inside the {} phase", kSpanNames[static_cast<std::size_t>(mOpen[0])]);
    std::abort();
  }
  mClock.start();
  mFrameStart = mLast = mClock.now();
  mFrame = {};
  mOutside = Span::Pre;
}

void GpuPerf::markPre() {
  if (mPerf <= 0) {
    return;
  }
  charge();
  mOutside = Span::Other;
}

void GpuPerf::phaseBegin(Phase phase) {
  if (mPerf <= 0) {
    return;
  }
  if (mDepth == kMaxDepth) {
    lucent::error("perf", "phases nest deeper than {}", kMaxDepth);
    std::abort();
  }
  charge();
  mOpen[mDepth++] = spanOf(phase);
}

void GpuPerf::phaseEnd(Phase phase) {
  if (mPerf <= 0) {
    return;
  }
  if (mDepth == 0 || mOpen[mDepth - 1] != spanOf(phase)) {
    lucent::error("perf",
                  "the {} phase ended while it was not the innermost open phase",
                  kSpanNames[static_cast<std::size_t>(spanOf(phase))]);
    std::abort();
  }
  charge();
  --mDepth;
}

void GpuPerf::frameEnd() {
  if (mPerf <= 0) {
    return;
  }
  charge();
  if (mDepth != 0) {
    lucent::error("perf", "a logic frame ended inside the {} phase", kSpanNames[static_cast<std::size_t>(mOpen[0])]);
    std::abort();
  }
  for (std::size_t span = 0; span < kSpans; ++span) {
    mSpanWork[span].add(mFrame[span]);
  }
  mOperations.end_frame();
  const std::uint64_t total = mLast - mFrameStart;
  mFrameWork.add(total);
  mRenderWork.add(mRenderFrame);
  mThreadsWork.add(total + mRenderFrame);
  mRenderFrame = 0;
  ++mMeteredFrames;
  lucent::debug(mFrameChannel,
                "frame {} {}: pre={} padfence={} audio={} game-logic={} present={} replay={} other={} total={}",
                mMeteredFrames,
                mClock.unit() == lucent::perf::WorkUnit::instructions ? "insn" : "cpu-ns",
                mFrame[0],
                mFrame[1],
                mFrame[2],
                mFrame[3],
                mFrame[4],
                mFrame[5],
                mFrame[6],
                total);
}

void GpuPerf::presentWork(const psx::render::GpuWork &work) {
  if (mPerf <= 0) {
    return;
  }
  for (std::size_t count = 0; count < kGpuCounts; ++count) {
    mGpuWork[count].add(work.*kGpuCountNames[count].field);
  }
  lucent::debug(mFrameChannel,
                "present gpu: draws={} binds={} passes={} syncs={} copies={} triangles={} replaced-triangles={} "
                "smooth-triangles={} pixels={} shaded-pixels={} "
                "copy-pixels={} upload-bytes={} in-betweens-refused={}",
                work.draws,
                work.pipelineBinds,
                work.renderPasses,
                work.syncs,
                work.textureCopies,
                work.triangles,
                work.replacedTriangles,
                work.smoothTriangles,
                work.pixels,
                work.shadedPixels,
                work.copyPixels,
                work.uploadBytes,
                work.inBetweensRefused);
}

void GpuPerf::presentGpuTime(std::span<const psx::render::SubmitTime> labels, bool stamped) {
  mGpuTimeStamped = stamped;
  std::uint64_t total = 0;
  std::string line;
  for (const psx::render::SubmitTime &label : labels) {
    if (label.where == nullptr) {
      continue;
    }
    total += label.ns;
    line += std::format(" {}={:.3f}", label.where, static_cast<double>(label.ns) * 1e-6);
    std::size_t slot = 0;
    while (slot + 1 < mGpuLabelTime.size() && mGpuLabelTime[slot].where != nullptr &&
           std::string_view(mGpuLabelTime[slot].where) != label.where) {
      ++slot;
    }
    mGpuLabelTime[slot].where = mGpuLabelTime[slot].where != nullptr ? mGpuLabelTime[slot].where : label.where;
    mGpuLabelTime[slot].ns += label.ns;
    mGpuLabelTime[slot].submits += label.submits;
  }
  mGpuTime.add(total);
  lucent::debug(mFrameChannel, "present gpu-ms: total={:.3f}{}", static_cast<double>(total) * 1e-6, line);
}

void GpuPerf::planned(const psx::present::PresentNote &note, double fieldMs) {
  mSecond.logic = note.logic;
  // One present for a logic frame of two fields: its in-between was not planned.
  mPicture.alone = note.parts == 1 && note.fields > 1 && mInBetweensPlanned;
  mPicture.logic = note.logic;
  mPicture.inBetween = note.from.has_value();
  mPicture.plannedMs = mPlanHeldFields * fieldMs;
  mSecond.alone += mPicture.alone ? 1 : 0;
  mInBetweensPlanned = mInBetweensPlanned || note.parts > 1;
  ++mPlannedPresents;
  mFieldMs = fieldMs;
  std::optional<double> moment;
  if (note.shown) {
    const auto shown = static_cast<double>(*note.shown);
    moment = note.from ? static_cast<double>(*note.from) + note.t * (shown - static_cast<double>(*note.from)) : shown;
  }
  const double heldMs = mPlanHeldFields * fieldMs;
  mPlanHeldFields = 0.0;
  if (!mPlanDueMs) {
    mPlanDueMs = 0.0;
    mVblankIndex = 0;
    mNextVblankMs = 0.0;
    mPlanMoment = moment;
    return;
  }
  const double due = *mPlanDueMs + heldMs;
  while (mNextVblankMs < due) {
    showOnVblank(mPlanMoment);
    mNextVblankMs = static_cast<double>(++mVblankIndex) * kVblankMs;
  }
  mPlanDueMs = due;
  mPlanMoment = moment;
}

void GpuPerf::showOnVblank(std::optional<double> moment) {
  ++mVblanks;
  if (mHaveShown && moment && mShownMoment) {
    ++mSteps[static_cast<int>(std::lround((*moment - *mShownMoment) * 100.0))];
  } else if (mHaveShown) {
    ++mUnknownSteps;
  }
  mHaveShown = true;
  mShownMoment = moment;
}

void GpuPerf::restartPresentSeries() {
  mHavePresent = false;
  mLastShown.reset();
  mSecond = {};
  mHeldFields = 0.0;
  mPlanDueMs.reset();
  mPlanHeldFields = 0.0;
  mHaveShown = false;
  mVblankIndex = 0;
}

void GpuPerf::presented(clk_time_point at, double vsyncPeriodMs) {
  const double heldFields = mHeldFields > 0.0 ? mHeldFields : 1.0;
  mHeldFields = 0.0;
  if (!mHavePresent) {
    mHavePresent = true;
    mLastPresent = at;
    return;
  }
  const double interval = ms_between(mLastPresent, at);
  mLastPresent = at;
  mFrames.add(interval);
  ++mPresents.intervals;
  if (vsyncPeriodMs > 0.0) {
    mPresents.vsyncPeriodMs = vsyncPeriodMs;
  }
  if (mPresents.vsyncPeriodMs > 0.0 && interval > (heldFields * mFieldMs) + (0.5 * mPresents.vsyncPeriodMs)) {
    ++mPresents.missed;
    ++mSecond.missed;
    ++mMissRun;
    mPresents.longestMissRun = mMissRun > mPresents.longestMissRun ? mMissRun : mPresents.longestMissRun;
  } else {
    mMissRun = 0;
  }
}

void GpuPerf::shown(double lateMs, double showMs) {
  mLate.add(lateMs);
  mShow.add(showMs);
  ++mSecond.pictures;
  mSecond.late += lateMs > kLateMs ? 1 : 0;
  mSecond.held += showMs > kLateMs ? 1 : 0;
  mSecond.worstLateMs = std::max(mSecond.worstLateMs, lateMs);
  mSecond.worstHeldMs = std::max(mSecond.worstHeldMs, showMs);
  const clk_time_point now = std::chrono::steady_clock::now();
  mPicture.atMs = std::chrono::duration<double, std::milli>(now.time_since_epoch()).count();
  mPicture.intervalMs = mLastShown ? ms_between(*mLastShown, now) : 0.0;
  mPicture.lateMs = lateMs;
  mPicture.showMs = showMs;
  mPicture.place = mPlace;
  mPictures.add(mPicture);
  mPicture = {};
  mLastShown = now;
  endSecond(now);
}

void GpuPerf::endSecond(clk_time_point now) {
  if (mSecond.start == clk_time_point{}) {
    mSecond.start = now;
    return;
  }
  const double lasted = ms_between(mSecond.start, now);
  if (lasted < 1000.0) {
    return;
  }
  if (mSecond.missed + mSecond.late + mSecond.held + mSecond.dropped + mSecond.alone > 0) {
    lucent::info("playcheck",
                 "second to logic {}: {} pictures in {:.0f} ms; missed {}, in-betweens dropped {}, none planned {}; "
                 "ready late {} (worst {:.1f} ms), held by the display {} (worst {:.1f} ms), worst build {:.1f} ms",
                 mSecond.logic,
                 mSecond.pictures,
                 lasted,
                 mSecond.missed,
                 mSecond.dropped,
                 mSecond.alone,
                 mSecond.late,
                 mSecond.worstLateMs,
                 mSecond.held,
                 mSecond.worstHeldMs,
                 mSecond.worstBuildMs);
  }
  mSecond = {.start = now, .logic = mSecond.logic};
}

void GpuPerf::report() const {
  lucent::info("playcheck", "presents: {}", presentSummary());
  lucent::info("playcheck", "cadence: {}", cadenceSummary());
  lucent::info("playcheck", "late: {}", lateSummary());
  reportCost();
}

void GpuPerf::reportCost() const {
  const lucent::perf::WorkUnit unit = mClock.unit();
  const char *unitName = workUnit(unit);
  lucent::debug("perf",
                "cpu run-end: {} logic frames metered in {}; {} product thread(s) uncounted",
                mMeteredFrames,
                workSource(unit),
                mClock.uncounted_threads());
  const auto line = [&](const char *name, const lucent::perf::CountHistogram &work) {
    lucent::debug("perf",
                  "cpu {}: p50 {:.3f} p99 {:.3f} max {:.3f} {}/frame, total {:.1f} {}",
                  name,
                  static_cast<double>(work.percentile(0.50)) * 1e-6,
                  static_cast<double>(work.percentile(0.99)) * 1e-6,
                  static_cast<double>(work.max()) * 1e-6,
                  unitName,
                  static_cast<double>(work.total()) * 1e-6,
                  unitName);
  };
  for (std::size_t span = 0; span < kSpans; ++span) {
    line(kSpanNames[span], mSpanWork[span]);
  }
  line("frame", mFrameWork);
  line("render-thread", mRenderWork);
  line("all-threads", mThreadsWork);
  mOperations.report();
  if (mGpuTime.count() != 0) {
    lucent::debug("perf",
                  "gpu time: p50 {:.3f} p99 {:.3f} max {:.3f} ms/present over {} presents, total {:.1f} ms; {}",
                  static_cast<double>(mGpuTime.percentile(0.50)) * 1e-6,
                  static_cast<double>(mGpuTime.percentile(0.99)) * 1e-6,
                  static_cast<double>(mGpuTime.max()) * 1e-6,
                  mGpuTime.count(),
                  static_cast<double>(mGpuTime.total()) * 1e-6,
                  mGpuTimeStamped ? "from GPU timestamps"
                                  : "each submit waited for, so the CPU and GPU ran serialized");
    for (const psx::render::SubmitTime &label : mGpuLabelTime) {
      if (label.where != nullptr) {
        lucent::debug("perf",
                      "gpu time {}: {:.3f} ms/present, {} spans, total {:.1f} ms",
                      label.where,
                      static_cast<double>(label.ns) * 1e-6 / static_cast<double>(mGpuTime.count()),
                      label.submits,
                      static_cast<double>(label.ns) * 1e-6);
      }
    }
  }
  lucent::debug("perf", "gpu run-end: {} record presents metered", mGpuWork[0].count());
  for (std::size_t count = 0; count < kGpuCounts; ++count) {
    const GpuCount &named = kGpuCountNames[count];
    const lucent::perf::CountHistogram &work = mGpuWork[count];
    lucent::debug("perf",
                  "gpu {}: p50 {:.3f} p99 {:.3f} max {:.3f} {}/present, total {:.1f} {}",
                  named.name,
                  static_cast<double>(work.percentile(0.50)) * named.scale,
                  static_cast<double>(work.percentile(0.99)) * named.scale,
                  static_cast<double>(work.max()) * named.scale,
                  named.unit,
                  static_cast<double>(work.total()) * named.scale,
                  named.unit);
  }
}

std::string GpuPerf::cadenceSummary() const {
  std::string steps;
  for (const auto &[hundredths, vblanks] : mSteps) {
    steps += std::format(" {:.2f}x{}", static_cast<double>(hundredths) / 100.0, vblanks);
  }
  return std::format("vblanks={} planned_presents={} unknown={} logic ticks advanced per 60.00 Hz vblank:{}",
                     mVblanks,
                     mPlannedPresents,
                     mUnknownSteps,
                     steps);
}

std::string GpuPerf::lateSummary() const {
  return std::format("ready past its time p50={:.2f}ms p99={:.2f}ms worst={:.2f}ms; handing it to the display "
                     "p50={:.2f}ms p99={:.2f}ms worst={:.2f}ms; in-betweens dropped for a GPU behind: {}",
                     mLate.percentileMs(0.50),
                     mLate.percentileMs(0.99),
                     mLate.worstMs(),
                     mShow.percentileMs(0.50),
                     mShow.percentileMs(0.99),
                     mShow.worstMs(),
                     mDroppedInBetweens);
}

std::string GpuPerf::presentSummary() const {
  const double missedPct =
      mPresents.intervals != 0 ? 100.0 * (double)mPresents.missed / (double)mPresents.intervals : 0.0;
  return std::format("intervals={} p50={:.2f}ms p99={:.2f}ms worst={:.2f}ms vsync={:.2f}ms "
                     "missed={} ({:.2f}%) longest_miss_run={} beyond_range={}",
                     mPresents.intervals,
                     mFrames.percentileMs(0.50),
                     mFrames.percentileMs(0.99),
                     mFrames.worstMs(),
                     mPresents.vsyncPeriodMs,
                     mPresents.missed,
                     missedPct,
                     mPresents.longestMissRun,
                     mFrames.beyondRange());
}
