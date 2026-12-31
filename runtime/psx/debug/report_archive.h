// report_archive.h — a saved report folder as one zip a player can attach to a GitHub issue.
//
// The zip lies inside the folder. It holds every file of the report except the machine state, which is a copy of
// the game's memory and so of the game; texts go in without the player's name, home folder and computer name.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace psx::debug {

inline constexpr std::string_view kReportArchiveFile = "bug-report.zip";
inline constexpr std::string_view kMachineStateFile = "state.bin";

// The zip's path; none with `error` set, and then no part of it is left behind.
std::optional<std::filesystem::path> archiveReport(const std::filesystem::path &folder, std::string &error);

// The newest crash report under `root`, when it has no zip yet: a crash cannot write one itself.
void archiveNewestCrash(const std::filesystem::path &root);

} // namespace psx::debug
