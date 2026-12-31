// frame_record.h — one logic frame's GPU work.
#pragma once

#include "blob_codec.h"
#include "horizontal_margins.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace psx::present {

// A bucket of a title-named ordering table: the table's id and the bucket's index in it.
struct OtSlot {
  std::uint16_t table = 0;
  std::uint32_t index = 0;

  bool operator==(const OtSlot &) const = default;
};

// Draw environment a primitive executed under, read from the device after it ran.
struct RecordDrawState {
  // Draw area, inclusive corners.
  int clipX0 = 0;
  int clipY0 = 0;
  int clipX1 = 0;
  int clipY1 = 0;
  int offsetX = 0;
  int offsetY = 0;
  int texPageX = 0; // halfwords
  int texPageY = 0;
  int texMode = 0;   // 4bpp/8bpp/15bpp mode
  int blendMode = 0; // blend: 0 avg, 1 add, 2 sub, 3 add-quarter
  // Texture window, the raw 5-bit E2 fields.
  int windowMaskX = 0;
  int windowMaskY = 0;
  int windowOffsetX = 0;
  int windowOffsetY = 0;
  bool maskSet = false;
  bool maskCheck = false;
  // The draw area stands as many columns past its corners as the margin at the drawn picture's left (-1) or right (1)
  // edge is wide (HostPackets::moveX on a drawing-area packet). Not in a saved state: the next frame sets it again.
  int areaEdge = 0;

  bool operator==(const RecordDrawState &) const = default;
};

struct RecordVertex {
  int x = 0; // VRAM position after draw offset
  int y = 0;
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
  std::uint8_t u = 0;
  std::uint8_t v = 0;
  // Polygons and lines: where the vertex lies past x/y above native scale: under two pixels either way, or
  // any distance for one the GTE's screen word stops short of (beyondWord).
  float subX = 0.0f;
  float subY = 0.0f;
  // Polygons: the texel fraction past u/v a host packet's vertex carries (GtePlace::u/v), 0 for every guest vertex.
  float subU = 0.0f;
  float subV = 0.0f;
  // Polygons: the view depth its projection divided by (GtePlace::z), 0 when unknown, and how far its draw site
  // sorts it back (GtePlace::back), the model it belongs to (GtePlace::model) and how much nearer than the vertex
  // `depth` lies (GtePlace::nearer).
  float depth = 0.0f;
  float back = 0.0f;
  std::uint32_t model = 0;
  float nearer = 0.0f;
  // Polygons: a title placed it in screen space for good (GtePlace::placed); PlaceWeld leaves its place. Not saved.
  bool placed = false;
  // Polygons: the projection of its place (GtePlace::focal), its centre in VRAM space like x and y; focal 0 when its
  // place is not drawn or no projection made it. Not saved.
  float focal = 0.0f;
  float centreX = 0.0f;
  float centreY = 0.0f;

  // Its place lies past where the GTE's screen word saturates.
  [[nodiscard]] bool beyondWord() const {
    return std::abs(subX) >= 2.0f || std::abs(subY) >= 2.0f;
  }
  // A projection put it at its place in front of the eye: the GTE divides by half its focal length at the least, so a
  // nearer corner was not projected where it is, unless a title placed it.
  [[nodiscard]] bool projected() const {
    return focal > 0.0f && depth > (placed ? 0.0f : focal * 0.5f);
  }

  bool operator==(const RecordVertex &) const = default;
};

enum class PrimitiveKind : std::uint8_t { Polygon, Line, Sprite };

inline constexpr std::uint32_t kNoClut = 0xFFFFFFFFu;

// The gpu state layout that first saves the margins-only flag (DrawPrimitive, host packets); older layouts load it
// clear.
inline constexpr std::uint8_t kGpuLayoutMarginsOnly = 16;
// The gpu state layout that first saves FlameShade entries.
inline constexpr std::uint8_t kGpuLayoutFlameShade = 17;
// The gpu state layout from which a record holds no cover runs (CoverScene draws the whole view).
inline constexpr std::uint8_t kGpuLayoutWholeCover = 18;
// The gpu state layout that first saves LavaShade entries.
inline constexpr std::uint8_t kGpuLayoutLavaShade = 19;

