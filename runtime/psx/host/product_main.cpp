// The framework's only process entry: the product's catalog, run by ProductHost.
#include "product_entry.h"
#include "product_host.h"

#ifdef PSXPORT_UPDATES
#include "self_updater.h"

#include <self_update/self_update.h>
#endif

#include <memory>

#if defined(__ANDROID__)
#include <SDL3/SDL_main.h>
#endif

namespace {

int runProduct(int argc, char **argv, psx::host::ProductUpdates *updates) {
  const std::unique_ptr<psx::host::TitleCatalog> catalog = psx::host::productCatalog();
  psx::host::ProductHost host(*catalog, psx::host::buildIdentity(), updates);
  return host.run(argc, argv);
}

} // namespace

int main(int argc, char **argv) {
#ifdef PSXPORT_UPDATES
  if (const std::optional<int> ended = psx::host::SelfUpdater::startup(argc, argv)) {
    return *ended;
  }
  psx::host::SelfUpdater &updates = psx::host::SelfUpdater::process();
  // A launcher that brings new versions itself gets a game without update rows.
  psx::host::ProductUpdates *const offered = self_update::started_by_launcher() ? nullptr : &updates;
  return updates.finish(runProduct(argc, argv, offered));
#else
  return runProduct(argc, argv, nullptr);
#endif
}
