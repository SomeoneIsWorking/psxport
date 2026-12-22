#include "failure_notice.h"

#include "config_vars.h"
#include "watchdog.h"

#include <SDL3/SDL_messagebox.h>
#include <lucent/log.h>

#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace psx::platform::failure_notice {
namespace {

std::string &title() {
  static std::string text;
  return text;
}

std::string lastError(const std::string &log) {
  constexpr std::string_view kErrorMark = ":error] ";
  std::ifstream lines(log);
  std::string last;
  for (std::string line; std::getline(lines, line);) {
    if (const std::size_t mark = line.find(kErrorMark); mark != std::string::npos) {
      last = line.substr(mark + kErrorMark.size());
    }
  }
  return last;
}

} // namespace

void arm(std::string heading) {
  title() = std::move(heading);
}

void show() {
  if (title().empty()) {
    return;
  }
  const std::string log = psx::config::log_file();
  const std::string reason = log.empty() ? std::string() : lastError(log);
  std::string message = title() + " has to close.";
  if (!reason.empty()) {
    message += "\n\n" + reason;
  }
  if (!log.empty()) {
    message += "\n\nThe full log is " + log;
  }
  Watchdog::suspend(); // the player reads it for as long as they like
  if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title().c_str(), message.c_str(), nullptr)) {
    lucent::warn("host", "the failure message could not open: {}", SDL_GetError());
  }
}

void end(int code) {
  show();
  std::exit(code);
}

void showCrash() noexcept {
#if defined(_WIN32)
  if (!title().empty()) {
    MessageBoxA(nullptr,
                "The game crashed and has to close. A report was kept with the game's data.",
                title().c_str(),
                MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
  }
#endif
}

} // namespace psx::platform::failure_notice
