#include "crash_report.h"

#include "config_vars.h"
#include "core.h"
#include "game.h"
#include "watchdog.h"
#include "watchdog_host.h"

#include <lucent/cvar.hpp>
#include <lucent/log.h>

#include <chrono>
#include <cstdint>
#include <fstream>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

namespace psx::debug {

namespace {

namespace watchdog_host = psx::platform::watchdog_host;
using lucent::bug_report::Attachment;
using lucent::bug_report::AttachmentRole;

constexpr const char *kBacktraceFile = "backtrace.txt";
constexpr const char *kLogFile = "log.txt";
constexpr const char *kRecordingFile = "repro.pad";
constexpr const char *kSettingsFile = "settings.ini";
constexpr const char *kCardFile = "memcard.mcr";

// The log's end holds the fault; its start, the configuration, is in settings.ini and the report's facts.
constexpr std::uint64_t kLogTailBytes = 8u << 20;

// The armed report the handler writes; one per process, since a handler receives no context.
const CrashReport *s_armed = nullptr;

bool writeBytes(const std::filesystem::path &path, const std::vector<std::uint8_t> &bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  return static_cast<bool>(out);
}

} // namespace

CrashReport::~CrashReport() {
  if (s_armed == this) {
    psx::platform::Watchdog::recordCrashes(nullptr, nullptr);
    s_armed = nullptr;
  }
}

void CrashReport::arm(Core &core, const std::filesystem::path &root, std::string_view application) {
  Game &game = *core.game;
  std::string error;
  std::optional<lucent::bug_report::Draft> draft =
      lucent::bug_report::Draft::open(root, application, std::chrono::system_clock::now(), error);
  if (!draft) {
    lucent::warn("crashreport", "a crash would leave no report: {}", error);
    return;
  }

  // Written now, so a crash only copies files and moves the folder.
  if (const auto path = draft->path_for(kSettingsFile, error);
      path && lucent::cvar::save_file(path->string().c_str())) {
    draft->attach(kSettingsFile, AttachmentRole::Reproduction, "Settings the session started with", error);
  }
  const std::vector<std::uint8_t> &card = game.pad.recordingStartCard();
  if (const auto path = draft->path_for(kCardFile, error); path && !card.empty() && writeBytes(*path, card)) {
    draft->attach(kCardFile, AttachmentRole::Reproduction, "Memory card the recording started from", error);
  }

  std::vector<Attachment> pending{
      {kBacktraceFile, AttachmentRole::Context, "The fault: its report, guest position and host backtrace"}};
  std::error_code ec;
  if (const std::string log = psx::config::log_file(); !log.empty()) {
    mLog = std::filesystem::absolute(log, ec);
    mLogCopy = draft->directory() / kLogFile;
    pending.push_back({kLogFile, AttachmentRole::Context, "The end of the run's log"});
  }
  if (const std::string &pad = game.pad.recordingFile(); !pad.empty()) {
    mPad = std::filesystem::absolute(pad, ec);
    mPadCopy = draft->directory() / kRecordingFile;
    pending.push_back({kRecordingFile, AttachmentRole::Reproduction, "Pad recording from boot to the crash"});
  }

  draft->add_fact("build", game.buildIdentity);
  if (const std::string mods = game.playerMods.described(); !mods.empty()) {
    draft->add_fact("mods", mods);
  }
  draft->add_fact("card", game.pad.recordingCard().describe());
  if (!mPad.empty()) {
    draft->set_reproduction(lucent::bug_report::Reproduction{
        .summary = "Replay the session from boot on the build that recorded it; the crash is at the recording's end.",
        .steps =
            {
                "Copy memcard.mcr and settings.ini to a writable place outside the report: the game writes to both.",
                "Run the title with the variables below, hidden and unpaced if you like.",
            },
        .command = std::string("PSXPORT_SETTINGS=<copy of settings.ini> PSXPORT_CARD=<copy of memcard.mcr> "
                               "PSXPORT_PAD_REPLAY=<report>/") +
                   kRecordingFile,
    });
  }

  std::optional<lucent::bug_report::DeferredCommit> commit = draft->commit_deferred(
      {.summary = "crash",
       .description = "Written when the run crashed. The report's time is when the session started; the fault is "
                      "in backtrace.txt and at the end of log.txt."},
      std::move(pending),
      error);
  if (!commit) {
    lucent::warn("crashreport", "a crash would leave no report: {}", error);
    return;
  }
  mDirectory = draft->directory();
  mBacktrace = mDirectory / kBacktraceFile;
  mCommit = std::move(*commit);
  mDraftFiles = {mDirectory / kSettingsFile,
                 mDirectory / kCardFile,
                 mDirectory / lucent::bug_report::kReportFileName,
                 mDirectory / lucent::bug_report::kReadmeFileName,
                 mDirectory / mCommit.marker.filename()};
  mDraft = std::move(draft);
  s_armed = this;
  psx::platform::Watchdog::recordCrashes(&CrashReport::write, &CrashReport::discard);
  lucent::info("crashreport", "a crash leaves its report in {}", mCommit.folder.string());
}

void CrashReport::write(const char *report, std::size_t length) {
  const CrashReport *armed = s_armed;
  if (armed == nullptr) {
    return;
  }
  watchdog_host::writeReport(armed->mBacktrace.c_str(), report, length);
  if (!armed->mLog.empty()) {
    watchdog_host::copyTail(armed->mLog.c_str(), armed->mLogCopy.c_str(), kLogTailBytes);
  }
  if (!armed->mPad.empty()) {
    watchdog_host::copyTail(armed->mPad.c_str(), armed->mPadCopy.c_str(), std::numeric_limits<std::uint64_t>::max());
  }
  if (watchdog_host::moveFile(armed->mDirectory.c_str(), armed->mCommit.folder.c_str())) {
    watchdog_host::removeFile(armed->mCommit.marker.c_str());
  }
}

// An interrupted run did not crash; a folder something else wrote into stays for the next start's prune.
void CrashReport::discard() {
  const CrashReport *armed = s_armed;
  if (armed == nullptr) {
    return;
  }
  for (const std::filesystem::path &file : armed->mDraftFiles) {
    watchdog_host::removeFile(file.c_str());
  }
  watchdog_host::removeDirectory(armed->mDirectory.c_str());
}

} // namespace psx::debug
