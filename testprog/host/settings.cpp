#include "settings.h"

#include "config_var.h"
#include "debug_menu.h"

#include <algorithm>
#include <cstdlib>
#include <lucent/log.h>
#include <string>

namespace psx::testprog {
namespace {

psx::config::Var<std::string> cvScene("PSXPORT_TESTPROG_SCENE", "", psx::config::kRunOnly);
const psx::config::Registration kRegistration{cvScene};

} // namespace

Settings Settings::fromCVars() {
  Settings settings;
  const std::string &name = cvScene.get();
  if (name.empty()) {
    return settings;
  }
  const auto found = std::ranges::find(kSceneNames, name);
  if (found == kSceneNames.end()) {
    lucent::error("testprog", "PSXPORT_TESTPROG_SCENE={} names no scene", name);
    std::abort();
  }
  settings.scene = static_cast<std::uint32_t>(found - kSceneNames.begin());
  return settings;
}

} // namespace psx::testprog
