// The product and run knobs, read through these typed accessors. Diagnostic knobs are in diagnostic_config.h.
#pragma once
#include "override_differential_config.h"
#include "render_mode.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace psx::config {

bool no_audio(); // PSXPORT_NOAUDIO: open no audio device

// PSXPORT_DEBUG_SERVER: the loopback debug port, 1 meaning 5959; 0 when off or not a port.
int debug_server_port();
// PSXPORT_STORE_OBSERVE: hex PCs of guest store instructions (not the addresses they write); nullopt if malformed.
std::optional<std::vector<std::uint32_t>> store_observe_pcs();
// PSXPORT_RAMDUMP: write guest RAM here when the product loop returns.
std::string ramdump_path();
// PSXPORT_LOAD_STATE: a machine state to resume before the first field; one that cannot load refuses the run.
std::string load_state_path();
// PSXPORT_BUG_REPORT_DIR: B-key and crash bug reports; unset saves under the title's user-data directory.
std::string bug_report_dir();
// PSXPORT_LOG_FILE: the file Lucent copies the log to; empty when it writes none.
std::string log_file();
// The user's own runtime folder ($XDG_RUNTIME_DIR), gone when they log out; empty on a host without one.
std::string user_runtime_dir();
// The player's run without PSXPORT_LOG_FILE keeps its log in <state>/psxport/<executable>/last-run.log, and on the
// console; a new run clears it. Call before the first log line.
void keepPlayerLog();
// PSXPORT_BUG_REPORT_CLIP: keep the last second of presents on the GPU for a report's motion clip.
bool bug_report_clip();

// PSXPORT_PAD_RECORD / _REPLAY / _RESUME: the phase-keyed .pad sink, real-speed replay, and fast-forwarded resume.
std::string pad_record_path();
std::string pad_replay_path();
std::string pad_resume_path();

// PSXPORT_WATCHDOG: frame-progress timeout in seconds, 0 off; unset, 30 in a shown window and 3 in a hidden run.
long watchdog_seconds();
long spin_ticks(); // PSXPORT_SPIN_TICKS: guest instructions per spin-detector sample, 0 off
long spin_runs();  // PSXPORT_SPIN_RUNS: consecutive starved in-region samples that declare a spin
// PSXPORT_WATCHDOG_BOOT: the first present's grace; -1 derives max(PSXPORT_WATCHDOG, 45).
long watchdog_boot_seconds();

long native_frames(); // PSXPORT_NATIVE_FRAMES: run cap in presentation-fence steps, 0 the run budget's default

std::string asset_dir(); // PSXPORT_ASSET_DIR: the directory containing assets/, empty for cwd

// PSXPORT_SHOW_WINDOW: the window is shown unless the caller asks for a hidden run with 0 (tools do).
bool show_window();
// A packaged product's default: the assets under `assetParent`.
void applyPackagedDefaults(const std::filesystem::path &assetParent);

// PSXPORT_OVERRIDE_DIFF (+ _FIRST, _EVERY, _DEAD_STACK, _REPORT): the override differential; empty selectors disarm.
psx::cpu::OverrideDifferentialConfig override_differential_config();
std::string function_reach_report_path(); // PSXPORT_REACH_REPORT: empty disarms
std::string card_path();  // PSXPORT_CARD: the memory card for every title; empty uses the title's default
std::string owners_dir(); // PSXPORT_OWNERS_DIR: owner journal JSONL directory, empty disarms

// PSXPORT_RENDER_PATH: record | device; an unknown value warns and gives `fallback`.
present::RenderPath render_path(present::RenderPath fallback = present::RenderPath::Record);

// The player's saved choice (a package defaults to on); PSXPORT_FULLSCREEN overrides it for one run.
bool fullscreen();
// The player's choice from the menu or a hotkey, saved; the shown window follows it.
void setFullscreen(bool on);
// The player's saved choice to show the on-screen pad on a touchscreen; PSXPORT_TOUCH_CONTROLS overrides it.
bool touch_controls();
void setTouchControls(bool on);
// Whether the menu has its Debug page; `dev_menu=1` in the settings file or PSXPORT_DEV_MENU. No menu row sets it.
bool dev_menu();
// The player's saved choice to look for a newer version once a day; a hidden run looks only with PSXPORT_UPDATE_CHECK.
bool update_check();
void setUpdateCheck(bool on);
std::string update_api();    // PSXPORT_UPDATE_API: where releases are read from, for a trial; empty is GitHub
std::string picker_titles(); // PSXPORT_PICKER_TITLES: panel slugs, empty for every provisioned title
// The slug of the title last picked in the selector, saved with the player's settings; empty before the first pick.
std::string last_title();
void setLastTitle(std::string_view slug);

} // namespace psx::config
