// The title selector's picture: each panel's art, a full picture filling the panel and a wordmark whole on a tile, and
// the dividers.
#pragma once

#include "picker_layout.h"
#include "pixel_size.h"
#include "render_pane.h"

#include <optional>
#include <span>
#include <vector>

namespace psx::render {
class RenderDevice;
} // namespace psx::render

namespace psx::host {

class PanelArt;

class PickerPanes {
public:
  // A running title's picture, which takes the place of its panel's art once it has one.
  struct Live {
    SDL_GPUTexture *texture = nullptr;
    psx::present::PixelSize size;
    // The share of each side inside the game's own black borders, which stay outside the panel.
    double litWidth = 1.0;
    double litHeight = 1.0;
  };

  // The panes for one frame, drawn in order; valid until the next build. `art` and `scenes` have one entry per panel,
  // null for a panel with no art or no scene.
  std::span<const psx::render::Pane> build(const PickerLayout &layout,
                                           std::span<const PanelArt *const> art,
                                           std::span<const std::optional<Live>> scenes,
                                           int selected,
                                           psx::render::RenderDevice &device);
  // How wide the widest full picture of art is at the scale that covers `surfaceHeight`; 0 when no panel has one. A
  // picture that scales freely shows its middle in a narrower panel, so it asks for no width.
  static int pictureWidth(std::span<const PanelArt *const> art, int surfaceHeight);

private:
  std::vector<psx::render::Pane> panes_;
  std::vector<psx::render::Pane> dividers_;
};

} // namespace psx::host
