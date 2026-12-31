#include "mod_row_model.h"

#include "config_vars.h"
#include "mods.h"
#include "wrap.h"

namespace psx::ui {
namespace {

// `fallback` is the label index shown for an out-of-range field.
struct ToggleRow {
  const char *id;
  int *(*field)(Mods &);
  const char *const *labels;
  int states;
  int fallback;
  psx::game::PresetValues preset;
};

const char *const kOnOff[] = {"Off", "On"};
const char *const kAspect[] = {"Vanilla", "16:9", "21:9", "Auto"};
const char *const kWidescreen[] = {"Extend", "Crop"};
// 0 = Auto, 1 = Vanilla (1x), n = Xn.
const char *const kIres[] = {"Auto", "Vanilla", "X2", "X3", "X4", "X5", "X6", "X7", "X8"};

const ToggleRow kToggleRows[] = {
    {"aspect",
     [](Mods &m) {
       return &m.aspect;
     },
     kAspect,
     4,
     0,
     psx::game::presetModern(ASPECT_4_3, ASPECT_AUTO)},
    {"widescreen",
     [](Mods &m) {
       return &m.widescreen;
     },
     kWidescreen,
     2,
     0,
     // Vanilla has no extra width to fill.
     {.declared = true, .modern = WIDESCREEN_EXTEND, .reimagined = WIDESCREEN_EXTEND}},
    {"ires",
     [](Mods &m) {
       return &m.ires;
     },
     kIres,
     9,
     1,
     psx::game::presetModern(1, 0)},
    {"fps60",
     [](Mods &m) {
       return &m.fps60;
     },
     kOnOff,
     2,
     0,
     psx::game::presetModern(0, 1)},
    {"steady_3d",
     [](Mods &m) {
       return &m.steady3d;
     },
     kOnOff,
     2,
     1,
     psx::game::presetModern(0, 1)},
    {"smooth_geometry",
     [](Mods &m) {
       return &m.smoothGeometry;
     },
     kOnOff,
     2,
     0,
     // It bends the artists' own shapes, and no title turns it on for its Reimagined yet (plan 0311).
     psx::game::presetChosen(0)},
    {"visual_packs",
     [](Mods &m) {
       return &m.visualPacks;
     },
     kOnOff,
     2,
     0,
     psx::game::presetChosen(0)},
};

// The window's and the touchscreen's, not Mods fields: one choice for every title the process runs.
constexpr std::string_view kFullscreen = "fullscreen";
constexpr std::string_view kTouchControls = "touch_controls";

const ToggleRow *find_toggle(std::string_view id) {
  for (const ToggleRow &r : kToggleRows) {
    if (id == r.id) {
      return &r;
    }
  }
  return nullptr;
}

} // namespace

bool ModRowModel::knows(std::string_view id) {
  return id == kFullscreen || id == kTouchControls || find_toggle(id) != nullptr;
}

bool ModRowModel::available(const Mods &m, std::string_view id) {
  if (id == "fps60") {
    return m.temporalInterpolationSupported();
  }
  return id != "widescreen" || m.cropOffered();
}

bool ModRowModel::value_text(const Mods &m, std::string_view id, std::string &out) {
  if (id == kFullscreen) {
    out = kOnOff[psx::config::fullscreen() ? 1 : 0];
    return true;
  }
  if (id == kTouchControls) {
    out = kOnOff[psx::config::touch_controls() ? 1 : 0];
    return true;
  }
  const ToggleRow *r = find_toggle(id);
  if (!r) {
    return false;
  }
  // The table's accessors are shared with toggle(); this read does not write.
  int v = *r->field(const_cast<Mods &>(m));
  if (v < 0 || v >= r->states) {
    v = r->fallback;
  }
  // A title that does not name its crop UI shows Extend whatever is saved.
  if (id == "widescreen") {
    v = m.crops() ? WIDESCREEN_CROP : WIDESCREEN_EXTEND;
  }
  out = r->labels[v];
  return true;
}

int ModRowModel::value(const Mods &m, std::string_view id) {
  const ToggleRow *r = find_toggle(id);
  return r != nullptr ? *r->field(const_cast<Mods &>(m)) : 0;
}

void ModRowModel::set(Mods &m, std::string_view id, int value) {
  if (const ToggleRow *r = find_toggle(id)) {
    *r->field(m) = value;
  }
}

std::string ModRowModel::label(std::string_view id, int value) {
  const ToggleRow *r = find_toggle(id);
  return r != nullptr ? r->labels[value >= 0 && value < r->states ? value : r->fallback] : std::string();
}

psx::game::PresetValues ModRowModel::preset(std::string_view id) {
  const ToggleRow *r = find_toggle(id);
  return r != nullptr ? r->preset : psx::game::presetLeftAlone();
}

int ModRowModel::states(std::string_view id) {
  if (id == kFullscreen || id == kTouchControls) {
    return 2;
  }
  const ToggleRow *r = find_toggle(id);
  return r != nullptr ? r->states : 0;
}

void ModRowModel::step(Mods &m, std::string_view id, int dir) {
  if (id == kFullscreen) {
    psx::config::setFullscreen(!psx::config::fullscreen());
    return;
  }
  if (id == kTouchControls) {
    psx::config::setTouchControls(!psx::config::touch_controls());
    return;
  }
  if (!available(m, id)) {
    return;
  }
  const ToggleRow *r = find_toggle(id);
  if (!r) {
    return;
  }
  int *v = r->field(m);
  *v = wrap(*v, dir, r->states);
  m.save();
}

std::vector<std::string_view> ModRowModel::ids() {
  std::vector<std::string_view> out{kFullscreen, kTouchControls};
  for (const ToggleRow &row : kToggleRows) {
    out.emplace_back(row.id);
  }
  return out;
}

int ModRowModel::toggle_count() {
  return static_cast<int>(sizeof(kToggleRows) / sizeof(kToggleRows[0])) + 2;
}

} // namespace psx::ui
