// psx::debug::BugReportSession — the in-app bug report, from the B key to a saved report folder.
//
// The report itself (folder, report.json, README.md, the RmlUi form) is the shared bug-report
// library's (shared/bug-report). This owner is the PSX half: WHEN a report is taken, WHAT it
// carries, and holding the game still while the player writes it.
//
// A report is taken across frame boundaries, so the screenshot and the reference picture are the same frame:
//   1. `request()` — the B key, the menu's Report a Problem (HostInput) or the REPL. Nothing happens mid-frame.
//   2. The next field begins and the session opens its draft: the next logic frame the presenter seals
//      (FramePresenter::commit) hands it the device's drawing of that frame, the reference picture.
//   3. The first present that shows that frame whole (no in-between) is the screenshot.
//   4. The field after both begins: the session captures the last second of presents as a clip, the pad
//      recording up to it, the card it started from and the state, opens the form and holds the field
//      until the player saves or cancels. A saved report gets a zip for an issue (report_archive.h) and a page
//      that says where it lies.
//
// A field run that seals or shows no frame within a few fields still gets a report: the newest present as the
// screenshot, and a fact saying which picture is missing. The title selector runs no guest, so its report
// carries the screen and the clip only.
//
// A crash writes its own report to the same folder (CrashReport), armed here once a title's pad session has started
// in a run that keeps reports: a shown window, or one that names PSXPORT_BUG_REPORT_DIR.
#pragma once

#include "crash_report.h"
#include "draw_list_report.h"
#include "rgb24_picture.h"

#include <lucent/bug_report.h>

#include <cstdint>
#include <filesystem>
#include <future>
#include <optional>
#include <string_view>

class Core;

namespace psx::present {
class FrameRecord;
struct PresentNote;
} // namespace psx::present

namespace psx::debug {

class BugReportSession {
public:
  // Ask for a report at the next frame boundary. Repeated requests before it opens are one report.
  void request();
  // A report is asked for and its form is not up yet.
  bool pending() const {
    return mState != State::Idle;
  }

  // Logic frame `record` was sealed: the device has drawn it into its draw area.
  void frameSealed(Core &core, const psx::present::FrameRecord &record);

  // A present described by `note` is on screen.
  void presented(Core &core, const psx::present::PresentNote &note);

  // The frame-boundary half, called at the start of every field (FieldTurn::beginField).
  void atFieldBoundary(Core &core);

private:
  enum class State : std::uint8_t { Idle, Requested, Capturing };

  void report(Core &core, lucent::bug_report::Draft &draft);
  std::optional<std::filesystem::path> reportRoot(Core &core) const;
  std::optional<lucent::bug_report::Draft> openDraft(Core &core) const;
  void armCrashReport(Core &core);
  // The newest present into the draft's screenshot.
  void shootScreen(Core &core);
  // The screenshot, motion clip and build: every report, the selector's included.
  void attachScreen(Core &core, lucent::bug_report::Draft &draft);
  // The reference, draw list, owner journal, pad recording, card and state: a title's report only.
  void attachGuest(Core &core, lucent::bug_report::Draft &draft);
  bool holdForm(Core &core, lucent::bug_report::Draft &draft);

  State mState = State::Idle;
  int mFieldsCapturing = 0;
  bool mPruned = false;
  bool mCrashArmTried = false;
  CrashReport mCrash;
  std::future<void> mCrashArchive; // the last run's crash report being packed
  std::optional<lucent::bug_report::Draft> mDraft;
  std::optional<psx::gpu::Rgb24Picture> mReference;
  DrawListReport mDraws;     // the reference frame's record
  std::uint64_t mSealed = 0; // the reference picture's record
  bool mScreenShot = false;
  bool mScreenMatches = false; // the screenshot shows the reference's frame
};

} // namespace psx::debug