struct DrawPrimitive {
  PrimitiveKind kind = PrimitiveKind::Polygon;
  int vertexCount = 0; // polygon 3 or 4, line 2, sprite 1
  bool textured = false;
  bool gouraud = false;
  bool semiTransparent = false;
  bool modulate = false; // texel is multiplied by the vertex colour
  bool flipX = false;    // sprites
  bool flipY = false;
  int width = 0; // sprites
  int height = 0;
  std::array<RecordVertex, 4> vertices{};
  // Index into FrameRecord::clutPool() of the 16 or 256 CLUT entries the device sampled through.
  std::uint32_t clutOffset = kNoClut;
  std::uint16_t clutWord = 0; // the command's raw CLUT attribute, when a CLUT was sampled
  RecordDrawState state;
  std::uint32_t sourceAddress = 0; // guest address of the packet's first word, 0 when not from RAM
  std::uint32_t packet = 0;        // guest address of the ordering-table packet that carried it, 0 when none
  std::uint32_t site = 0;          // the guest function whose SWC2 stored every vertex, 0 when not one
  std::optional<OtSlot> slot;      // the bucket the OT walk was in when it reached the packet
  std::uint32_t owner = 0;         // OwnerLedger handle of the packet's first command word, or the port it came through
  std::uint8_t command = 0;        // the packet's GP0 command byte
  bool ui = false;                 // crop widescreen: shown at its 4:3 size and place (cropShowsUi)
  bool marginsOnly = false;        // drawn only in the margin canvases' margins (PacketView::marginsOnly)
  std::optional<std::uint8_t> outlineFont; // the title's outline font whose glyph it draws (OutlineGlyphs)

  bool operator==(const DrawPrimitive &) const = default;
};

// GP0(02): x and width already 16-aligned; fills ignore the draw area and mask bits.
struct VramFill {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
  std::uint16_t value = 0;

  bool operator==(const VramFill &) const = default;
};

// Where a rendered copy's fields lie past their whole pixels above native scale. Each scales toward zero, so
// two copies that share an edge (one field +f, the other -f) meet on one scaled row.
struct CopyPlace {
  float srcX = 0.0f;
  float srcY = 0.0f;
  float dstX = 0.0f;
  float dstY = 0.0f;
  float width = 0.0f;
  float height = 0.0f;

  bool operator==(const CopyPlace &) const = default;
};

// GP0(80): coordinates wrap at the VRAM edges.
struct VramCopy {
  int srcX = 0;
  int srcY = 0;
  int dstX = 0;
  int dstY = 0;
  int width = 0;
  int height = 0;
  bool maskSet = false;
  bool maskCheck = false;
  // Set only by a replay (GuestRedraw::writeCopy); a placed copy that wraps or overlaps its source is drawn at its
  // whole pixels.
  CopyPlace place;
  std::optional<OtSlot> slot;

  bool operator==(const VramCopy &) const = default;
};

// GP0(A0): pixels are FrameRecord::uploadPixels()[pixelOffset, pixelOffset + width * height).
struct VramUpload {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
  bool maskSet = false;
  bool maskCheck = false;
  std::uint32_t pixelOffset = 0;
  std::uint32_t sourceAddress = 0;

  bool operator==(const VramUpload &) const = default;
};

// Host-only (GpuDevice::declareReadBack): `page` holds read's pixels as indices (r*red + g*green + b*blue) >> shift.
struct ReadBackTexture {
  int readX = 0;
  int readY = 0;
  int readWidth = 0;
  int readHeight = 0;
  int pageX = 0;
  int pageY = 0;
  int pageWidth = 0;
  int pageHeight = 0;
  int texMode = 0;
  std::uint8_t red = 0;
  std::uint8_t green = 0;
  std::uint8_t blue = 0;
  std::uint8_t shift = 0;

  bool operator==(const ReadBackTexture &) const = default;
};

// Host-only (GpuDevice::recolour): each pixel of the rect, a margin canvas's columns on its rows when it spans the
// buffer's, becomes a linear map of its own 5-bit channels: channel c is (r*w[3c] + g*w[3c+1] + b*w[3c+2]) >> shift,
// at most 31; the mask bit stays. A guest that reads the screen back, recolours it on the CPU and writes it over
// itself declares the map instead.
struct Recolour {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
  std::array<std::uint16_t, 9> weights{};
  std::uint8_t shift = 0;

