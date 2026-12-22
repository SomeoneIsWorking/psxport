// The title selector's picture: each panel's art, a full picture filling the panel and a wordmark whole on a tile, and
// the dividers.
#pragma once

#include "picker_layout.h"
#include "render_pane.h"

#include <span>
#include <vector>

namespace psx::render {
class RenderDevice;
} // namespace psx::render

namespace psx::host {

class PanelArt;

class PickerPanes {
public:
  // The panes for one frame, drawn in order; valid until the next build. `art` has one entry per panel, null for a
  // panel with no art.
  std::span<const psx::render::Pane> build(const PickerLayout &layout,
                                           std::span<const PanelArt *const> art,
                                           int selected,
                                           psx::render::RenderDevice &device);
  // How wide the widest full picture is at the scale that covers `surfaceHeight`; 0 when no panel has one.
  static int pictureWidth(std::span<const PanelArt *const> art, int surfaceHeight);

private:
  std::vector<psx::render::Pane> panes_;
  std::vector<psx::render::Pane> dividers_;
};

} // namespace psx::host
