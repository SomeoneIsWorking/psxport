#include "product_host.h"

#include "config.h"
#include "config_vars.h"
#include "core.h"
#include "dbg_server.h"
#include "executable_provisioner.h"
#include "failure_notice.h"
#include "first_run_setup.h"
#include "game.h"
#include "memcensus.h"
#include "mod_maker.h"
#include "number_text.h"
#include "path_text.h"
#include "picker_content.h"
#include "picker_panels.h"
#include "picker_runtime.h"
#include "picker_session.h"
#include "title_availability.h"
#include "title_disc.h"
#include "title_selection.h"
#include "title_session.h"

#include <SDL3/SDL_cpuinfo.h>
#include <SDL3/SDL_platform.h>
#include <lucent/log.h>
#include <lucent/platform.h>

#if defined(__x86_64__)
#include <cpuid.h>
#endif

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace psx::host {
namespace {

// The processor's own name, for a player's log.
std::string processorName() {
#if defined(__x86_64__)
  std::array<unsigned, 13> words{}; // 48 characters and a terminator
  if (__get_cpuid_max(0x80000000u, nullptr) >= 0x80000004u) {
    for (unsigned leaf = 0; leaf < 3; ++leaf) {
      unsigned *const at = words.data() + (leaf * 4u);
      __get_cpuid(0x80000002u + leaf, at, at + 1, at + 2, at + 3);
    }
  }
  std::array<char, sizeof words> text{};
  std::memcpy(text.data(), words.data(), sizeof words);
  std::string name = text.data(); // padded with spaces
  name.erase(name.find_last_not_of(' ') + 1);
  return name;
#else
  return "unnamed processor";
#endif
}

} // namespace

ProductHost::Process::Process(const TitleCatalog &catalog,
                              std::string_view buildIdentity,
                              const psx::config::Config &launch,
                              ProductUpdates *updates)
    : config(launch), windowTitle(catalog.productName()), budget(RunBudget::fromConfig(config)),
      services{config, presentation, input, quit, budget, buildIdentity, updates} {
  input.attachQuitScope(&quit);
  // The window belongs to the product, not to whichever Game brought the device up first.
  presentation.setWindowTitle(windowTitle.c_str());
  psx::debug::armMemoryCensus();
  psx::config::report_once();
  lucent::info("host",
               "build {} on {}, {}, {} threads, {} MiB of memory",
               buildIdentity,
               SDL_GetPlatform(),
               processorName(),
               SDL_GetNumLogicalCPUCores(),
               SDL_GetSystemRAM());
  lucent::info("cfg", "launch config: {}", config.describe());
}

ProductHost::ProductHost(const TitleCatalog &catalog, std::string_view buildIdentity, ProductUpdates *updates)
    : catalog_(catalog), buildIdentity_(buildIdentity), updates_(updates),
      config_(psx::config::Config::fromEnvironment()) {}

ProductHost::~ProductHost() = default;

ProductHost::Process &ProductHost::process() {
  if (process_ == nullptr) {
    process_ = std::make_unique<Process>(catalog_, buildIdentity_, config_, updates_);
  }
  return *process_;
}

int ProductHost::run(int argc, char **argv) {
  if (psx::config::show_window()) {
    psx::platform::failure_notice::arm(std::string(catalog_.productName()));
  }
  const int code = start(argc, argv);
  if (code != 0 && code != kDrawFaultExit) { // a draw fault has told the player
    psx::platform::failure_notice::show();
  }
  return code;
}

int ProductHost::start(int argc, char **argv) {
  const char *program = argc > 0 ? argv[0] : "product";
  if (config_.package) {
    psx::config::applyPackagedDefaults(config_.package->assetParent);
  }
  psx::config::keepPlayerLog();
  if (argc <= 1) {
    const std::span<const TitleIdentity> titles = catalog_.titles();
    return revisionsAt(titles, 0).size() == titles.size() ? runOnlyTitle() : runSelector(nullptr);
  }
  if (argc == 3 && std::string_view(argv[1]) == kTitleOption) {
    return runNamed(argv[2]);
  }
  if (argc == 5 && std::string_view(argv[1]) == kMakeModOption) {
    return psx::mods::makeMod(
               platform::pathOf(argv[2]), platform::pathOf(argv[3]), platform::pathOf(argv[4]), catalog_.titles())
               ? 0
               : 2;
  }
  const std::string_view argument = argc == 2 ? argv[1] : "";
  if (argument == "-h" || argument == "--help") {
    printUsage(program);
    return 0;
  }
  if (argc == 2 && !argument.starts_with('-')) {
    // An executable is named by its serial; anything else is a disc image.
    const std::string name = std::filesystem::path(argument).filename().string();
    const bool executable = std::ranges::any_of(catalog_.titles(), [&name](const TitleIdentity &title) {
      return title.serial == name;
    });
    return executable ? runExecutable(argument) : runDisc(argument);
  }
  lucent::error("cli", "unexpected arguments; see {} --help", program);
  return 2;
}

void ProductHost::printUsage(const char *program) const {
  const std::span<const TitleIdentity> titles = catalog_.titles();
  lucent::info("cli",
               "Usage: {} [disc image or executable | {} name]",
               std::filesystem::path(program).filename().string(),
               kTitleOption);
  if (titles.size() == 1) {
    lucent::info("cli",
                 "With no argument: {} from {}.",
                 titles.front().displayName,
                 titles.front().defaultExecutable(catalog_.provisioningRoot()).string());
  } else {
    lucent::info("cli",
                 "With no argument: the {} title selector over {}, then the chosen title, in this process.",
                 catalog_.productName(),
                 catalog_.provisioningRoot().string());
  }
  lucent::info("cli", "With a disc image (.chd, .cue or .bin): the title on it, from that disc for this run.");
  lucent::info("cli", "With an executable: run exactly that serial-identified executable (maintainer override).");
  lucent::info("cli", "With {}: that title at once, with no title selector first.", kTitleOption);
  lucent::info("cli",
               "With {} and an original disc, a changed one and a folder: a mod of what differs (docs/making-mods.md).",
               kMakeModOption);
  lucent::info("cli", "Titles:");
  for (const TitleIdentity &title : titles) {
    lucent::info("cli", "  {}: {} ({})", title.slug, title.displayName, title.serial);
  }
  lucent::info("cli", "Options: -h, --help  Show this help and exit.");
}

namespace {

// The revision whose executable the title's disc holds; the first when the disc is missing or holds none of them.
const TitleIdentity &revisionOnDisc(std::span<const TitleIdentity> revisions) {
  if (revisions.size() > 1) {
    TitleDisc disc(revisions.front());
    if (disc.opened()) {
      for (const TitleIdentity &revision : revisions) {
        if (selectDiscExecutable(disc.state(), revision)) {
          return revision;
        }
      }
    }
  }
  return revisions.front();
}

} // namespace

void ProductHost::provision(std::span<const TitleIdentity> revisions) const {
  const TitleIdentity &title = revisionOnDisc(revisions);
  provisionExecutable(title, title.defaultExecutable(catalog_.provisioningRoot()));
}

int ProductHost::runNamed(std::string_view name) {
  const std::span<const TitleIdentity> titles = catalog_.titles();
  const auto named = std::ranges::find_if(titles, [name](const TitleIdentity &title) {
    return title.slug == name || title.serial == name;
  });
  if (named == titles.end()) {
    lucent::error("cli", "no title is named '{}'; --help lists them", name);
    return 2;
  }
  return revisionsAt(titles, 0).size() == titles.size() ? runOnlyTitle() : runSelector(&*named);
}

int ProductHost::runSelector(const TitleIdentity *first) {
  Process &state = process();
  if (config_.package.has_value() && !enterUserData(config_.package->root)) {
    return 2;
  }
  PickerRuntime pickerRuntime;
  const std::span<const TitleIdentity> known = catalog_.titles();
  for (std::size_t index = 0; index < known.size(); index += revisionsAt(known, index).size()) {
    provision(revisionsAt(known, index));
  }
  // Probed once: a session holds its title's entry for its whole run.
  std::vector<TitleAvailability> titles = probeTitles();
  const auto playable = [first](const TitleAvailability &title) {
    return title.available() && (first == nullptr || title.identity->slug == first->slug);
  };
  if (std::ranges::none_of(titles, playable)) {
    const FirstRunSetup::Outcome outcome =
        first != nullptr ? setUp(revisionsAt(known, first - known.data())) : firstRun();
    if (outcome != FirstRunSetup::Outcome::Accepted) {
      return outcome == FirstRunSetup::Outcome::Unavailable ? 2 : 0;
    }
    titles = probeTitles();
  }
  // Empty (the default) is every provisioned title.
  const std::string panelList = psx::config::picker_titles();
  const std::vector<std::string_view> panelSlugs = psx::config::splitList(panelList, psx::config::kListSeparators);
  const PickerContent content(titles, first != nullptr ? std::span<const std::string_view>{} : panelSlugs);
  if (const std::string missing = content.missingNotice(); !missing.empty()) {
    lucent::warn("picker", "{}", missing);
  }
  std::optional<PickerPanels> panels; // read when the selector is first shown
  psx::config::load_settings();
  if (first != nullptr && content.panelOf(first->slug) < 0) {
    lucent::error("host", "{} cannot be started from its disc", first->displayName);
    return 2;
  }
  int selected = std::max(content.panelOf(first != nullptr ? std::string(first->slug) : psx::config::last_title()), 0);
  for (bool chosen = first != nullptr;;) {
    if (!chosen) {
      if (!panels) {
        panels.emplace(catalog_, content);
      }
      PickerSession picker(pickerRuntime, catalog_, content, *panels, selected, state.services);
      const PickerSession::Result choice = picker.run();
      if (choice.outcome == PickerSession::Outcome::DrawFault) {
        return endOnDrawFault();
      }
      if (choice.outcome != PickerSession::Outcome::Chosen) {
        return 0;
      }
      selected = choice.panel;
    }
    const TitleAvailability &title = content.panelTitle(selected);
    psx::config::setLastTitle(title.identity->slug);
    lucent::info("host", "playing {} ({})", title.identity->displayName, title.identity->serial);
    TitleSession session(catalog_, title, true, state.services);
    const TitleSession::End end = runToEnd(session);
    chosen = end == TitleSession::End::Restart;
    if (end == TitleSession::End::DrawFault) {
      return endOnDrawFault();
    }
    if (end == TitleSession::End::Refused) {
      return 2; // a boot refusal is not something the selector can retry
    }
    if (!chosen && end != TitleSession::End::ReturnedToSelector && end != TitleSession::End::TitleEnded) {
      return 0; // a quit or the spent run budget ends the process
    }
  }
}

std::vector<TitleAvailability> ProductHost::probeTitles() const {
  std::vector<TitleAvailability> titles =
      TitleAvailabilityProbe(catalog_.provisioningRoot(), catalog_.titles()).probe();
  std::erase_if(titles, [known = catalog_.titles()](const TitleAvailability &title) {
    return title.identity != &revisionOnDisc(revisionsAt(known, title.index));
  });
  for (TitleAvailability &title : titles) {
    if (title.available() && !TitleDisc(*title.identity).opened()) {
      title.status = AvailabilityStatus::DiscMissing;
      title.reason = "Disc not found";
    }
  }
  return titles;
}

int ProductHost::runOnlyTitle() {
  const std::span<const TitleIdentity> revisions = catalog_.titles();
  if (config_.package.has_value() && !enterUserData(config_.package->root)) {
    return 2;
  }
  const auto executable = [this, revisions] {
    return revisionOnDisc(revisions).defaultExecutable(catalog_.provisioningRoot());
  };
  provision(revisions);
  std::error_code unreadable;
  if (!std::filesystem::exists(executable(), unreadable)) {
    switch (setUp(revisions)) {
    case FirstRunSetup::Outcome::Accepted:
      break;
    case FirstRunSetup::Outcome::Declined:
      return 0;
    case FirstRunSetup::Outcome::Unavailable:
      return 2;
    }
  }
  return runExecutable(executable());
}

int ProductHost::runDisc(const std::filesystem::path &image) {
  // Absolute, because a packaged run changes its working directory.
  std::error_code unresolved;
  const std::filesystem::path path = std::filesystem::absolute(image, unresolved);
  FirstRunSetup setup(catalog_.titles());
  FirstRunSetup::Judgement disc = setup.judge(path);
  if (disc.title == nullptr) {
    lucent::error("cli", "{}", disc.refusal);
  }
  if (disc.title == nullptr && !psx::config::show_window()) {
    return 2;
  }
  if (config_.package.has_value() && !enterUserData(config_.package->root)) {
    return 2;
  }
  // A launcher starts the program with a disc and no terminal: the player learns here why it does not play.
  if (disc.title == nullptr) {
    const FirstRunSetup::Outcome outcome = setup.replace(disc, true);
    if (outcome != FirstRunSetup::Outcome::Accepted) {
      return outcome == FirstRunSetup::Outcome::Unavailable ? 2 : 0;
    }
    disc = setup.accepted();
  }
  const TitleIdentity &title = *disc.title;
  psx::config::set_launch_setting(title.discEnvVar != nullptr ? title.discEnvVar : "PSXPORT_DISC", disc.image.string());
  const std::filesystem::path executable = title.defaultExecutable(catalog_.provisioningRoot());
  return provisionExecutable(title, executable) == Provisioning::Unavailable ? 2 : runExecutable(executable);
}

FirstRunSetup::Outcome ProductHost::firstRun() const {
  FirstRunSetup::Outcome ended = FirstRunSetup::Outcome::Declined;
  const std::span<const TitleIdentity> titles = catalog_.titles();
  for (std::size_t index = 0; index < titles.size(); index += revisionsAt(titles, index).size()) {
    const FirstRunSetup::Outcome outcome = setUp(revisionsAt(titles, index));
    // One accepted disc is enough to start; otherwise a screen that failed is told over one the player closed.
    if (outcome == FirstRunSetup::Outcome::Accepted ||
        (outcome == FirstRunSetup::Outcome::Unavailable && ended == FirstRunSetup::Outcome::Declined)) {
      ended = outcome;
    }
  }
  return ended;
}

FirstRunSetup::Outcome ProductHost::setUp(std::span<const TitleIdentity> revisions) const {
  FirstRunSetup setup(revisions);
  const FirstRunSetup::Outcome outcome = setup.run(psx::config::show_window());
  if (outcome != FirstRunSetup::Outcome::Accepted) {
    return outcome;
  }
  const TitleIdentity &title = *setup.accepted().title;
  const Provisioning got = provisionExecutable(title, title.defaultExecutable(catalog_.provisioningRoot()));
  return got == Provisioning::Unavailable ? FirstRunSetup::Outcome::Unavailable : outcome;
}

bool ProductHost::enterUserData(const std::filesystem::path &packageRoot) const {
  const std::optional<std::filesystem::path> executable = lucent::platform::executable_path();
  const std::optional<std::filesystem::path> directory =
      executable ? lucent::platform::user_data_directory(executable->stem().string()) : std::nullopt;
  std::string error = "no user-data directory";
  if (!directory || !lucent::platform::ensure_user_data_directory(*directory, error)) {
    lucent::error("host", "{} cannot keep its data: {}", catalog_.productName(), error);
    return false;
  }
  std::error_code entered;
  std::filesystem::current_path(*directory, entered);
  if (entered) {
    lucent::error("host", "cannot enter {}: {}", directory->string(), entered.message());
    return false;
  }
  lucent::info("host", "packaged run from {}; data in {}", packageRoot.string(), directory->string());
  return true;
}

TitleSession::End ProductHost::runToEnd(TitleSession &session) {
  if (!session.boot()) {
    lucent::error("boot", "{} could not be started", session.title().identity->displayName);
    return TitleSession::End::Refused;
  }
  session.claimDebugEndpoint();
  while (session.end() == TitleSession::End::Running) {
    session.step();
  }
  // Destruction is the whole teardown; the window and its device survive into the next session.
  return session.end();
}

int ProductHost::runExecutable(const std::filesystem::path &executable) {
  SelectionResult selection = selectExecutableFile(executable, catalog_.titles());
  if (!selection) {
    lucent::error("boot", "{}", selection.detail);
    return 2;
  }
  TitleAvailability title;
  title.identity = selection.identity;
  title.index = selection.index;
  title.executable = executable;
  title.bytes = std::move(selection.bytes);
  title.status = AvailabilityStatus::Available;
  TitleSession::End end = TitleSession::End::Restart;
  while (end == TitleSession::End::Restart) {
    TitleSession session(catalog_, title, false, process().services);
    end = runToEnd(session);
  }
  switch (end) {
  case TitleSession::End::Refused:
    return 2;
  case TitleSession::End::DrawFault:
    return endOnDrawFault();
  default:
    return 0;
  }
}

int ProductHost::endOnDrawFault() {
  process().presentation.reportFaultToPlayer();
  return kDrawFaultExit;
}

} // namespace psx::host