  bool operator==(const Recolour &) const = default;
};

// Host-only (gpu::SkyShadeWords in a title's host packets): the next `polygons` polygons are sky, each pixel shaded
// along its view ray by record.frag's RECORD_SKY, with the record's SkyScene clouds over it.
struct SkyShade {
  std::array<float, 9> view{}; // row-major: a view ray (screen x right, y down, z ahead) into sky space, +Y up
  float focal = 1.0F;          // screen pixels per unit of view tangent (the GTE's H)
  float centreX = 0.0F;        // the screen point straight ahead, drawing coordinates
  float centreY = 0.0F;
  std::array<float, 3> eye{}; // sky space, world units
  std::array<float, 3> sun{}; // toward the sun, unit, sky space
  std::uint32_t horizon = 0;  // r | g << 8 | b << 16
  std::uint32_t zenith = 0;
  std::uint32_t sunColour = 0;
  float zenithElevation = 0.0F; // radians above the horizon where the sky is all zenith
  // Radians the sea's horizon lies below level: the sea curves away so its horizon stands there (0: a plane).
  float horizonDip = 0.0F;
  std::uint32_t polygons = 0;

  bool operator==(const SkyShade &) const = default;
};

// A GTE camera: view = rotation * world + translation, projected x = focal * view.x / view.z + centreX.
struct SceneCamera {
  std::array<float, 9> rotation{}; // row-major
  std::array<float, 3> translation{};
  float focal = 1.0F;
  float centreX = 0.0F;
  float centreY = 0.0F;

  // Rotation, translation, focal, centre.
  static constexpr std::size_t kFloats = 15;
  [[nodiscard]] std::array<float, kFloats> floats() const;
  [[nodiscard]] static SceneCamera fromFloats(const std::array<float, kFloats> &floats);
  bool operator==(const SceneCamera &) const = default;
};

// Host-only (gpu::HostEntryWords in a title's host packets): the world polygons after this, drawn through `view`,
// shade against the shadow scene `id` (ShadowScenes).
struct ShadowSceneRef {
  std::uint32_t id = 0;
  SceneCamera view; // its centre in VRAM: drawing coordinates in the title's words, the draw offset added at decode

  bool operator==(const ShadowSceneRef &) const = default;
};

// Host-only (gpu::HostEntryWords in a title's host packets): how the record's surface polygons (SurfacePolygon) shade,
// per pixel in record.frag (gpu::kOpSurface). The record's last one holds for all its surface polygons.
struct SurfaceScene {
  SceneCamera view; // as ShadowSceneRef's
  // Each wave's amplitude, its radians per world unit along x and z, and its phase shift: a surface point lies
  // amplitude * sin(kx x + kz z - shift) above the polygon's height (toward world -Y), summed over the waves.
  std::array<std::array<float, 4>, 3> waves{};
  std::array<float, 2> lightHeading{}; // unit, along world x and z
  float slopeLight = 0.0F;             // the shade's gain per unit of slope along lightHeading
  float fullShade =
      128.0F; // the polygon's shade (mean channel) at which the swell is whole; less pins it toward its rim
  float causticTile = 1.0F;             // world units one caustic tile spans along x and z
  std::array<float, 2> causticOrigin{}; // world x and z of a tile's corner
  float causticFadePixels = 1.0F;       // the caustic fades out from twice this many native pixels a tile to this many
  // Ripples: rings spreading from where something met the surface, added to the waves. Each one's world x and z, its
  // age in the title's ticks and its amplitude; an amplitude of 0 is none. A ripple at age a lies
  // amplitude * exp(-decay a) * exp(-trail s) * sin(k s) above the plane at s = speed a - r behind its front, r from
  // its centre, and nothing ahead of the front.
  static constexpr std::size_t kRipples = 8;
  std::array<std::array<float, 4>, kRipples> ripples{};
  std::array<float, 4>
      rippleShape{}; // k (radians per world unit), speed (units a tick), decay (a tick), trail (a unit)

