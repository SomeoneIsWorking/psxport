#include "bug_report_session.h"

#include "config_vars.h"
#include "core.h"
#include "display_presenter.h"
#include "frame_record.h"
#include "game.h"
#include "render_state.h"
#include "report_archive.h"
#include "report_endpoint.h"
#include "watchdog.h"

#include <bug_report/form.h>
#include <lucent/bug_report.h>
#include <lucent/log.h>

#include <chrono>
#include <system_error>
#include <utility>

namespace psx::debug {

namespace {

constexpr const char *kScreenshotFile = "screen.png";
constexpr const char *kClipFile = "motion.png";

// The running title, not the collection it was picked from.
std::string applicationName(const Game &game) {
  return std::string(game.title != nullptr       ? game.title->displayName
                     : !game.productName.empty() ? game.productName
                                                 : game.userDataName());
}

} // namespace

void BugReportSession::request() {
  if (mState == State::Idle) {
    mState = State::Requested;
  }
}

void BugReportSession::frameSealed(Core &core, const psx::present::FrameRecord &record) {
  mQuiet.frameSealed(core, record);
  if (mState == State::Capturing && !mGuest.reference) {
    mGuest.takeFrame(core, record);
  }
}

void BugReportSession::presented(Core &core, const psx::present::PresentNote &note) {
  mQuiet.presented(core, note);
  if (mState != State::Capturing || !mGuest.reference || mScreenShot || note.shown != mGuest.sealed || note.from) {
    return;
  }
  shootScreen(core);
  mGuest.referenceShown = mScreenShot;
}

void BugReportSession::shootScreen(Core &core) {
  std::string error;
  const std::optional<std::filesystem::path> path = mDraft->path_for(kScreenshotFile, error);
  if (!path) {
    lucent::warn("bugreport", "{} is not in the report: {}", kScreenshotFile, error);
    mScreenShot = true;
    return;
  }
  core.game->render().presentShot(path->string().c_str());
  mGuest.draws.place(core.game->render().placement());
  std::error_code exists;
  mScreenShot = std::filesystem::exists(*path, exists);
}

void BugReportSession::atFieldBoundary(Core &core) {
  if (!mPruned) {
    // Once per process, before this process can have a draft of its own: a draft folder left by a
    // run that died mid-report is removed.
    mPruned = true;
    if (const std::optional<std::filesystem::path> root = reportRoot(core)) {
      lucent::bug_report::Draft::prune_abandoned(*root);
      mCrashArchive = std::async(std::launch::async, archiveNewestCrash, *root);
    }
  }
  armCrashReport(core);
  serviceEndpoint(core);
  switch (mState) {
  case State::Idle:
    return;
  case State::Requested:
    mDraft = openDraft(core);
    mGuest = {};
    mPerformance.take(core); // before the capture's own work
    mScreenShot = false;
    mFieldsCapturing = 0;
    mState = mDraft ? State::Capturing : State::Idle;
    return;
  case State::Capturing:
    if (!mScreenShot && ++mFieldsCapturing < kReferenceWaitFields) {
      return;
    }
    if (!mScreenShot) {
      shootScreen(core);
    }
    report(core, *mDraft);
    mState = State::Idle;
    mDraft.reset();
    mGuest = {};
    return;
  }
}

// A panel of the title selector is a picture, and its Game is not the one the player is in.
void BugReportSession::serviceEndpoint(Core &core) {
  mQuiet.atFieldBoundary(core);
  if (mState != State::Idle || mQuiet.active() || core.game->nobodyPlays) {
    return;
  }
  const std::optional<int> presents = ReportEndpoint::process().take();
  if (!presents) {
    return;
  }
  if (std::optional<lucent::bug_report::Draft> draft = openDraft(core)) {
    mQuiet.begin(core, std::move(*draft), *presents);
  } else {
    ReportEndpoint::process().reply("refused the game has no folder for a report; its log says why");
  }
}

std::optional<std::filesystem::path> BugReportSession::reportRoot(Core &core) const {
  const std::string configured = psx::config::bug_report_dir();
  if (!configured.empty()) {
    return std::filesystem::path(configured);
  }
  const std::optional<std::filesystem::path> userData = core.game->userDataDirectory();
  if (!userData) {
    return std::nullopt;
  }
  return *userData / "bug-reports";
}

std::optional<lucent::bug_report::Draft> BugReportSession::openDraft(Core &core) const {
  Game &game = *core.game;
  const std::optional<std::filesystem::path> root = reportRoot(core);
  if (!root) {
    lucent::error("bugreport", "no user-data directory on this host; set PSXPORT_BUG_REPORT_DIR");
    return std::nullopt;
  }
  std::string error;
  std::optional<lucent::bug_report::Draft> draft =
      lucent::bug_report::Draft::open(*root, applicationName(game), std::chrono::system_clock::now(), error);
  if (!draft) {
    lucent::error("bugreport", "cannot start a report under {}: {}", root->string(), error);
  }
  return draft;
}

void BugReportSession::armCrashReport(Core &core) {
  // After the prune, which would remove its draft; once the pad session holds the card it started from.
  if (mCrashArmTried || core.game->title == nullptr || core.game->pad.recordedFrames() == 0) {
    return;
  }
  mCrashArmTried = true;
  if (!psx::config::show_window() && psx::config::bug_report_dir().empty()) {
    return; // a hidden run keeps nothing in the player's user data
  }
  if (const std::optional<std::filesystem::path> root = reportRoot(core)) {
    mCrash.arm(core, *root, applicationName(*core.game));
  }
}

void BugReportSession::report(Core &core, lucent::bug_report::Draft &draft) {
  attachScreen(core, draft);
  // The selector runs no guest: it has no frame record, pad recording, card or machine state to capture.
  if (core.game->title != nullptr) {
    mGuest.takeMachine(core);
    mGuest.attach(draft);
  }

  psx::platform::Watchdog::suspend(); // the player may write for as long as they like
  const bool saved = holdForm(core, draft);
  psx::platform::Watchdog::resume();
  core.game->perf.restartPresentSeries(); // the time the form was up
  if (!saved) {
    lucent::info("bugreport", "report cancelled; nothing saved");
  }
}

void BugReportSession::attachScreen(Core &core, lucent::bug_report::Draft &draft) {
  using lucent::bug_report::AttachmentRole;
  Game &game = *core.game;
  std::string error;

  if (mScreenShot) {
    attachOrWarn(draft, kScreenshotFile, AttachmentRole::Screenshot, "On screen");
  }

  if (const auto path = draft.path_for(kClipFile, error); path && game.render().writeClip(path->string().c_str())) {
    attachOrWarn(draft, kClipFile, AttachmentRole::Screenshot, "The last second of presents before the report");
  }

  draft.add_fact("present frame", std::to_string(game.display.frame()));
  draft.add_fact("build", game.buildIdentity);
  mPerformance.attach(draft);
  attachSettings(draft);
}

bool BugReportSession::holdForm(Core &core, lucent::bug_report::Draft &draft) {
  Game &game = *core.game;
  bug_report::Form *form = game.rml_overlay.showBugReport(draft);
  if (form == nullptr) {
    lucent::error("bugreport", "the overlay cannot show the report form; nothing saved");
    return false;
  }
  bool saved = false;
  for (;;) {
    const bug_report::Form::Outcome outcome = form->outcome();
    if (outcome == bug_report::Form::Outcome::Cancelled || outcome == bug_report::Form::Outcome::Closed) {
      break;
    }
    if (outcome == bug_report::Form::Outcome::SaveRequested) {
      std::string error;
      if (const std::optional<std::filesystem::path> folder = draft.commit(form->text(), error)) {
        lucent::info("bugreport", "report saved: {}", folder->string());
        saved = true;
        if (!archiveReport(*folder, error)) {
          lucent::warn("bugreport", "the report has no zip: {}", error);
        }
        form->showSaved(*folder);
      } else {
        lucent::warn("bugreport", "save refused: {}", error);
        form->rejectSave(error);
      }
    }
    game.dbg_server.idleFrame(&core);
  }
  game.rml_overlay.closeBugReport();
  return saved;
}

} // namespace psx::debug
