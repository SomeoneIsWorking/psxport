// psx::debug::CrashReport — a crash leaves a bug report in the same folder as the B key's.
//
// Armed once a title's pad session starts: it opens a draft and writes what is known then (report.json and
// README.md naming every file, the settings, the card the recording started from). The watchdog's fault, timeout
// and spin reporters hand it their text from the handler, where it writes the report text with the host
// backtrace, copies the log tail and the streamed pad recording into the draft, and moves the draft to its
// committed name. A run that ends normally, or is interrupted (SIGINT/SIGTERM: the player or a launcher closing it),
// removes the draft.
#pragma once

#include <lucent/bug_report.h>

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

class Core;

namespace psx::debug {

class CrashReport {
public:
  CrashReport() = default;
  CrashReport(const CrashReport &) = delete;
  CrashReport &operator=(const CrashReport &) = delete;
  ~CrashReport();

  void arm(Core &core, const std::filesystem::path &root, std::string_view application);
  bool armed() const {
    return mDraft.has_value();
  }

private:
  // The watchdog's writer: handler-safe calls only.
  static void write(const char *report, std::size_t length);
  // The interrupt's: removes the draft's files and folder.
  static void discard();

  std::optional<lucent::bug_report::Draft> mDraft;
  lucent::bug_report::DeferredCommit mCommit;
  std::filesystem::path mDirectory;
  std::filesystem::path mBacktrace;
  std::filesystem::path mLog;
  std::filesystem::path mLogCopy;
  std::filesystem::path mPad;
  std::filesystem::path mPadCopy;
  // Every file the draft holds before a crash writes into it.
  std::vector<std::filesystem::path> mDraftFiles;
};

} // namespace psx::debug