  static constexpr std::size_t kFloats = SceneCamera::kFloats + 12 + 2 + 3 + 2 + 1 + (4 * kRipples) + 4;
  [[nodiscard]] std::array<float, kFloats> floats() const;
  [[nodiscard]] static SurfaceScene fromFloats(const std::array<float, kFloats> &floats);
  bool operator==(const SurfaceScene &) const = default;
};

// Host-only (gpu::HostEntryWords): the clouds and the sea the record's Sky ops shade with their sky. Each puff is a
// slot a title places, turns and sizes in sky space, which the host fills with a cloud of the puff's kind shaped by its
// seed: a volume of lobes (spheres) lit and shadowed toward the SkyShade's sun. Below the horizon the sea is the
// surface at sky height 0 under the eye, curving away to the SkyShade's horizon dip, under a swell of waves, its colour
// by distance, the sky and the sun reflected in it. The record's last one holds for all its Sky ops.
struct SkyScene {
  static constexpr std::size_t kPuffs = 48;
  static constexpr std::size_t kWaves = 8;
  enum Kind : std::uint8_t { kNone = 0, kCumulus = 1, kAltocumulus = 2 };
  // Each puff's base's centre in sky x and z, its long axis's heading (radians from sky +x toward +z), and its Kind.
  std::array<std::array<float, 4>, kPuffs> puffs{};
  // Each puff's base height in sky space, its height and its width over its height (world units), and its seed (a
  // small whole number a title keys to the slot, never to draw order), which picks its lobes.
  std::array<std::array<float, 4>, kPuffs> slots{};
  // The sea's colour (channel units) near and deep, with the distances (world units) the deep colour starts and is
  // whole at; then the distance it is all the horizon's colour at (0: no sea, the gradient alone below the horizon),
  // the sun's glint strength and its sharpness (the reflection's power).
  std::array<float, 4> seaNear{};
  std::array<float, 4> seaDeep{};
  std::array<float, 4> seaLight{};
  // Each wave's numbers per world unit along sky x and z, its slope and its phase: the surface tilts by
  // slope * cos(kx x + kz z - phase) along its heading.
  std::array<std::array<float, 4>, kWaves> waves{};

  static constexpr std::size_t kFloats = 4 * ((2 * kPuffs) + 3 + kWaves);
  [[nodiscard]] std::array<float, kFloats> floats() const {
    std::array<float, kFloats> out{};
    auto at = out.begin();
    eachRow(*this, [&at](const std::array<float, 4> &row) {
      at = std::ranges::copy(row, at).out;
    });
    return out;
  }
  [[nodiscard]] static SkyScene fromFloats(const std::array<float, kFloats> &f) {
    SkyScene scene;
    auto at = f.begin();
    eachRow(scene, [&at](std::array<float, 4> &row) {
      std::copy_n(at, row.size(), row.begin());
      at += static_cast<std::ptrdiff_t>(row.size());
    });
    return scene;
  }
  bool operator==(const SkyScene &) const = default;

private:
  // `visit` on each row in the floats' order.
  template <typename Scene, typename Visit> static void eachRow(Scene &scene, Visit visit) {
    for (auto &row : scene.puffs) {
      visit(row);
    }
    for (auto &row : scene.slots) {
      visit(row);
    }
    visit(scene.seaNear);
    visit(scene.seaDeep);
    visit(scene.seaLight);
    for (auto &row : scene.waves) {
      visit(row);
    }
  }
};

// A surface's plane: world Y = height + slopeX x + slopeZ z.
struct SurfacePlane {
  float height = 0.0F;
  float slopeX = 0.0F;
  float slopeZ = 0.0F;
  bool operator==(const SurfacePlane &) const = default;
};

// Host-only (gpu::HostEntryWords): the next polygon is a surface on its planes, shaded per pixel under the record's
// SurfaceScene. planes[1] is a quad's second triangle's (packet vertices 1, 2, 3); a triangle or a flat quad repeats
// planes[0].
struct SurfacePolygon {
  std::array<SurfacePlane, 2> planes{};
  float ownShare = 1.0F;     // the share of its shade its own texel takes, plus the caustic's faded part
  float causticShare = 0.0F; // the share the scene's caustic tile takes where it is whole
  // The caustic's tile in the polygon's texture page, whole texels: u0, v0, u1, v1.
  std::array<std::uint8_t, 4> causticTexels{};

