#include "bug_report_session.h"

#include "config_vars.h"
#include "core.h"
#include "display_presenter.h"
#include "frame_record.h"
#include "game.h"
#include "gpu_device.h"
#include "image_writer.h" // image_write_rgb24
#include "machine_state.h"
#include "render_mode.h"
#include "render_state.h"
#include "report_archive.h"
#include "watchdog.h"

#include <bug_report/form.h>
#include <lucent/bug_report.h>
#include <lucent/log.h>

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <system_error>
#include <utility>

namespace psx::debug {

namespace {

// The report folder's file names. The reproduction command below names them, so they are spelled once.
constexpr const char *kScreenshotFile = "screen.png";
constexpr const char *kReferenceFile = "psx.png";
constexpr const char *kClipFile = "motion.png";
constexpr const char *kOwnersFile = "owners.jsonl";
constexpr const char *kDrawsFile = "draws.jsonl";
constexpr const char *kRecordingFile = "repro.pad";
constexpr const char *kCardFile = "memcard.mcr";
constexpr const char *kStateFile = kMachineStateFile.data();

// Fields a capture waits for a sealed frame and its present before it reports without them.
constexpr int kReferenceWaitFields = 4;

// The running title, not the collection it was picked from.
std::string applicationName(const Game &game) {
  return std::string(game.title != nullptr       ? game.title->displayName
                     : !game.productName.empty() ? game.productName
                                                 : game.userDataName());
}

bool writeBytes(const std::filesystem::path &path, const std::vector<std::uint8_t> &bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  return static_cast<bool>(out);
}

void attachOrWarn(lucent::bug_report::Draft &draft,
                  const char *file,
                  lucent::bug_report::AttachmentRole role,
                  const char *label) {
  std::string error;
  if (!draft.attach(file, role, label, error)) {
    lucent::warn("bugreport", "{} is not in the report: {}", file, error);
  }
}

} // namespace

void BugReportSession::request() {
  if (mState == State::Idle) {
    mState = State::Requested;
  }
}

void BugReportSession::frameSealed(Core &core, const psx::present::FrameRecord &record) {
  if (mState != State::Capturing || mReference) {
    return;
  }
  psx::gpu::GpuDevice &device = core.gpuDevice();
  // The table draws into the draw area; the display still shows the previous frame.
  const psx::gpu::DisplayArea display = device.displayArea();
  const psx::gpu::VramPoint origin = device.drawAreaOrigin();
  mReference = device.picture({origin.x, origin.y, display.width, display.height}, false);
  mSealed = record.sequence();
  mDraws.capture(record);
}

void BugReportSession::presented(Core &core, const psx::present::PresentNote &note) {
  if (mState != State::Capturing || !mReference || mScreenShot || note.shown != mSealed || note.from) {
    return;
  }
  shootScreen(core);
  mScreenMatches = mScreenShot;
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
  mDraws.place(core.game->render().placement());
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
  switch (mState) {
  case State::Idle:
    return;
  case State::Requested:
    mDraft = openDraft(core);
    mReference.reset();
    mDraws.clear();
    mScreenShot = false;
    mScreenMatches = false;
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
    mReference.reset();
    mDraws.clear();
    return;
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
    attachGuest(core, draft);
  }

  psx::platform::Watchdog::suspend(); // the player may write for as long as they like
  const bool saved = holdForm(core, draft);
  psx::platform::Watchdog::resume();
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
  if (const std::string mods = game.playerMods.described(); !mods.empty()) {
    draft.add_fact("mods", mods);
  }
}

void BugReportSession::attachGuest(Core &core, lucent::bug_report::Draft &draft) {
  using lucent::bug_report::AttachmentRole;
  Game &game = *core.game;
  std::string error;

  if (mReference && !mReference->pixels.empty() && mScreenMatches) {
    if (const auto path = draft.path_for(kReferenceFile, error);
        path && psx::debug::writeImageRgb24(
                    path->string().c_str(), mReference->pixels.data(), mReference->width, mReference->height)) {
      attachOrWarn(draft, kReferenceFile, AttachmentRole::Reference, "GPU device render of the same frame");
    }
  } else {
    draft.add_fact(
        "Device render",
        lucent::format("not captured (no frame was sealed and shown whole in {} fields)", kReferenceWaitFields));
  }

  if (const auto path = draft.path_for(kOwnersFile, error);
      path && !game.ownerJournal.rows().empty() && game.ownerJournal.writeJsonl(core, path->string())) {
    attachOrWarn(draft, kOwnersFile, AttachmentRole::Context, "Owner journal: draws with no owner, held intervals");
  }

  if (const auto path = draft.path_for(kDrawsFile, error); path && mDraws.captured() && mDraws.write(core, *path)) {
    attachOrWarn(draft,
                 kDrawsFile,
                 AttachmentRole::Context,
                 "Draw list of the reported frame: every primitive, where it lands in screen.png, who wrote it");
  }

  const std::size_t padFrames = game.pad.recordedFrames();
  const std::uint32_t reportedFrame = padFrames > 0 ? static_cast<std::uint32_t>(padFrames - 1) : 0u;
  bool recorded = false;
  if (const auto path = draft.path_for(kRecordingFile, error);
      path && game.pad.saveRecording(path->string().c_str(), 0)) {
    attachOrWarn(draft, kRecordingFile, AttachmentRole::Reproduction, "Pad recording from boot");
    recorded = true;
  }
  const std::vector<std::uint8_t> &card = game.pad.recordingStartCard();
  if (const auto path = draft.path_for(kCardFile, error); path && !card.empty() && writeBytes(*path, card)) {
    attachOrWarn(draft, kCardFile, AttachmentRole::Reproduction, "Memory card the recording started from");
  }

  // A pad replay from boot follows only the build that recorded it; the state reproduces on any build that loads it.
  bool stated = false;
  if (const auto path = draft.path_for(kStateFile, error)) {
    if (std::string stateError; psx::state::saveToFile(core, path->string(), stateError)) {
      attachOrWarn(draft, kStateFile, AttachmentRole::Reproduction, "Machine state at the reported frame");
      stated = true;
      draft.add_fact("Machine state", "stays in the report's folder; it is not in the zip");
    } else {
      draft.add_fact("Machine state", "not captured: " + stateError);
    }
  }

  draft.add_fact("pad frame", std::to_string(reportedFrame));
  draft.add_fact("render path", psx::present::renderPathName(core.rsub.mode.path()));

  if (stated) {
    draft.set_reproduction(lucent::bug_report::Reproduction{
        .summary = "Load the machine state saved at the reported frame and run on from it without input; later "
                   "builds keep loading it. The pad recording replays the same session from boot (pad frame " +
                   std::to_string(reportedFrame) + ") while the boot path is unchanged.",
        .steps =
            {
                "Copy memcard.mcr to a writable place outside the report: the state restores the card it "
                "held at the reported frame into that copy.",
                "Run the title with the variables below. It screenshots the reported scene 30 pad frames after "
                "the load to scratch/screenshots/padshot_30.ppm.",
            },
        .command = std::string("PSXPORT_CARD=<copy of memcard.mcr> PSXPORT_LOAD_STATE=<report>/") + kStateFile +
                   " PSXPORT_PAD_SHOT_AT=30",
    });
  } else if (recorded) {
    draft.set_reproduction(lucent::bug_report::Reproduction{
        .summary = "Replay the pad recording from boot on the memory card it started from; pad frame " +
                   std::to_string(reportedFrame) + " is the reported frame.",
        .steps =
            {
                "Copy memcard.mcr to a writable place outside the report: the game writes to its card.",
                "Run the title with the variables below. The replay runs at real speed and screenshots the "
                "reported frame to scratch/screenshots/padshot_" +
                    std::to_string(reportedFrame) + ".ppm.",
            },
        .command = std::string("PSXPORT_CARD=<copy of memcard.mcr> PSXPORT_PAD_REPLAY=<report>/") + kRecordingFile +
                   " PSXPORT_PAD_SHOT_AT=" + std::to_string(reportedFrame),
    });
  }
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
