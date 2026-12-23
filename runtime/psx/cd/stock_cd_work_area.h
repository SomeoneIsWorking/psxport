// stock_cd_work_area.h — the guest bookkeeping stock libcd's command-send routine keeps.
#pragma once

#include "stock_cd_command.h"

#include <cstdint>
#include <optional>
#include <span>

class Core;

namespace psx::cd {

// Where libcd keeps it; a zero address leaves that state guest-owned.
struct StockCommandWorkArea {
  uint32_t lastPositionAddress = 0; // four Setloc parameter bytes, including the trailing byte
  uint32_t lastModeAddress = 0;     // one Setmode parameter byte
  uint32_t lastCommandAddress = 0;  // one byte, every command sent; CdLastCom() reads it
  uint32_t statusAddress = 0;       // two words, the last answer's drive status and second byte; CdStatus() reads it
};

// Reads the work area out of the title's own command-send routine CD_cw. `entries` are the command entries the
// title replaced: CD_cw itself, or CdControl and its siblings, which call it. Every libcd keeps the position, the
// mode and the command in six consecutive bytes, the drive status twelve before them, and CD_cw stores the last two
// at constant addresses. Empty when no entry leads to such a routine or two entries lead to different ones.
std::optional<StockCommandWorkArea> findStockCommandWorkArea(Core &core, std::span<const uint32_t> entries);

// Writes what the replaced command-send would have recorded for `command`.
void publishStockCommandWorkArea(Core &core, const StockCommandWorkArea &workArea, StockCdCommand command);
// Writes what libcd's interrupt service would have recorded from the `response` to `command`.
void publishStockStatus(Core &core,
                        const StockCommandWorkArea &workArea,
                        uint8_t command,
                        std::span<const uint8_t> response);

} // namespace psx::cd
