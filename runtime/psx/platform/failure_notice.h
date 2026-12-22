// failure_notice.h — the message a player gets when a run fails, instead of a window that just closes.
//
// Armed for a shown run only: a hidden run (agents, CI) reports in its log and never opens a box.
#pragma once

#include <string>

namespace psx::platform::failure_notice {

// `title` heads every message of this run.
void arm(std::string title);

// The last error of the run log, in a box. Does nothing unless armed.
void show();

// show(), then std::exit(code): for a failure found too deep to return from.
[[noreturn]] void end(int code);

// For a fault handler: a fixed text that reads no log and allocates nothing. Only Windows has a box that may open
// there.
void showCrash() noexcept;

} // namespace psx::platform::failure_notice
