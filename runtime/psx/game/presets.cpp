#include "presets.h"

#include "game.h"
#include "mod_row_model.h"
#include "title_settings.h"

#include <lucent/log.h>

#include <cstdlib>
#include <string_view>

namespace psx::game {
namespace {

using psx::ui::ModRowModel;

// `visit(id, name, values, now, text)` for each option the title has; `text(value)` is the menu's word for a value.
template <typename Visit> void forEachOption(const Game &game, Visit visit) {
  for (const std::string_view id : ModRowModel::ids()) {
    if (ModRowModel::available(game.mods, id)) {
      visit(std::string(id),
            std::string(id),
            ModRowModel::preset(id),
            ModRowModel::value(game.mods, id),
            [id](long value) {
              return ModRowModel::label(id, static_cast<int>(value));
            });
    }
  }
  for (const std::span<const TitleIntSetting> settings : declaredSettings(game.runtime)) {
    for (const TitleIntSetting &setting : settings) {
      visit(std::string(kTitleSettingRow) + setting.id,
            std::string(setting.label),
            setting.preset,
            setting.range.clamp(setting.var->get()),
            [&setting](long value) {
              return setting.text(value);
            });
    }
  }
}

} // namespace

void Presets::requireDeclared() const {
  if (!game_.runtime.offersPresets()) {
    return;
  }
  bool refused = false;
  forEachOption(game_, [&](const std::string &id, const std::string &, const PresetValues &values, long, auto) {
    if (!values.declared) {
      lucent::error("presets", "the option {} does not say what it is in a preset (TitleIntSetting::preset)", id);
      refused = true;
    }
  });
  if (refused) {
    std::abort();
  }
}

bool Presets::has(Preset preset) const {
  if (!game_.runtime.offersPresets()) {
    return false;
  }
  bool added = preset != Preset::Reimagined;
  forEachOption(game_, [&](const std::string &, const std::string &, const PresetValues &values, long, auto) {
    added = added || values.reimagined != values.modern;
  });
  return added;
}

bool Presets::matches(Preset preset) const {
  bool all = true;
  forEachOption(game_, [&](const std::string &, const std::string &, const PresetValues &values, long now, auto) {
    all = all && now == values.in(preset).value_or(now);
  });
  return all;
}

std::optional<Preset> Presets::current() const {
  for (const Preset preset : {Preset::Vanilla, Preset::Modern, Preset::Reimagined}) {
    if (has(preset) && matches(preset)) {
      return preset;
    }
  }
  return std::nullopt;
}

std::vector<Presets::Change> Presets::changes(Preset preset) const {
  std::vector<Change> out;
  forEachOption(
      game_,
      [&](const std::string &id, const std::string &name, const PresetValues &values, long now, const auto &text) {
        const long then = values.in(preset).value_or(now);
        if (then != now) {
          out.push_back({.option = id, .name = name, .from = text(now), .to = text(then)});
        }
      });
  const bool console = current() == Preset::Vanilla;
  if (console != (preset == Preset::Vanilla)) {
    out.push_back({.option = {}, .name = "Steady 3D", .from = console ? "Off" : "On", .to = console ? "On" : "Off"});
  }
  return out;
}

void Presets::choose(Preset preset) {
  for (const std::string_view id : ModRowModel::ids()) {
    if (const std::optional<long> value = ModRowModel::preset(id).in(preset);
        value && ModRowModel::available(game_.mods, id)) {
      ModRowModel::set(game_.mods, id, static_cast<int>(*value));
    }
  }
  for (const std::span<const TitleIntSetting> settings : declaredSettings(game_.runtime)) {
    for (const TitleIntSetting &setting : settings) {
      if (const std::optional<long> value = setting.preset.in(preset);
          value && *value != setting.range.clamp(setting.var->get())) {
        setting.var->set(*value, psx::config::Layer::Value);
      }
    }
  }
  game_.mods.save();
  lucent::info("presets", "chosen: {}", static_cast<int>(preset));
}

void Presets::sync() {
  game_.mods.drawAsConsole(current() == Preset::Vanilla);
}

} // namespace psx::game
