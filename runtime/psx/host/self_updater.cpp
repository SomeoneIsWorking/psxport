#include "self_updater.h"

#include "config_vars.h"
#include "update_identity.h"

#include <lucent/log.h>
#include <lucent/platform.h>
#include <self_update/self_update.h>

#include <cmath>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace psx::host {
namespace {

using self_update::Status;
using self_update::Step;

// This many steps in, a second of play or of the selector, this version works.
constexpr int kWorkingSteps = 60;

std::vector<std::string> words(std::string_view text) {
  std::vector<std::string> found;
  while (!text.empty()) {
    const std::size_t end = text.find(' ');
    if (end != 0) {
      found.emplace_back(text.substr(0, end));
    }
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
  }
  return found;
}

// Beside the settings, where the day of the last check is kept; with none, every start asks.
std::filesystem::path stateDirectory() {
  const std::optional<std::filesystem::path> executable = lucent::platform::executable_path();
  const std::optional<std::filesystem::path> directory =
      executable ? lucent::platform::user_data_directory(executable->stem().string()) : std::nullopt;
  std::string error;
  return directory && lucent::platform::ensure_user_data_directory(*directory, error) ? *directory
                                                                                      : std::filesystem::path();
}

self_update::Options options() {
  self_update::Options wanted;
  wanted.product = kUpdateIdentity.product;
  wanted.repository = kUpdateIdentity.repository;
  wanted.version = kUpdateIdentity.version;
  wanted.asset = kUpdateIdentity.asset;
  wanted.keys = words(kUpdateIdentity.keys);
  wanted.program = std::string(kUpdateIdentity.product) + ".exe";
  wanted.state_dir = stateDirectory();
  wanted.release_build = true;
  if (const std::string api = psx::config::update_api(); !api.empty()) {
    wanted.api = api;
  }
  return wanted;
}

} // namespace

std::optional<int> SelfUpdater::startup(int argc, char **argv) {
  return self_update::startup(argc, argv, kUpdateIdentity.version);
}

SelfUpdater &SelfUpdater::process() {
  static SelfUpdater updater;
  return updater;
}

SelfUpdater::SelfUpdater() {
  std::error_code unknown;
  startDirectory_ = std::filesystem::current_path(unknown);
}

SelfUpdater::~SelfUpdater() = default;

int SelfUpdater::finish(int code) {
  updater_.reset();
  // The new version gets this one's arguments, whose relative paths are from where this one was started.
  std::error_code gone;
  std::filesystem::current_path(startDirectory_, gone);
  return self_update::finish(code);
}

void SelfUpdater::follow() {
  if (steps_ < kWorkingSteps) {
    ++steps_;
    if (steps_ == kWorkingSteps) {
      self_update::confirm_started();
    }
  }
  if (updater_) {
    return;
  }
  lucent::info("update", "{} {}", kUpdateIdentity.product, kUpdateIdentity.version);
  updater_ = std::make_unique<self_update::Updater>(options());
  if (psx::config::update_check()) {
    updater_->check_quietly();
  }
}

UpdateNotice SelfUpdater::notice() const {
  if (!updater_) {
    return {{}, "Check Now", {}};
  }
  const Status status = updater_->status();
  const std::string own = std::string("version ") + kUpdateIdentity.version;
  const std::string out = "Version " + status.newest + " is out";
  switch (status.step) {
  case Step::Idle:
    if (!status.returned_from.empty()) {
      const std::string back = "Version " + status.returned_from + " did not start, so " + own + " is back";
      return {back, "Check Now", back + "."};
    }
    return {{}, "Check Now", "This is " + own + "."};
  case Step::Checking:
    return {{}, "Checking", "This is " + own + "."};
  case Step::Current:
    return {{}, "Up to Date", "This is " + own + ", the newest."};
  case Step::Available:
    if (!status.installable) {
      return {out,
              "Check Again",
              out + ". It cannot be installed from here: " + status.not_installable + ". Get it from github.com/" +
                  kUpdateIdentity.repository + "/releases.\n" + status.notes};
    }
    return {out, "Update to " + status.newest, out + ". This is " + own + ".\n" + status.notes};
  case Step::Downloading:
    return {out,
            "Downloading " + std::to_string(std::lround(status.fraction * 100.0)) + "%",
            "The game keeps running during the download.\n" + status.notes};
  case Step::Preparing:
    return {out, "Getting Ready", status.notes};
  case Step::Ready:
    return {"Version " + status.newest + " is ready",
            "Restart to Update",
            "Save the game first: it closes and starts again as version " + status.newest + ".\n" + status.notes};
  case Step::Failed:
    return {
        {}, "Try Again", (status.newest.empty() ? "The check failed: " : "The update failed: ") + status.error + "."};
  }
  return {};
}

bool SelfUpdater::press() {
  if (!updater_) {
    return false;
  }
  const Status status = updater_->status();
  switch (status.step) {
  case Step::Available:
    if (status.installable) {
      updater_->update();
      return false;
    }
    [[fallthrough]];
  case Step::Idle:
  case Step::Current:
  case Step::Failed:
    updater_->check_now();
    return false;
  case Step::Ready:
    updater_->restart_when_closed();
    return true;
  case Step::Checking:
  case Step::Downloading:
  case Step::Preparing:
    return false;
  }
  return false;
}

} // namespace psx::host
