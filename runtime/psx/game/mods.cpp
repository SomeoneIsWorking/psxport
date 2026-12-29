#include "mods.h"

#include "config.h"
#include "config_vars.h"

#include <lucent/log.h>

#include <algorithm>
#include <string>

namespace {

using psx::config::Layer;
using psx::config::Var;

Var<long> cv_aspect("aspect", ASPECT_4_3, {lucent::cvar::Persistence::Saved, "PSXPORT_ASPECT"});
Var<long> cv_widescreen("widescreen", WIDESCREEN_EXTEND, {lucent::cvar::Persistence::Saved, "PSXPORT_WIDESCREEN"});
Var<long> cv_ires("ires", 1, {lucent::cvar::Persistence::Saved, "PSXPORT_IRES"});
// PSXPORT_FPS60 is this run's choice at the Override layer; the saved one stays in the file.
Var<bool> cv_fps60("fps60", false, {lucent::cvar::Persistence::Saved, "PSXPORT_FPS60"});
// The port's own choice, on in every title; a value an older version saved is not read. The environment sets them for
// one run.
Var<bool> cv_depth("depth", true, {lucent::cvar::Persistence::RunOnly, "PSXPORT_DEPTH"});
Var<bool> cv_perspective("perspective", true, {lucent::cvar::Persistence::RunOnly, "PSXPORT_PERSPECTIVE"});
Var<bool> cv_steady_vertices("steady_vertices", true, {lucent::cvar::Persistence::RunOnly, "PSXPORT_STEADY_VERTICES"});
Var<bool> cv_smooth_geometry("smooth_geometry", false, {lucent::cvar::Persistence::Saved, "PSXPORT_SMOOTH_GEOMETRY"});
Var<double> cv_smooth_crease("smooth_crease", 65.0, {lucent::cvar::Persistence::Saved, "PSXPORT_SMOOTH_CREASE"});
Var<bool> cv_visual_packs("visual_packs", false, {lucent::cvar::Persistence::Saved, "PSXPORT_VISUAL_PACKS"});
Var<double> cv_picker_selected_share("picker_selected_share",
                                     0.64,
                                     {lucent::cvar::Persistence::Saved, "PSXPORT_PICKER_SELECTED_SHARE"});
Var<double> cv_picker_slant("picker_slant", 0.1, {lucent::cvar::Persistence::Saved, "PSXPORT_PICKER_SLANT"});
Var<double> cv_picker_width_response("picker_width_response",
                                     0.25,
                                     {lucent::cvar::Persistence::Saved, "PSXPORT_PICKER_WIDTH_RESPONSE"});
const psx::config::Registration kRegistration{cv_aspect,
                                              cv_widescreen,
                                              cv_ires,
                                              cv_fps60,
                                              cv_depth,
                                              cv_perspective,
                                              cv_steady_vertices,
                                              cv_smooth_geometry,
                                              cv_smooth_crease,
                                              cv_visual_packs,
                                              cv_picker_selected_share,
                                              cv_picker_slant,
                                              cv_picker_width_response};

constexpr long kIresAuto = 0;
constexpr long kMaxIres = 8;

} // namespace

void Mods::init(bool interpolates) {
  if (inited_) {
    return;
  }
  inited_ = true;
  temporalInterpolationSupported_ = interpolates;
  psx::config::load_settings();
  if (psx::config::show_window()) {
    // The player's window opens on the widened, interpolated picture at the window's own resolution; the settings
    // file still outranks it.
    cv_aspect.set(ASPECT_AUTO, Layer::Default);
    cv_ires.set(kIresAuto, Layer::Default);
    cv_fps60.set(true, Layer::Default);
  }
  for (const psx::game::TitleIntSetting &setting : titleSettings_) {
    if (setting.var->has(Layer::Value)) {
      setting.var->set(setting.range.clamp(*setting.var->at(Layer::Value)), Layer::Value);
    }
  }
  reload();
  // Only an explicit request is refused aloud; the player's default asks wherever a title can interpolate.
  const bool requested = cv_fps60.get() && (cv_fps60.has(Layer::Value) || cv_fps60.has(Layer::Override));
  const char *source = cv_fps60.has(Layer::Override) ? "PSXPORT_FPS60"
                       : cv_fps60.has(Layer::Value)  ? "settings"
                                                     : "player default";
  if (!temporalInterpolationSupported_ && requested) {
    lucent::warn(
        "fps60", "interpolated 60fps refused: this title declares no temporal interpolation (source: {})", source);
  }
  if (fps60 != 0) {
    lucent::info("fps60", "per-object interpolated 60fps on (source: {})", source);
  }
}

void Mods::reload() {
  aspect =
      static_cast<int>(cv_aspect.get() >= ASPECT_4_3 && cv_aspect.get() <= ASPECT_AUTO ? cv_aspect.get() : ASPECT_4_3);
  widescreen = cv_widescreen.get() == WIDESCREEN_CROP ? WIDESCREEN_CROP : WIDESCREEN_EXTEND;
  ires = static_cast<int>(std::clamp(cv_ires.get(), 0L, kMaxIres));
  pickerSelectedShare = static_cast<float>(cv_picker_selected_share.get());
  pickerSlantPerWidth = static_cast<float>(cv_picker_slant.get());
  pickerWidthResponse = static_cast<float>(cv_picker_width_response.get());
  fps60 = temporalInterpolationSupported_ && cv_fps60.get() ? 1 : 0;
  drawAsConsole(console_);
  smoothGeometry = cv_smooth_geometry.get() ? 1 : 0;
  smoothCrease = static_cast<float>(std::clamp(cv_smooth_crease.get(), 0.0, 180.0));
  visualPacks = cv_visual_packs.get() ? 1 : 0;
}

void Mods::drawAsConsole(bool console) {
  console_ = console;
  const auto on = [console](const Var<bool> &var) {
    const bool named = var.has(Layer::Override) || var.has(Layer::Runtime);
    return var.get() && (named || !console) ? 1 : 0;
  };
  depth = on(cv_depth);
  perspective = on(cv_perspective);
  steadyVertices = on(cv_steady_vertices);
}

// Only what the player changed reaches the file; an environment override stays this run's.
void Mods::save() const {
  const auto keep = [](auto &var, auto value) {
    if (value != static_cast<decltype(value)>(var.get())) {
      var.set(value, Layer::Value);
    }
  };
  keep(cv_aspect, static_cast<long>(aspect));
  keep(cv_widescreen, static_cast<long>(widescreen));
  keep(cv_ires, static_cast<long>(ires));
  keep(cv_smooth_geometry, smoothGeometry != 0);
  keep(cv_visual_packs, visualPacks != 0);
  keep(cv_picker_selected_share, pickerSelectedShare);
  keep(cv_picker_slant, pickerSlantPerWidth);
  keep(cv_picker_width_response, pickerWidthResponse);
  if (temporalInterpolationSupported_) {
    keep(cv_fps60, fps60 != 0);
  }
  psx::config::save_settings();
}
