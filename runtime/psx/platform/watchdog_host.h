// watchdog_host.h — the host mechanism under the watchdog: its timer, its crash and interrupt hooks, and the
// emergency stderr path its reports use from a handler.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>

namespace psx::platform::watchdog_host {

struct Reporters {
  void (*expired)();
  // One line naming the fault, already formatted by the host.
  void (*fault)(const char *line, std::size_t length);
  void (*interrupt)();
};

// Installs the fault, interrupt and timer hooks; the timer stays idle until arm().
void install(const Reporters &reporters);
// Expires `seconds` from now, replacing any earlier deadline; 0 cancels.
void arm(unsigned seconds);
// Handler-safe: no allocation, no locks.
void writeError(const char *text, std::size_t length);
// Handler-safe host stack of the thread that hit the fault or deadline; nothing where the host cannot name it.
void writeBacktrace();

// Handler-safe file work for the crash report; paths are the host's own encoding (std::filesystem::path::c_str()).
using PathChar = std::filesystem::path::value_type;
// `text`, then the backtrace writeBacktrace() gives, into a new file at `path`.
bool writeReport(const PathChar *path, const char *text, std::size_t length);
// The last `limit` bytes of `from` (all of a shorter file) into a new file at `to`.
bool copyTail(const PathChar *from, const PathChar *to, std::uint64_t limit);
bool moveFile(const PathChar *from, const PathChar *to);
void removeFile(const PathChar *path);
// An empty directory only.
void removeDirectory(const PathChar *path);

} // namespace psx::platform::watchdog_host
