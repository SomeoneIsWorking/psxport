// host_machine.h — what machine the program runs on, for a player's log and reports.
#pragma once

#include <string>

namespace psx::platform {

// The system, processor, its threads and the memory, in one line.
std::string hostMachine();

} // namespace psx::platform
