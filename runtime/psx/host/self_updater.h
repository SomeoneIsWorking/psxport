#pragma once

#include "product_updates.h"

#include <filesystem>
#include <memory>
#include <optional>

namespace self_update {
class Updater;
}

namespace psx::host {

// ProductUpdates over the shared self-update module. Compiled into a release package only
// (cmake/product_updates.cmake).
class SelfUpdater final : public ProductUpdates {
public:
  // The first call in main: finishes or undoes an update that was cut off. A value is the exit code to return at once.
  static std::optional<int> startup(int argc, char **argv);
  // The process's one updater. It ends with the static objects when the program exits from inside a session.
  static SelfUpdater &process();

  // The last call in main, once everything is saved and closed: starts the new version when press() asked for it.
  int finish(int code);

  void follow() override;
  UpdateNotice notice() const override;
  bool press() override;

private:
  SelfUpdater();
  ~SelfUpdater() override;

  std::filesystem::path startDirectory_;
  std::unique_ptr<self_update::Updater> updater_; // from the first step on, when the settings are read
  int steps_ = 0;
};

} // namespace psx::host
