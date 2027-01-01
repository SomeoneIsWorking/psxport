#include "performance_report.h"

#include "core.h"
#include "game.h"
#include "guest_report.h"
#include "host_machine.h"
#include "render.h"
#include "render_device.h"
#include "render_state.h"

#include <lucent/cvar.hpp>
#include <lucent/log.h>

namespace psx::debug {
namespace {

using lucent::bug_report::AttachmentRole;

constexpr const char *kPicturesFile = "performance.jsonl";
constexpr const char *kSettingsFile = "settings.ini";

} // namespace

void PerformanceReport::take(Core &core) {
  Game &game = *core.game;
  pictures = game.perf.pictures().taken();
  machine = psx::platform::hostMachine() + "; graphics: " + game.renderDevice.graphicsName();
  const psx::render::PixelSize size = game.render().presentImageSize();
  const double periodMs = game.renderDevice.window().refreshPeriodMs();
  picture = lucent::format(
      "{}x{}, display {} Hz, in-betweens {}{}",
      size.width,
      size.height,
      periodMs > 0.0 ? lucent::format("{:.2f}", 1000.0 / periodMs) : "unknown",
      game.mods.fps60 != 0 ? "on" : "off",
      // The selector runs no guest, so it has no picture to scale.
      game.title != nullptr ? lucent::format(", drawn at {} times the console's", psx::render::videoStatus(core).ires)
                            : "");
}

void PerformanceReport::attach(lucent::bug_report::Draft &draft) const {
  draft.add_fact("performance", pictureSummary(pictures));
  draft.add_fact("machine", machine);
  draft.add_fact("picture", picture);
  if (pictures.empty()) {
    return;
  }
  std::string error;
  if (!draft.attach_text(
          kPicturesFile,
          AttachmentRole::Context,
          "Every picture of the last two minutes: when it was shown, how late and why, where the player was",
          pictureLines(pictures),
          error)) {
    lucent::warn("bugreport", "{} is not in the report: {}", kPicturesFile, error);
  }
}

void attachSettings(lucent::bug_report::Draft &draft) {
  std::string error;
  if (const auto path = draft.path_for(kSettingsFile, error); path && lucent::cvar::save_file(path->string().c_str())) {
    attachOrWarn(draft, kSettingsFile, AttachmentRole::Reproduction, "Settings at the report");
  }
}

} // namespace psx::debug
