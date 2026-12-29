#include "title_settings.h"

#include "camera_stick.h"
#include "game_runtime.h"
#include "game_speed.h"
#include "mouse_look.h"

namespace psx::game {

std::array<std::span<const TitleIntSetting>, 4> declaredSettings(const GameRuntime &runtime) {
  return {runtime.titleIntSettings(),
          psx::input::cameraStickSettings(runtime.cameraStickAxes()),
          runtime.mouseLook() ? psx::input::mouseLookSettings() : std::span<const TitleIntSetting>(),
          psx::frame::GameSpeed::settings()};
}

} // namespace psx::game