  static constexpr std::size_t kFloats = 9;
  [[nodiscard]] std::array<float, kFloats> floats() const {
    return {planes[0].height,
            planes[0].slopeX,
            planes[0].slopeZ,
            planes[1].height,
            planes[1].slopeX,
            planes[1].slopeZ,
            ownShare,
            causticShare,
            std::bit_cast<float>(std::bit_cast<std::uint32_t>(causticTexels))};
  }
  [[nodiscard]] static SurfacePolygon fromFloats(const std::array<float, kFloats> &f) {
    return {.planes = {{{.height = f[0], .slopeX = f[1], .slopeZ = f[2]},
                        {.height = f[3], .slopeX = f[4], .slopeZ = f[5]}}},
            .ownShare = f[6],
            .causticShare = f[7],
            .causticTexels = std::bit_cast<std::array<std::uint8_t, 4>>(f[8])};
  }

  bool operator==(const SurfacePolygon &) const = default;
};

// Host-only (gpu::HostEntryWords): the next polygon bounds a fire record.frag draws itself (gpu::RecordOpKind::Flame),
// added onto what lies under it. In flame space `base` (VRAM-space native pixels; drawing coordinates in the title's
// words, the draw offset added at decode) is its foot, `up` reaches its tip (its height and lean) and `halfWidth`
// native pixels lie either side; record.frag draws nothing outside corners(), so its polygon need cover no more.
struct FlameShade {
  enum Shape : std::uint8_t {
    kFlame = 0, // a tongue of fire rising from its foot
    kBurst = 1, // a ball of fire swelling about its foot and burning out
    kPlume = 2, // a full body of fire from kBelow under its foot to its tip, widest a third of the way up
  };
  static constexpr std::uint32_t kMostSparks = 8;
  // How far its bound reaches, in shares of `up` below its foot and above it and of `halfWidth` either side (sparks
  // rise past its tip); a burst's ball is centred kBurstCentre of `up` above the foot, its radii half the bound's.
  static constexpr float kBelow = 0.3F;
  static constexpr float kAbove = 1.45F;
  static constexpr float kAcross = 1.3F;
  static constexpr float kBurstCentre = (kAbove - kBelow) / 2.0F;
  std::array<float, 2> base{};
  std::array<float, 2> up{};
  float halfWidth = 0.0F;
  float time = 0.0F;      // the title's ticks, fractional between its logic frames, so it moves smoothly in-between
  std::uint32_t seed = 0; // its own noise and sparks, kept for its life
  float life = 1.0F;      // a flame's strength (0 out, 1 burning); a burst's age (0 lit, 1 gone)
  std::array<std::uint32_t, 3> ramp{}; // its colours dark to bright, each 0xBBGGRR, added at full strength
  Shape shape = kFlame;
  std::uint32_t sparks = 0; // rising sparks, at most kMostSparks

  static constexpr std::size_t kFloats = 12;
  [[nodiscard]] std::array<float, kFloats> floats() const {
    return {base[0],
            base[1],
            up[0],
            up[1],
            halfWidth,
            time,
            std::bit_cast<float>(seed),
            life,
            std::bit_cast<float>(ramp[0]),
            std::bit_cast<float>(ramp[1]),
            std::bit_cast<float>(ramp[2]),
            std::bit_cast<float>(static_cast<std::uint32_t>(shape) | (sparks << 8))};
  }
  [[nodiscard]] static FlameShade fromFloats(const std::array<float, kFloats> &f) {
    const auto form = std::bit_cast<std::uint32_t>(f[11]);
    return {.base = {f[0], f[1]},
            .up = {f[2], f[3]},
            .halfWidth = f[4],
            .time = f[5],
            .seed = std::bit_cast<std::uint32_t>(f[6]),
            .life = f[7],
            .ramp = {std::bit_cast<std::uint32_t>(f[8]),
                     std::bit_cast<std::uint32_t>(f[9]),
                     std::bit_cast<std::uint32_t>(f[10])},
            .shape = static_cast<Shape>(form & 0xFFu),
            .sparks = std::min(form >> 8, kMostSparks)};
  }
  // Its bound's corners in drawing coordinates, a GP0 quad's order: the tip side's two, then the foot side's.
  [[nodiscard]] std::array<std::array<float, 2>, 4> corners() const {
    const float height = std::max(std::hypot(up[0], up[1]), 1.0e-3F);
    const std::array<float, 2> across{-up[1] / height * halfWidth * kAcross, up[0] / height * halfWidth * kAcross};
    const auto at = [&](float along, float side) {
      return std::array<float, 2>{base[0] + (up[0] * along) + (across[0] * side),
                                  base[1] + (up[1] * along) + (across[1] * side)};
    };
    return {at(kAbove, -1.0F), at(kAbove, 1.0F), at(-kBelow, -1.0F), at(-kBelow, 1.0F)};
  }
  bool operator==(const FlameShade &) const = default;
};

