#include "config.h"
#include "config_vars.h"
#include "number_text.h"
#include "typed_config.h"

#include <lucent/config.h>
#include <lucent/log.h>
#include <lucent/platform.h>
#include <lucent/text.h>

#if defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#endif

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <utility>

namespace psx::config {

Registration::Registration(std::initializer_list<std::reference_wrapper<lucent::cvar::VarBase>> vars) noexcept {
  for (lucent::cvar::VarBase &var : vars) {
    lucent::cvar::register_var(var);
  }
}

namespace {

std::uint32_t settingsGeneration = 0; // settings_generation

Var<bool> cv_noaudio("PSXPORT_NOAUDIO", false, kRunOnly);
Var<long> cv_debug_server("PSXPORT_DEBUG_SERVER", 0, kRunOnly);
Var<std::string> cv_store_observe("PSXPORT_STORE_OBSERVE", "", kRunOnly);
Var<std::string> cv_ramdump("PSXPORT_RAMDUMP", "", kRunOnly);
Var<std::string> cv_load_state("PSXPORT_LOAD_STATE", "", kRunOnly);
Var<std::string> cv_bug_report_dir("PSXPORT_BUG_REPORT_DIR", "", kRunOnly);
Var<std::string> cv_pad_record("PSXPORT_PAD_RECORD", "", kRunOnly);
Var<std::string> cv_pad_replay("PSXPORT_PAD_REPLAY", "", kRunOnly);
Var<std::string> cv_pad_resume("PSXPORT_PAD_RESUME", "", kRunOnly);
Var<long> cv_watchdog("PSXPORT_WATCHDOG", -1, kRunOnly);
Var<long> cv_spin_ticks("PSXPORT_SPIN_TICKS", 8000000, kRunOnly);
Var<long> cv_spin_runs("PSXPORT_SPIN_RUNS", 48, kRunOnly);
Var<long> cv_watchdog_boot("PSXPORT_WATCHDOG_BOOT", -1, kRunOnly);
Var<long> cv_native_frames("PSXPORT_NATIVE_FRAMES", 0, kRunOnly);
Var<std::string> cv_asset_dir("PSXPORT_ASSET_DIR", "", kRunOnly);
Var<bool> cv_show_window("PSXPORT_SHOW_WINDOW", true, kRunOnly);
// Empty is the player's own file in the user-data directory; tools name a file of their own.
Var<std::string> cv_settings_path("PSXPORT_SETTINGS", "", kRunOnly);
Var<std::string> cv_render_path("PSXPORT_RENDER_PATH", "record", kSaved);
// A settings file must never arm a gate that rewrites the continued run's state.
Var<std::string> cv_override_diff("PSXPORT_OVERRIDE_DIFF", "", kRunOnly);
Var<long> cv_override_diff_first("PSXPORT_OVERRIDE_DIFF_FIRST",
                                 static_cast<long>(psx::cpu::kDefaultDifferentialFirstCalls),
                                 kRunOnly);
Var<long> cv_override_diff_every("PSXPORT_OVERRIDE_DIFF_EVERY",
                                 static_cast<long>(psx::cpu::kDefaultDifferentialEveryKth),
                                 kRunOnly);
Var<long> cv_override_diff_dead_stack("PSXPORT_OVERRIDE_DIFF_DEAD_STACK",
                                      static_cast<long>(psx::cpu::kDefaultDifferentialDeadStackBytes),
                                      kRunOnly);
Var<std::string>
    cv_override_diff_report("PSXPORT_OVERRIDE_DIFF_REPORT", psx::cpu::kDefaultDifferentialReportPath, kRunOnly);
Var<std::string> cv_reach_report("PSXPORT_REACH_REPORT", "", kRunOnly);
Var<std::string> cv_owners_dir("PSXPORT_OWNERS_DIR", "scratch/owners", kRunOnly);
Var<std::string> cv_card("PSXPORT_CARD", "", kRunOnly);
// A launcher's own folder for every title's user data (cards, settings, autosaves); empty is the platform's.
Var<std::string> cv_user_data("PSXPORT_USER_DATA", "", kRunOnly);
Var<bool> cv_bug_report_clip("PSXPORT_BUG_REPORT_CLIP", true, kSaved);
// Only a shown window reads it, so the player's window opens fullscreen.
Var<bool> cv_fullscreen("fullscreen", true, {lucent::cvar::Persistence::Saved, "PSXPORT_FULLSCREEN"});
// The menu's Debug page: warps, sound test and readouts for whoever works on the port.
Var<bool> cv_dev_menu("dev_menu", false, {lucent::cvar::Persistence::Saved, "PSXPORT_DEV_MENU"});
Var<bool> cv_touch_controls("touch_controls", true, {lucent::cvar::Persistence::Saved, "PSXPORT_TOUCH_CONTROLS"});
Var<bool> cv_update_check("update_check", true, {lucent::cvar::Persistence::Saved, "PSXPORT_UPDATE_CHECK"});
Var<std::string> cv_update_api("PSXPORT_UPDATE_API", "", kRunOnly);
Var<std::string> cv_picker_titles("PSXPORT_PICKER_TITLES", "", kRunOnly);
// The slug of the title last picked in the selector.
Var<std::string> cv_last_title("last_title", "", kSaved);
Var<bool> cv_nopace("PSXPORT_NOPACE", false, kRunOnly);
Var<bool> cv_repl("PSXPORT_REPL", false, kRunOnly);
// Lucent reads these two itself; declared so the audit and the report know them.
Var<std::string> cv_debug_channels("PSXPORT_DEBUG", "", kRunOnly);
Var<std::string> cv_log_file("PSXPORT_LOG_FILE", "", kRunOnly);

const Registration kRegistration{
    cv_noaudio,
    cv_debug_server,
    cv_store_observe,
    cv_ramdump,
    cv_load_state,
    cv_bug_report_dir,
    cv_pad_record,
    cv_pad_replay,
    cv_pad_resume,
    cv_watchdog,
    cv_spin_ticks,
    cv_spin_runs,
    cv_watchdog_boot,
    cv_native_frames,
    cv_asset_dir,
    cv_show_window,
    cv_settings_path,
    cv_render_path,
    cv_override_diff,
    cv_override_diff_first,
    cv_override_diff_every,
    cv_override_diff_dead_stack,
    cv_override_diff_report,
    cv_reach_report,
    cv_owners_dir,
    cv_card,
    cv_user_data,
    cv_bug_report_clip,
    cv_fullscreen,
    cv_touch_controls,
    cv_dev_menu,
    cv_update_check,
    cv_update_api,
    cv_picker_titles,
    cv_last_title,
    cv_nopace,
    cv_repl,
    cv_debug_channels,
    cv_log_file,
};

bool isExternal(std::string_view name) {
  return name == cv_debug_channels.name() || name == cv_log_file.name();
}

// The keys titles passed to launch_setting(), known to the audit once read.
struct LaunchKeys {
  std::mutex mutex;
  std::set<std::string> keys;
  std::map<std::string, std::string, std::less<>> given; // set_launch_setting
};
constinit LaunchKeys *launchKeys = nullptr;

LaunchKeys &launchKeyState() {
  if (launchKeys == nullptr) {
    launchKeys = new LaunchKeys;
  }
  return *launchKeys;
}

std::string dotenvValue(std::string_view key) {
  std::ifstream in(".env");
  std::string line;
  while (std::getline(in, line)) {
    const std::string_view entry = lucent::text::trim(line);
    if (entry.size() <= key.size() || entry.substr(0, key.size()) != key || entry[key.size()] != '=') {
      continue;
    }
    std::string_view value = lucent::text::trim(entry.substr(key.size() + 1));
    if (value.size() >= 2 && value.front() == value.back() && (value.front() == '"' || value.front() == '\'')) {
      value = value.substr(1, value.size() - 2);
    }
    return std::string(value);
  }
  return {};
}

// The player's file belongs to the shown window: a hidden run never reads or writes it.
std::optional<std::filesystem::path> settingsFile() {
  const std::string &named = cv_settings_path.get();
  if (!named.empty()) {
    return std::filesystem::path(named);
  }
  if (!cv_show_window.get()) {
    return std::nullopt;
  }
  const std::optional<std::filesystem::path> executable = lucent::platform::executable_path();
  if (!executable) {
    return std::nullopt;
  }
  const std::optional<std::filesystem::path> directory =
      lucent::platform::user_data_directory(executable->stem().string());
  if (!directory) {
    return std::nullopt;
  }
  return *directory / "settings.ini";
}

// The package is the folder layout around the running executable, so a start through a launcher, a shortcut, a link or
// PATH finds the same one. No variable the starter sets is asked.
std::optional<Package> packageHolding(const std::filesystem::path &executable) {
  const std::filesystem::path folder = executable.parent_path();
#if defined(_WIN32)
  const Package package{folder, folder}; // the executable beside its assets/
#elif defined(__APPLE__)
  const std::filesystem::path contents = folder.parent_path(); // <Name>.app/Contents/MacOS/<executable>
  const Package package{contents.parent_path(), contents / "Resources"};
#else
  const std::filesystem::path root = folder.parent_path().parent_path(); // an AppImage's <root>/usr/bin/<executable>
  const Package package{root, root / "usr" / "share" / "psxport"};
#endif
  std::error_code missing;
  return std::filesystem::is_directory(package.assetParent / "assets", missing) ? std::optional(package) : std::nullopt;
}

std::optional<Package> packageAroundExecutable() {
  const std::optional<std::filesystem::path> executable = lucent::platform::executable_path();
  if (!executable) {
    return std::nullopt;
  }
  if (std::optional<Package> package = packageHolding(*executable)) {
    return package;
  }
  // Windows names a link to the executable by the link's own place.
  std::error_code unresolved;
  const std::filesystem::path real = std::filesystem::canonical(*executable, unresolved);
  return unresolved ? std::nullopt : packageHolding(real);
}

bool reported = false;

void reportExitAudit() {
  for (const std::string &line : cvar_report_lines(false)) {
    lucent::info("cfg", "at exit: {}", line);
  }
}

} // namespace

const char *layer_name(Layer layer) {
  switch (layer) {
  case Layer::Default:
    return "default";
  case Layer::Value:
    return "settings";
  case Layer::Override:
    return "env";
  case Layer::Runtime:
    return "runtime";
  }
  return "?";
}

bool show_window() {
  return cv_show_window.get();
}

void applyPackagedDefaults(const std::filesystem::path &assetParent) {
  cv_asset_dir.set(assetParent.string(), Layer::Default);
}

void keepPlayerLog() {
  if (!show_window() || !log_file().empty()) {
    return;
  }
  const std::optional<std::filesystem::path> executable = lucent::platform::executable_path();
  const std::optional<std::filesystem::path> state =
      lucent::platform::resolve_state_directory("psxport",
                                                {.home = lucent::config::text("HOME"),
                                                 .local_appdata = lucent::config::text("LOCALAPPDATA"),
                                                 .xdg_state_home = lucent::config::text("XDG_STATE_HOME")});
  if (!executable || !state) {
    return;
  }
  const std::filesystem::path file = *state / executable->stem() / "last-run.log";
  std::error_code failed;
  std::filesystem::create_directories(file.parent_path(), failed);
  if (!std::ofstream(file, std::ios::trunc)) {
    lucent::warn("cfg", "no run log at {}", file.string());
    return;
  }
  lucent::set_log_outputs({.file = file.string(), .console = true});
  cv_log_file.set(file.string(), Layer::Default);
}

psx::cpu::OverrideDifferentialConfig override_differential_config() {
  return psx::cpu::overrideDifferentialConfigFrom(cv_override_diff.get(),
                                                  cv_override_diff_first.get(),
                                                  cv_override_diff_every.get(),
                                                  cv_override_diff_dead_stack.get(),
                                                  cv_override_diff_report.get());
}

std::string function_reach_report_path() {
  return cv_reach_report.get();
}

bool bug_report_clip() {
  return cv_bug_report_clip.get();
}

std::string card_path() {
  return std::string(lucent::text::trim(cv_card.get()));
}

std::string owners_dir() {
  return cv_owners_dir.get();
}

bool no_audio() {
  return cv_noaudio.get();
}

int debug_server_port() {
  constexpr long kDefaultPort = 5959;
  constexpr long kMaxPort = 65535;
  const long port = cv_debug_server.get();
  if (port <= 0 || port > kMaxPort) {
    return 0;
  }
  return static_cast<int>(port == 1 ? kDefaultPort : port);
}

std::optional<std::vector<std::uint32_t>> store_observe_pcs() {
  return parseUnsignedList(cv_store_observe.get(), 16);
}

std::string ramdump_path() {
  return cv_ramdump.get();
}

std::string load_state_path() {
  return cv_load_state.get();
}

std::string bug_report_dir() {
  return cv_bug_report_dir.get();
}

std::string log_file() {
  return cv_log_file.get();
}

std::string user_runtime_dir() {
  return std::string(lucent::config::text("XDG_RUNTIME_DIR"));
}

std::string pad_record_path() {
  return cv_pad_record.get();
}

std::string pad_replay_path() {
  return cv_pad_replay.get();
}

std::string pad_resume_path() {
  return cv_pad_resume.get();
}

long watchdog_seconds() {
  constexpr long kPlayerSeconds = 30; // a slow disc, a virus scan or a busy machine is not a hang
  constexpr long kToolSeconds = 3;
  const long asked = cv_watchdog.get();
  return asked >= 0 ? asked : show_window() ? kPlayerSeconds : kToolSeconds;
}

long spin_ticks() {
  return cv_spin_ticks.get();
}

long spin_runs() {
  return cv_spin_runs.get();
}

long watchdog_boot_seconds() {
  return cv_watchdog_boot.get();
}

long native_frames() {
  return cv_native_frames.get();
}

std::string asset_dir() {
  return cv_asset_dir.get();
}

bool dev_menu() {
  return cv_dev_menu.get();
}

bool fullscreen() {
  return cv_fullscreen.get();
}

void setFullscreen(bool on) {
  // The player's choice outranks this run's PSXPORT_FULLSCREEN from here on.
  cv_fullscreen.clear(Layer::Override);
  cv_fullscreen.set(on, Layer::Value);
  save_settings();
}

bool touch_controls() {
  return cv_touch_controls.get();
}

void setTouchControls(bool on) {
  cv_touch_controls.clear(Layer::Override);
  cv_touch_controls.set(on, Layer::Value);
  save_settings();
}

bool update_check() {
  return cv_update_check.get() && (cv_show_window.get() || cv_update_check.has(Layer::Override));
}

void setUpdateCheck(bool on) {
  cv_update_check.clear(Layer::Override);
  cv_update_check.set(on, Layer::Value);
  save_settings();
}

std::string update_api() {
  return cv_update_api.get();
}

std::string picker_titles() {
  return cv_picker_titles.get();
}

std::string last_title() {
  return cv_last_title.get();
}

void setLastTitle(std::string_view slug) {
  if (cv_last_title.get() == slug) {
    return;
  }
  cv_last_title.set(std::string(slug), Layer::Value);
  save_settings();
}

present::RenderPath render_path(present::RenderPath fallback) {
  const std::string &text = cv_render_path.get();
  present::RenderPath path = fallback;
  if (!present::parseRenderPath(text.c_str(), &path)) {
    lucent::warn("cfg",
                 "PSXPORT_RENDER_PATH='{}' matched no render path, using '{}'. Valid: record | device.",
                 text,
                 present::renderPathName(fallback));
    return fallback;
  }
  return path;
}

Config Config::fromEnvironment() {
  Config config;
  config.unpaced = cv_nopace.get();
  config.repl = cv_repl.get();
  if (const std::string root = cv_user_data.get(); !root.empty()) {
    if (const std::optional<std::filesystem::path> usual = lucent::platform::user_data_directory("psxport")) {
      config.usualUserData = usual->parent_path();
    }
    if (!lucent::platform::set_user_data_directory(std::filesystem::path(root))) {
      lucent::error("cfg", "PSXPORT_USER_DATA must be an absolute path, not {}", root);
      std::exit(2);
    }
  }
#if defined(__ANDROID__)
  // An APK keeps its data and the assets/ its Activity unpacks in the app-private files directory.
  if (const char *internal = SDL_GetAndroidInternalStoragePath()) {
    const std::filesystem::path root(internal);
    lucent::platform::set_user_data_directory(root);
    config.package = Package{root, root};
  }
#else
  config.package = packageAroundExecutable();
#endif
  return config;
}

std::string Config::describe() const {
  return lucent::format("nopace={} repl={} package={}",
                        unpaced ? "on" : "off",
                        repl ? "on" : "off",
                        package.has_value() ? package->root.string() : std::string("none"));
}

void set_launch_setting(std::string_view key, std::string value) {
  LaunchKeys &state = launchKeyState();
  std::lock_guard<std::mutex> lock(state.mutex);
  state.given.insert_or_assign(std::string(key), std::move(value));
}

std::string launch_setting(std::initializer_list<const char *> keys) {
  std::vector<std::string_view> named;
  for (const char *key : keys) {
    if (key != nullptr && *key != '\0') {
      named.emplace_back(key);
    }
  }
  {
    LaunchKeys &state = launchKeyState();
    std::lock_guard<std::mutex> lock(state.mutex);
    for (const std::string_view key : named) {
      state.keys.emplace(key);
    }
    for (const std::string_view key : named) {
      if (const auto given = state.given.find(key); given != state.given.end()) {
        return given->second;
      }
    }
  }
  for (const std::string_view key : named) {
    std::string value(lucent::text::trim(lucent::config::text(key)));
    if (!value.empty()) {
      return value;
    }
  }
  for (const std::string_view key : named) {
    std::string value = dotenvValue(key);
    if (!value.empty()) {
      return value;
    }
  }
  return {};
}

EnvAudit audit_environment() {
  std::set<std::string> declared;
  lucent::cvar::enumerate([&declared](lucent::cvar::VarBase &var) {
    declared.insert(var.env_name());
  });
  std::set<std::string> identity;
  {
    LaunchKeys &state = launchKeyState();
    std::lock_guard<std::mutex> lock(state.mutex);
    identity = state.keys;
  }
  EnvAudit audit;
  for (const std::string &entry : lucent::config::active()) {
    if (entry.rfind("PSXPORT_", 0) != 0) {
      continue;
    }
    audit.set_in_env.push_back(entry);
    const std::string name = entry.substr(0, entry.find('='));
    if (declared.contains(name)) {
      audit.declared.push_back(name);
    } else if (identity.contains(name)) {
      audit.identity.push_back(name);
    } else {
      audit.unknown.push_back(name);
    }
  }
  return audit;
}

std::vector<std::string> cvar_report_lines(bool withKnobs) {
  std::vector<std::string> lines;
  if (withKnobs) {
    lucent::cvar::enumerate([&lines](lucent::cvar::VarBase &var) {
      std::string line = lucent::format("{} = {} [{}]", var.name(), var.effective_string(), layer_name(var.layer()));
      for (const Layer layer : {Layer::Value, Layer::Override, Layer::Runtime}) {
        if (layer != var.layer() && var.has(layer)) {
          line += lucent::format(" ({}={})", layer_name(layer), var.layer_string(layer));
        }
      }
      lines.push_back(std::move(line));
    });
    std::sort(lines.begin(), lines.end());
  }
  const EnvAudit audit = audit_environment();
  lines.push_back(lucent::format("env audit: {} PSXPORT_* set -> {} declared, {} title-supplied, {} unknown",
                                 audit.set_in_env.size(),
                                 audit.declared.size(),
                                 audit.identity.size(),
                                 audit.unknown.size()));
  for (const std::string &name : audit.unknown) {
    lines.push_back(lucent::format("UNKNOWN {} is set and matched nothing", name));
  }
  return lines;
}

void report() {
  for (const std::string &line : cvar_report_lines(true)) {
    lucent::log(line.starts_with("UNKNOWN") ? lucent::Level::Warn : lucent::Level::Info, "cfg", line);
  }
}

void report_once() {
  if (reported) {
    return;
  }
  reported = true;
  report();
  std::atexit(reportExitAudit);
}

bool set_runtime(std::string_view name, std::string_view text) {
  lucent::cvar::VarBase *var = lucent::cvar::find(name);
  if (var == nullptr || isExternal(name)) {
    lucent::warn("cfg", "runtime: {} is not a knob this registry resolves; ignored", name);
    return false;
  }
  if (!var->apply(text, Layer::Runtime)) {
    lucent::warn("cfg", "runtime: \"{}\" is not a valid value for {}; ignored", text, name);
    return false;
  }
  lucent::info("cfg", "runtime: {} = {} (this run only)", name, var->effective_string());
  return true;
}

bool clear_runtime(std::string_view name) {
  lucent::cvar::VarBase *var = lucent::cvar::find(name);
  if (var == nullptr) {
    lucent::warn("cfg", "runtime: {} is not a knob; ignored", name);
    return false;
  }
  var->clear(Layer::Runtime);
  lucent::info("cfg", "runtime: {} cleared -> {} [{}]", name, var->effective_string(), layer_name(var->layer()));
  return true;
}

void note_runtime_debug_channels(std::string_view channels) {
  cv_debug_channels.set(std::string(channels), Layer::Runtime);
}

std::uint32_t settings_generation() {
  return settingsGeneration;
}

void load_settings() {
  const std::optional<std::filesystem::path> file = settingsFile();
  if (!file) {
    lucent::info("cfg", "settings: none; a hidden run without PSXPORT_SETTINGS keeps its settings in memory");
    return;
  }
  lucent::info("cfg", "settings: {}", file->string());
  lucent::cvar::load_file(file->string().c_str());
}

bool save_settings() {
  ++settingsGeneration;
  const std::optional<std::filesystem::path> file = settingsFile();
  if (!file) {
    lucent::info("cfg", "settings not saved: this run has no settings file");
    return false;
  }
  std::string error;
  if (cv_settings_path.get().empty() && !lucent::platform::ensure_user_data_directory(file->parent_path(), error)) {
    lucent::error("cfg", "could not make the settings directory {}: {}", file->parent_path().string(), error);
    return false;
  }
  if (!lucent::cvar::save_file(file->string().c_str())) {
    lucent::error("cfg", "could not write settings file {}", file->string());
    return false;
  }
  return true;
}

} // namespace psx::config
