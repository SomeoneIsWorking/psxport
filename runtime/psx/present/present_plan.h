// present_plan.h — what the player sees, decided in one pure place.
#pragma once

#include "viewport_layout.h"

#include <algorithm>

namespace psx::present {

// The rows the picture spans and where the display's rows start among them, above its first when negative.
struct ScanoutWindow {
  int lines = 0;
  int top = 0;
  // The rows a whole 4:3 screen holds: more than `lines` when the title shows only some of them.
  int screenLines = 0;
};

// Everything outside the renderer's own state that the presented picture depends on.
struct PresentInputs {
  int sink_w, sink_h; // presented-image size in pixels
  int sx, sy;         // display origin in VRAM
  int disp_w, disp_h; // display size in VRAM; disp_w is the wide width when widescreen is active
  int native_w;       // the game's own 4:3 framebuffer width
  int present_ires;   // 0 = present the native target, >1 = present the ires target at this scale
  int fade_mode;      // 0 none / 1 additive / 2 subtractive
  int fade_r, fade_g, fade_b;
  int disp_rgb24; // 1 when the display register says 24bpp
  // Appended: callers initialise this struct positionally. Width of guest-authored content inside disp_w; 0 = all.
  int content_w = 0;
  // Rows of the scanout window the picture spans, and where the display's disp_h rows start in it; the window's
  // other rows are black. 0 = the display is the window.
  int window_h = 0;
  int window_top = 0;
  // Rows of the whole 4:3 screen the window is a part of. 0 = the window is the screen.
  int screen_h = 0;
  // Columns of disp_w that hold picture, from sx + drawn_x; the others are black (a pillarbox in place). 0 = all.
  int drawn_x = 0;
  int drawn_w = 0;
  // The picture's shape, width to height, when it is not 4:3 widened by disp_w / native_w (a crop's band). 0 = that.
  int picture_w = 0;
  int picture_h = 0;
  // Columns of disp_w, from sx + inner_x, sampled from the interior source rather than the picture: a margin canvas's
  // buffer columns, which the VRAM image holds at the source point plus (inner_dx, inner_dy). 0 = none.
  int inner_x = 0;
  int inner_w = 0;
  int inner_dx = 0;
  int inner_dy = 0;
  // GP1(03) display off: the screen scans out black.
  int blanked = 0;
};

struct PresentPlan {
  bool build;         // run the composite pass at all
  int sink_w, sink_h; // the sink this plan was computed for; the renderer never re-reads it
  PaneRect viewport;  // where the picture lands inside the sink
  int disp[4];        // fragment uniform: sampled source rect (scaled when presenting from ires); x in bytes at 24bpp
  int fade[4];        // fragment uniform: mode, r, g, b
  int fmt[4];         // fragment uniform: fmt[0] = 24bpp flag; sampled rows outside [fmt[1], fmt[2]) are black
  int cols[4];        // fragment uniform: sampled columns outside [cols[0], cols[1]) are black
  int inner[4];       // fragment uniform: columns [inner[0], inner[1]) read the interior source, offset by [2], [3]
  int src_ires;       // 0 = sample the native target, >1 = sample the ires target
};

// The extent follows the configured framebuffer, not one field's primitives, so a paused 3D frame keeps its width.
inline int presentDisplayWidth(bool widePresentation, int wideWidth, int nativeWidth) {
  if (!widePresentation || wideWidth <= nativeWidth) {
    return nativeWidth;
  }
  return wideWidth;
}

struct Rgb8 {
  int red = 0;
  int green = 0;
  int blue = 0;
};

// PresentPlan::fade on one 8-bit colour, as present.frag applies it.
inline Rgb8 fadeRgb(const int fade[4], Rgb8 colour) {
  if (fade[0] == 1) {
    return {std::min(colour.red + fade[1], 255),
            std::min(colour.green + fade[2], 255),
            std::min(colour.blue + fade[3], 255)};
  }
  if (fade[0] == 2) {
    return {std::max(colour.red - fade[1], 0), std::max(colour.green - fade[2], 0), std::max(colour.blue - fade[3], 0)};
  }
  return colour;
}

inline PresentPlan planPresent(const PresentInputs &in) {
  PresentPlan p{};
  // No sink, nothing to compose into: the one case that builds nothing.
  if (in.sink_w <= 0 || in.sink_h <= 0) {
    return p;
  }

  p.build = true;
  p.sink_w = in.sink_w;
  p.sink_h = in.sink_h;

  const int scale = in.present_ires > 1 ? in.present_ires : 1;
  p.src_ires = in.present_ires > 1 ? in.present_ires : 0;
  // A guest-authored picture fills only the columns the guest authored, from the origin; the ires
  // composite is our own raster at the display's width and is never narrowed.
  const int content_w = (p.src_ires > 1 || in.content_w <= 0 || in.content_w >= in.disp_w) ? in.disp_w : in.content_w;
  p.fade[0] = in.fade_mode;
  p.fade[1] = in.fade_r;
  p.fade[2] = in.fade_g;
  p.fade[3] = in.fade_b;
  // 24bpp is a native VRAM read only: the ires composite is 1555.
  p.fmt[0] = p.src_ires > 1 ? 0 : in.disp_rgb24;
  // Every PSX display width scans into the same 4:3 screen, so the aspect is 4:3 widened by disp_w / native_w,
  // and by the share of the screen's lines the window leaves out.
  const int aspect_w = content_w > 0 ? content_w : 1;
  // An unknown native width degrades to 4:3.
  const int aspect_h = in.native_w > 0 ? in.native_w : aspect_w;
  const int window_h = in.window_h > 0 ? in.window_h : in.disp_h;
  const int window_top = in.window_h > 0 ? in.window_top : 0;
  const int screen_h = in.window_h > 0 && in.screen_h > 0 ? in.screen_h : window_h;
  const bool shaped = in.picture_w > 0 && in.picture_h > 0;
  const PictureFit fit = fitPicture(shaped ? in.picture_w : 4LL * aspect_w * screen_h,
                                    shaped ? in.picture_h : 3LL * aspect_h * window_h,
                                    content_w,
                                    window_h,
                                    in.sink_w,
                                    in.sink_h);
  p.viewport = fit.viewport;
  // The window keeps one line pitch whatever the range; its rows the display does not scan out are black.
  const int windowRow = in.sy - window_top;
  // A 24bpp row is addressed in bytes, three per column; a 1555 row in halfwords, one per column.
  p.disp[0] = p.fmt[0] == 1 ? in.sx * 2 + fit.source.x * 3 : (in.sx + fit.source.x) * scale;
  p.disp[1] = (windowRow + fit.source.y) * scale;
  p.disp[2] = fit.source.w * scale;
  p.disp[3] = fit.source.h * scale;
  p.fmt[1] = in.sy * scale;
  p.fmt[2] = in.blanked != 0 ? p.fmt[1] : (in.sy + in.disp_h) * scale;
  if (in.drawn_w > 0) {
    p.cols[0] = (in.sx + in.drawn_x) * scale;
    p.cols[1] = (in.sx + in.drawn_x + in.drawn_w) * scale;
  } else {
    p.cols[0] = p.disp[0];
    p.cols[1] = p.disp[0] + p.disp[2];
  }
  if (in.inner_w > 0 && p.fmt[0] == 0) {
    p.inner[0] = (in.sx + in.inner_x) * scale;
    p.inner[1] = (in.sx + in.inner_x + in.inner_w) * scale;
    p.inner[2] = in.inner_dx * scale;
    p.inner[3] = in.inner_dy * scale;
  }
  return p;
}

// Where guest VRAM lands on the sink: VRAM columns [x, x + columns) and rows [y, y + rows) fill `viewport`.
struct SinkPlacement {
  int sink_w = 0;
  int sink_h = 0;
  PaneRect viewport;
  int x = 0;
  int y = 0;
  int columns = 0;
  int rows = 0;
};

// `plan`'s placement, its source texture holding VRAM point (originX, originY) at its (0, 0).
inline SinkPlacement placePlan(const PresentInputs &in, const PresentPlan &plan, int originX, int originY) {
  const int scale = plan.src_ires > 1 ? plan.src_ires : 1;
  const int window_top = in.window_h > 0 ? in.window_top : 0;
  return {plan.sink_w,
          plan.sink_h,
          plan.viewport,
          originX + in.sx,
          originY + in.sy - window_top,
          plan.disp[2] / scale,
          plan.disp[3] / scale};
}

} // namespace psx::present