// Host-only (gpu::HostEntryWords): the next polygon, a triangle whose three corners have a depth, is lava record.frag
// draws itself (gpu::RecordOpKind::Lava), opaque and in its slot. Its pattern lies on the ground: a corner's x and z
// say where, in pattern tiles, and each of its pixels takes its own place between them in perspective.
struct LavaShade {
  struct Corner {
    float x = 0.0F;
    float z = 0.0F;
    float light = 1.0F; // 0 black, 1 its full colour
    bool operator==(const Corner &) const = default;
  };
  std::array<Corner, 3> corners{};
  std::uint32_t tick = 0; // the title's logic frames, and the share of the next that has passed: it scrolls one tile
  float share = 0.0F;     // along z in 64 and never repeats
  std::array<std::uint32_t, 3> ramp{}; // its colours dark, middle and bright, each 0xBBGGRR
  float strength = 1.0F;               // 0 its large shapes alone, 1 skin and glowing creases on them, 2 rock on hotter melt

  static constexpr std::size_t kFloats = 15;
  [[nodiscard]] std::array<float, kFloats> floats() const {
    std::array<float, kFloats> f{};
    for (std::size_t i = 0; i < corners.size(); ++i) {
      f.at(i * 3) = corners.at(i).x;
      f.at((i * 3) + 1) = corners.at(i).z;
      f.at((i * 3) + 2) = corners.at(i).light;
      f.at(11 + i) = std::bit_cast<float>(ramp.at(i));
    }
    f[9] = std::bit_cast<float>(tick);
    f[10] = share;
    f[14] = strength;
    return f;
  }
  [[nodiscard]] static LavaShade fromFloats(const std::array<float, kFloats> &f) {
    LavaShade lava;
    lava.tick = std::bit_cast<std::uint32_t>(f[9]);
    lava.share = f[10];
    lava.strength = f[14];
    for (std::size_t i = 0; i < lava.corners.size(); ++i) {
      lava.corners.at(i) = {.x = f.at(i * 3), .z = f.at((i * 3) + 1), .light = f.at((i * 3) + 2)};
      lava.ramp.at(i) = std::bit_cast<std::uint32_t>(f.at(11 + i));
    }
    return lava;
  }
  bool operator==(const LavaShade &) const = default;
};

// The record's SkyScene as an entry. The scene is kilobytes, and every entry of a record takes the variant's size, so
// it is held by reference: a record's draw primitives stay small to append and copy.
struct SkyEntry {
  static constexpr std::size_t kFloats = SkyScene::kFloats;
  std::shared_ptr<const SkyScene> scene;

  SkyEntry() = default;
  explicit SkyEntry(const SkyScene &held) : scene(std::make_shared<const SkyScene>(held)) {}
  [[nodiscard]] std::array<float, kFloats> floats() const {
    return scene->floats();
  }
  [[nodiscard]] static SkyEntry fromFloats(const std::array<float, kFloats> &floats) {
    return SkyEntry(SkyScene::fromFloats(floats));
  }
  bool operator==(const SkyEntry &other) const {
    return scene == other.scene || (scene && other.scene && *scene == *other.scene);
  }
};

// Host-only (gpu::HostEntryWords): the ground cover of view `view` (CoverViews) is drawn here, in the draw state of the
// next `templates` polygons (one: a point), which draw nothing of their own.
struct CoverScene {
  std::uint32_t view = 0;
  std::uint32_t templates = 0;

