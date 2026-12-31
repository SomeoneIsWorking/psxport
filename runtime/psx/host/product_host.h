#pragma once

#include "watchdog.h"

#include "first_run_setup.h"
#include "product_updates.h"
#include "run_budget.h"
#include "title_availability.h"
#include "title_catalog.h"
#include "title_session.h"
#include "typed_config.h"

#include "host_input.h"
#include "render_device.h"

#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace psx::host {

// The selector, then the chosen title, in one process; owns the window, device, watchdog and run budget.
class ProductHost {
public:
  // `catalog`, `buildIdentity` and `updates` (null in a build with none) must outlive the host; the product name is the
  // window title.
  ProductHost(const TitleCatalog &catalog, std::string_view buildIdentity, ProductUpdates *updates);
  ~ProductHost();
  ProductHost(const ProductHost &) = delete;
  ProductHost &operator=(const ProductHost &) = delete;

  // `[disc image or executable]`, `--title <slug or serial>`,
  // `--make-mod <original disc> <changed disc> <mod folder>` or `-h`/`--help`; returns the process exit status. Help
  // and refusals arm nothing.
  int run(int argc, char **argv);

private:
  // run() without its message to the player.
  int start(int argc, char **argv);
  // The process-wide state a run needs; the watchdog is armed for exactly its lifetime.
  struct Process {
    Process(const TitleCatalog &catalog,
            std::string_view buildIdentity,
            const psx::config::Config &launch,
            ProductUpdates *updates);
    Process(const Process &) = delete;
    Process &operator=(const Process &) = delete;

    const psx::config::Config config;
    psx::render::RenderDevice presentation;
    // The presentation keeps the title pointer, so the text lives as long as the process state.
    std::string windowTitle;
    psx::input::QuitScope quit;
    // The window's event queue has one reader for every session; destroyed before the window.
    psx::input::HostInput input;
    RunBudget budget;
    SessionServices services;
    psx::platform::Watchdog watchdog;
  };

  void printUsage(const char *program) const;
  Process &process();
  // `first` is played before the selector is shown, for a launcher that lists each title of a product; null shows the
  // selector at once.
  int runSelector(const TitleIdentity *first);
  int runNamed(std::string_view name);
  // The catalog's titles with their executables, each needing its disc to be available; of a title's revisions, the one
  // on its disc.
  std::vector<TitleAvailability> probeTitles() const;
  // The zero-argument run of a one-title product: its executable (from a disc asked for at first run), then the title.
  int runOnlyTitle();
  // A packaged run keeps its working files (provisioned executables, cards) in the product's user data, beside its
  // settings.
  bool enterUserData(const std::filesystem::path &packageRoot) const;
  // With no title provisioned: each title's first-run screen. Accepted when one disc came; else Unavailable when a
  // screen or a disc failed, Declined when the player closed them.
  FirstRunSetup::Outcome firstRun() const;
  // One title's first-run screen, given its revisions, and its executable from the disc it was given.
  FirstRunSetup::Outcome setUp(std::span<const TitleIdentity> revisions) const;
  // The executable of the revision the title's disc holds, extracted when it is missing.
  void provision(std::span<const TitleIdentity> revisions) const;
  int runExecutable(const std::filesystem::path &executable);
  // Runs the title whose executable `image` holds, with that disc for this run.
  int runDisc(const std::filesystem::path &image);

  // The one loop every entered title runs in, whether it came from the picker or from an
  // explicit executable argument.
  // Returns how the session ended, or Refused when it could not boot.
  TitleSession::End runToEnd(TitleSession &session);
  // The player is told why drawing stopped; the exit status says so.
  int endOnDrawFault();
  static constexpr int kDrawFaultExit = 3;
  static constexpr std::string_view kTitleOption = "--title";
  static constexpr std::string_view kMakeModOption = "--make-mod";

  const TitleCatalog &catalog_;
  const std::string_view buildIdentity_;
  ProductUpdates *const updates_;
  const psx::config::Config config_;
  std::unique_ptr<Process> process_;
};

} // namespace psx::host
