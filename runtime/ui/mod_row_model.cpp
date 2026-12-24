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
     0},
    {"widescreen",
     [](Mods &m) {
       return &m.widescreen;
     },
     kWidescreen,
     2,
     0},
    {"ires",
     [](Mods &m) {
       return &m.ires;
     },
     kIres,
     9,
     1},
    {"fps60",
     [](Mods &m) {
       return &m.fps60;
     },
     kOnOff,
     2,
     0},
    {"depth",
     [](Mods &m) {
       return &m.depth;
     },
     kOnOff,
     2,
     1},
    {"perspective",
     [](Mods &m) {
       return &m.perspective;
     },
     kOnOff,
     2,
     0},
    {"steady_vertices",
     [](Mods &m) {
       return &m.steadyVertices;
     },
     kOnOff,
     2,
     0},
    {"smooth_geometry",
     [](Mods &m) {
       return &m.smoothGeometry;
     },
     kOnOff,
     2,
     0},
    {"visual_packs",
     [](Mods &m) {
       return &m.visualPacks;
     },
     kOnOff,
     2,
     0},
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
  if (id == "widescreen") {
    return m.cropOffered();
  }
  if (id == "perspective") {
    return m.nativeDepthOffered() && m.depth != 0;
  }
  return id != "depth" || m.nativeDepthOffered();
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