  static constexpr std::size_t kWords = 2;
  [[nodiscard]] std::array<std::uint32_t, kWords> words() const {
    return {view, templates};
  }
  [[nodiscard]] static CoverScene fromWords(const std::array<std::uint32_t, kWords> &w) {
    return {.view = w[0], .templates = w[1]};
  }
  bool operator==(const CoverScene &) const = default;
};

using RecordEntry = std::variant<DrawPrimitive,
                                 VramFill,
                                 VramCopy,
                                 VramUpload,
                                 ReadBackTexture,
                                 SkyShade,
                                 ShadowSceneRef,
                                 SurfaceScene,
                                 SurfacePolygon,
                                 SkyEntry,
                                 CoverScene,
                                 Recolour,
                                 FlameShade,
                                 LavaShade>;

// The OT walk reached the head of `slot` when the record held `entry` entries, with the device under
// `state`. `descending` says the walk visits the slot's table from high bucket indices to low.
struct SlotStart {
  OtSlot slot;
  std::size_t entry = 0;
  bool descending = true;
  RecordDrawState state;

  bool operator==(const SlotStart &) const = default;
};

// The OT walk left `table` when the record held `entry` entries, with the device under `state`.
struct TableExit {
  std::uint16_t table = 0;
  std::size_t entry = 0;
  RecordDrawState state;

  bool operator==(const TableExit &) const = default;
};

// One DrawOTag walk from the chain whose first node is `head`: entries [firstEntry, endEntry), begun with the
// device under `atStart`. A replayed in-between replaces exactly these entries.
struct ChainRun {
  std::uint32_t head = 0;
  std::size_t firstEntry = 0;
  std::size_t endEntry = 0;
  RecordDrawState atStart;

  bool operator==(const ChainRun &) const = default;
};

// A base record's chain run and the entries walked in its place; `at` is where they start in the spliced record.
struct ChainSplice {
  ChainRun run;
  std::span<const RecordEntry> walked;
  std::size_t at = 0;
};

class FrameRecord {
public:
  // The record's storage; past either the record is marked incomplete and never replayed.
  static constexpr std::size_t kMaxEntries = 262144;
  static constexpr std::size_t kMaxPoolHalfwords = std::size_t{8} * 1024u * 1024u;

  FrameRecord() = default;
  explicit FrameRecord(std::uint64_t sequence, bool complete) : sequence_(sequence), complete_(complete) {}
  // Empty, as FrameRecord(sequence, complete), in this record's storage.
  void reset(std::uint64_t sequence, bool complete);

  std::uint64_t sequence() const {
    return sequence_;
  }
  // False when the device executed work this record does not describe; its end state is then only in device VRAM.
  bool complete() const {
    return complete_;
  }
  std::span<const RecordEntry> entries() const {
    return entries_;
  }
  std::span<RecordEntry> entries() {
    return entries_;
  }
  std::span<const std::uint16_t> clutPool() const {
    return clutPool_;
  }
  std::span<const std::uint16_t> uploadPixels() const {
    return uploadPixels_;
  }
  // Bucket heads in walk order.
  std::span<const SlotStart> slotStarts() const {
    return slotStarts_;
  }
  // Table exits in walk order.
  std::span<const TableExit> tableExits() const {
    return tableExits_;
  }
  // DrawOTag walks in submit order.
  std::span<const ChainRun> chainRuns() const {
    return chainRuns_;
  }
  std::span<const std::uint16_t> clut(const DrawPrimitive &primitive) const;
  std::span<const std::uint16_t> pixels(const VramUpload &upload) const;
  bool empty() const {
    return entries_.empty();
  }

  // Where this record's view sits beside its display buffer and the columns of it drawn (frameWindows at its seal
  // or replay).
  RecordWindows windows() const {
    return windows_;
  }
  void setWindows(RecordWindows windows) {
    windows_ = windows;
  }
  // The point of its logic frame the record shows: 1 for a sealed record, an in-between's t for a replayed one. Not
  // saved: a loaded record is a sealed one.
  float moment() const {
    return moment_;
  }
  void setMoment(float moment) {
    moment_ = moment;
  }
  // The display field the record's first draw reached the GPU in: the logic frame's draw entry, which spaces
  // its picture from the one before.
  std::optional<std::uint32_t> drawEntryField() const {
    return drawEntryField_;
  }
  void markDrawEntry(std::uint32_t field) {
    if (!drawEntryField_) {
      drawEntryField_ = field;
    }
  }
  // A replayed draw section samples the moment its picture shows, whatever reached the GPU around it.
  void markSectionEntry(std::uint32_t field) {
    drawEntryField_ = field;
  }

  // Built in place: `entry` is one of RecordEntry's kinds or a RecordEntry.
  template <class Entry> void append(Entry &&entry) {
    if (!complete_) {
      return;
    }
    if (entries_.size() >= kMaxEntries) {
      refuseFull("entries", kMaxEntries);
      return;
    }
    entries_.emplace_back(std::forward<Entry>(entry));
  }
  // The most recent entry, or null.
  RecordEntry *last();
  void dropLast();
  // Returns the pool offset of `entries`, or kNoClut when the pool is full.
  std::uint32_t appendClut(std::span<const std::uint16_t> entries);
  // Appends an upload with its pixels; sets upload.pixelOffset.
  void appendUpload(VramUpload upload, std::span<const std::uint16_t> pixels);
  void markIncomplete();
  void beginSlot(OtSlot slot, bool descending, const RecordDrawState &state);
  void exitTable(std::uint16_t table, const RecordDrawState &state);
  void beginChain(std::uint32_t head, const RecordDrawState &atStart);
  void endChain();
  // `base` with each of `splices`' runs, in record order, replaced by its walked entries, in this record's storage,
  // keeping base's pools; sets each splice's `at`.
  void splice(const FrameRecord &base, std::span<ChainSplice> splices);
  // Keeps the pools, which `entries` index as this record's did; drops the slot starts and table exits.
  void replaceEntries(std::span<const RecordEntry> entries);
  // Becomes `other` without its entries, slot starts and table exits, in this record's storage.
  void assignPools(const FrameRecord &other);

  // The whole record, as a machine state carries it; `load` refuses a record whose counts or references are out of
  // range, leaving this one empty.
  void save(psx::platform::BlobWriter &out) const;
  bool load(psx::platform::BlobReader &in, std::string &error);

  bool operator==(const FrameRecord &) const = default;

private:
  std::uint64_t sequence_ = 0;
  bool complete_ = true;
  std::vector<RecordEntry> entries_;
  std::vector<std::uint16_t> clutPool_;
  std::vector<std::uint16_t> uploadPixels_;
  std::vector<SlotStart> slotStarts_;
  std::vector<TableExit> tableExits_;
  std::vector<ChainRun> chainRuns_;
  std::optional<std::uint32_t> drawEntryField_;
  RecordWindows windows_;
  float moment_ = 1.0f;

  // What a full record is offered is left out of its frame; the first time in a record is logged.
  void refuseFull(const char *what, std::size_t limit);
  bool refused_ = false;
  // A loaded record's pool offsets and entry indices are inside it; false resets it with `error` set.
  bool validate(std::string &error);
};

// Vertices one site placed on one word draw at one place (a vertex a title placed for good, RecordVertex::placed, keeps
// its own), as the GPU's whole pixels draw them (presentation.md).
class PlaceWeld {
public:
  // Each polygon vertex of a primitive one site placed takes the mean place of every such vertex with its site, model
  // and word in `record`. A margins-only primitive's vertices (DrawPrimitive::marginsOnly) take the mean of the others
  // where there are any and add nothing to it, so the guest's own picture keeps its places.
  void weld(FrameRecord &record);

private:
  // The vertices that share a site, model and word, grouped through an open-addressed table without sorting.
  struct Group {
    std::uint32_t site = 0;
    std::uint32_t model = 0;
    int x = 0;
    int y = 0;
    double subX = 0.0;
    double subY = 0.0;
    std::uint32_t count = 0;
    // The margins-only vertices', apart.
    double marginSubX = 0.0;
    double marginSubY = 0.0;
    std::uint32_t marginCount = 0;
    std::uint32_t weld = 0; // the weld that took the slot; any other's finds it empty
  };
  struct Member {
    RecordVertex *vertex = nullptr;
    std::uint32_t group = 0;
    bool marginsOnly = false;
  };
  std::vector<Member> members_;
  std::vector<Group> groups_;
  std::uint32_t weld_ = 0; // this weld's number, never 0
};

} // namespace psx::present
