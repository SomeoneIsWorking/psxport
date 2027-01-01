// record_raster_setup.h — a FrameRecord turned into GPU draw work by the console's coverage rules.
//
// Each primitive costs one op and a constant number of shapes whatever the scale. A polygon draws as real
// triangles through the hardware rasterizer, its colour and texel interpolants set up as the console's at the target
// scale and interpolated by the hardware; sprites, lines and transfers draw as rects. shaders_gpu/record.frag
// evaluates texel, modulation, blend and mask per pixel. Ops whose reads overlap pixels the device wrote at 1x earlier
// in the same batch start a new batch, so at 1x every read sees VRAM exactly as the device would and the ops and
// batches are the same at every scale. This header is the op layout's one source; tools/gen_gpu_shaders.py writes it
// into the shader as record_op.glsl.
#pragma once

#include "depth_test.h"
#include "frame_record.h"
#include "ground_cover.h"
#include "record_geometry.h"
#include "record_smooth.h"
#include "shadow_scene.h"
#include "texture_replacements.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace psx::gpu {

inline constexpr int kRecordOpWords = 28;
using RecordOp = std::array<std::uint32_t, kRecordOpWords>;

// A Sky op is a triangle of a SkyShade's polygons; a Flame op a triangle of a FlameShade's polygon; a Lava op a
// LavaShade's triangle.
enum class RecordOpKind : std::uint8_t {
  Triangle = 0,
  Sprite = 1,
  LinePixel = 2,
  Fill = 3,
  Copy = 4,
  Upload = 5,
  Recolour = 6,
  Sky = 7,
  Flame = 8,
  Lava = 9
};

// RecordOp word indices.
enum RecordOpField : std::uint8_t {
  kOpFlags = 0,  // kind | RecordOpFlag bits
  kOpColour = 1, // flat colour r | g << 8 | b << 16, or a fill value; with kOpOutline its font << kOpColourFontShift
  kOpWindowXAnd = 2, // texture window (psx-spx GP0(E2h)): u AND this, plus kOpWindowXAdd, is the texel's column
  kOpWindowXAdd = 3,
  kOpWindowYAnd = 4,
  kOpWindowYAdd = 5,
  kOpClut = 6,    // halfword index into the CLUT pool
  kOpShiftX = 12, // sprite: its place past its whole pixel, target pixels
  kOpShiftY = 13,
  kOpShown = 12,   // triangle with kOpFade
  kOpOriginX = 22, // sprite/upload/copy destination origin, native pixels
  kOpOriginY = 23,
  kOpSourceX = 24, // copy source origin, native pixels; sprite u0; upload width
  kOpSourceY = 25, // copy source; sprite v0; upload height
  kOpPool = 26,    // upload pixel pool halfword offset
  // kOpReadBack: the capture (or canvas) pixel a fragment samples minus the fragment, native pixels.
  kOpReadBackX = 10,
  kOpReadBackY = 11,
  kOpReadBackWeights = 15, // red | green << 8 | blue << 16 | shift << 24
  // kOpCanvasTexels: the canvas's pixel (0, 0) in VRAM space (x as int16 | y << 16), and its buffer's columns in
  // canvas pixels (x0 | x1 << 16), which it reads from the VRAM image instead.
  kOpCanvasOrigin = 16,
  kOpCanvasColumns = 17,
  // kOpReplace (present::TextureReplacements::Stamp): the upload's first texel across VRAM (x | y << 16), the atlas
  // pixel it starts at (x | y << 16), the upload's size in texels (width | height << 16) and atlas pixels a texel.
  kOpReplaceTexel = 7,
  kOpReplaceAtlas = 8,
  kOpReplaceSize = 9,
  kOpReplaceScale = 14,
  // kOpSurface (present::SurfacePolygon), float bits: its triangle's plane's world Y at x = z = 0 and its slopes, its
  // own and the caustic's shares; and the caustic's tile texels (u0 | v0 << 8 | u1 << 16 | v1 << 24).
  kOpSurfaceHeight = 27,
  kOpSurfaceSlopeX = 22,
  kOpSurfaceSlopeZ = 23,
  kOpSurfaceOwn = 24,
  kOpSurfaceCaustic = 25,
  kOpSurfaceTile = 7,
};

// A Sky op's words: present::SkyShade's fields in order, floats as bits, its centre in VRAM-space native pixels
// (SkyShadeWords).
enum RecordSkyField : std::uint8_t {
  kSkyView = 1, // nine words
  kSkyFocal = 10,
  kSkyCentreX = 11,
  kSkyCentreY = 12,
  kSkyEye = 13, // three words
  kSkySun = 16, // three words
  kSkyHorizon = 19,
  kSkyZenith = 20,
  kSkySunColour = 21,
  kSkyZenithElevation = 22,
  kSkyHorizonDip = 23,
  kSkyLobes = 24, // the first of the ops that hold its clouds' lobes (SkyPuffLobes), or of none
};

// A Flame op's words (present::FlameShade): its foot and up vector (two words each), half width, time and life as float
// bits; its seed; its three colours; its shape | sparks << 8.
enum RecordFlameField : std::uint8_t {
  kFlameBase = 1,
  kFlameUp = 3,
  kFlameHalfWidth = 5,
  kFlameTime = 6,
  kFlameSeed = 7,
  kFlameLife = 8,
  kFlameRamp = 9,
  kFlameForm = 12,
};

// A Lava op's words (present::LavaShade), floats as bits: its place across and along the pattern and its light, each
// over depth, and one over depth, each a plane a + b * x + c * y over VRAM-space native pixels (three words a plane);
// its tick, its share and its three colours.
enum RecordLavaField : std::uint8_t {
  kLavaX = 1,
  kLavaZ = 4,
  kLavaLight = 7,
  kLavaNearness = 10,
  kLavaTick = 13,
  kLavaShare = 14,
  kLavaRamp = 15,
};

// A Recolour op's words (present::Recolour): its nine weights, then its shift.
enum RecordRecolourField : std::uint8_t {
  kRecolourWeights = 1,
  kRecolourShift = 10,
};

// A record's Model parts carry their model as a stencil id, 1..kModelIds by first appearance, repeating after that.
inline constexpr std::uint32_t kModelIds = 0x7E;
// The id ground cover leaves, which no model has.
inline constexpr std::uint32_t kCoverId = 0x7F;

enum RecordOpFlag : std::uint32_t {
  kOpKindMask = 0xFFu,
  kOpTextured = 1u << 8,
  kOpModulate = 1u << 9,
  kOpGouraud = 1u << 10,
  // With kOpReadBack: 15-bit texels straight from a displayed buffer's canvas (RecordRasterPlan::sampledCanvas).
  kOpCanvasTexels = 1u << 11,
  kOpSemi = 1u << 12,
  kOpMaskCheck = 1u << 13,
  kOpMaskSet = 1u << 14,
  // DepthOrder::Tested: drawn where nothing nearer lies, leaving the depth as it was (RecordPlanner defers it after the
  // depth writers over it). With kOpDepthTest, DepthOrder::Solid: tests and writes at once, in no depth group.
  kOpDepthRead = 1u << 15,
  kOpBlendShift = 16,   // two bits
  kOpTexModeShift = 18, // two bits
  // With kOpShadow: ground cover, which stands along the light and takes shadow at any slope.
  kOpStanding = 1u << 20,
  // A triangle that is only partly there (present::DepthTest::shown): kOpShown of 256 of its pixels, in a dither
  // pattern.
  kOpFade = 1u << 21,
  kOpFlipX = 1u << 22,
  kOpFlipY = 1u << 23,
  kOpReadBack = 1u << 24,    // texels from the read-back capture, not VRAM
  kOpDepthTest = 1u << 25,   // tests depth (present::DepthTest) in its RecordRasterPlan::depthRuns run
  kOpDepthObject = 1u << 26, // DepthOrder::Object: draws over what came before it and writes its depth
  // A textured triangle shaded per pixel as a horizontal surface under the plan's present::SurfaceScene: its swell
  // lights it and the scene's caustic tile adds over its own texel (RecordRasterPlan::surface, kOpSurfaceHeight).
  kOpSurface = 1u << 27,
  kOpDepthModel = 1u << 28, // DepthOrder::Model: tests against all but its own model's parts, then writes its depth
  kOpOutline = 1u << 29,    // texels from the outline font atlas (present::OutlineAtlas), not VRAM; above native scale
  kOpShadow = 1u << 30,     // a depth-tested triangle shaded against the plan's shadow map (RecordRasterPlan::shadow)
  kOpReplace = 1u << 31u,   // texels from the replacement atlas (present::TextureReplacements), not VRAM
};

// A kOpOutline op's font (present::OutlineAtlas::fonts) in kOpColour's top byte.
inline constexpr int kOpColourFontShift = 24;
// kOpReplaceScale's flag for indexed art (present::TextureReplacements::Art::indexed), above the scale.
inline constexpr int kOpReplaceIndexed = 256;
// kOpReplaceScale's flag for art whose covered texels are semi-transparent (Art::semiTransparent).
inline constexpr int kOpReplaceSemiTransparent = 512;
// kOpReplaceScale's flag for a texture pack's image, whose alpha is present::PackSource's.
inline constexpr int kOpReplacePack = 1024;
// The outline fonts record.frag's Params hold (present::kMaxOutlineFonts).
inline constexpr int kRecordOutlineFonts = 8;
// The ripples record.frag's Params hold (present::SurfaceScene::kRipples).
inline constexpr int kRecordSurfaceRipples = 8;
// The cloud puffs record.frag's Params hold (present::SkyScene::kPuffs).
inline constexpr int kRecordSkyPuffs = 48;
// The cloud kinds record.frag shapes (present::SkyScene::Kind).
inline constexpr int kRecordSkyCumulus = 1;
inline constexpr int kRecordSkyAltocumulus = 2;
// The lobes a puff is made of (SkyPuffLobes).
inline constexpr int kRecordSkyLobes = 28;
// How far past its base's half width and half height a puff's lobes reach, in hundredths of its height.
inline constexpr int kRecordSkyPuffRim = 35;
// The screen columns, and the rows, record.frag's Params name the puffs of (SkyPuffReach): this many native pixels
// each, about the view's centre, the outermost reaching on without end.
inline constexpr int kRecordSkyBins = 64;
inline constexpr int kRecordSkyBinPixels = 8;
// Each bin's puffs, a bit each: a column's two words, then a row's.
using RecordSkyBins = std::array<std::array<std::uint32_t, 4>, kRecordSkyBins>;
static_assert(kRecordSkyPuffs <= 64, "RecordSkyBins' two words");
// The sea's waves record.frag's Params hold (present::SkyScene::kWaves).
inline constexpr int kRecordSkyWaves = 8;

// How a present orders and textures the polygons its depth test marks.
struct RecordDepth {
  const present::DepthTest *test = nullptr; // null: every primitive in slot order
  bool perspective = false;                 // their texels perspective-correct instead of the hardware's affine walk
  const present::ShadowScenes *shadows = nullptr; // the scenes a record's ShadowSceneRef names; null: no shadows
  const present::CoverViews *covers = nullptr;    // the views a record's CoverScene names; null: no cover
  RecordSmooth smooth;                            // its models' triangles as curved patches (plan 0223)
};

// How a RecordShape covers its pixels.
enum RecordShapeKind : std::uint32_t {
  kShapeRect = 0,     // every pixel of x0..x1 by y0..y1, half open
  kShapeTriangle = 1, // the pixel centres inside `corners`, by the hardware's fill rule
  // A cover view's blades (RecordRasterPlan::covers[param]), projected by cover.vert inside x0..y1, the scissor;
  // record.vert collapses it.
  // corners[0] maps a drawing-coordinate point to the plane's target pixels: (x * c.x + c.y, y * c.x + c.u).
  kShapeCover = 2,
  // A triangle drawn as its patch (RecordRasterPlan::patches[perspective >> 1]): record.vert, in a draw of
  // RecordPatch::edges[3] squared sub-triangles a shape, places each sub-triangle's corners on the curved surface.
  kShapeSmooth = 3,
};
// The blades of a tuft of ground cover (present::kCoverBlades), and a curved blade's segments: cover.vert draws one in
// kCoverCurvedVertices, or straight in three, its vertices numbered from kCoverStraight.
inline constexpr int kCoverBlades = 80;
inline constexpr int kCoverSegments = 3;
inline constexpr int kCoverCurvedVertices = 15;
inline constexpr int kCoverStraight = 1 << 20;
static_assert(present::kCoverBlades == kCoverBlades, "cover.vert's blades");
static_assert(kCoverCurvedVertices == 6 * kCoverSegments - 3, "a quad a segment, the last a triangle");
// The feet a cover draw bends its cover under (present::kCoverFeet).
inline constexpr int kCoverFeet = 8;
static_assert(present::kCoverFeet == kCoverFeet, "cover.vert's feet");

// A triangle corner in its plane's target pixels, with its texel interpolants: at a pixel centre the hardware's
// interpolation gives the console's value at that pixel (bias and flip offsets included).
struct RecordCorner {
  float x = 0.0F;
  float y = 0.0F;
  float u = 0.0F;
  float v = 0.0F;
};

// A colour channel as RecordShape stores it: 2^-12 channel units, the console's 8.24 colour with its fraction's low
// 12 bits always zero, each field kColourPlaneBits wide and a value counted from kColourFloor.
inline constexpr int kColourPlaneBits = 21;
inline constexpr int kColourFloor = -64;

// One rect or triangle of a plane's pixels belonging to an op, scaled. A triangle's x0..y1 bound it. Op origins are
// in VRAM space, which record.frag reaches by adding the plane's origin. record.vert reads it as std430.
struct RecordShape {
  std::int32_t x0 = 0;
  std::int32_t y0 = 0;
  std::int32_t x1 = 0;
  std::int32_t y1 = 0;
  std::uint32_t op = 0;
  // Line pixel: its colour r | g << 8 | b << 16. Depth-tested triangle: the view units its written depth lies back by
  // (its DepthMark::bin and its vertices' back), float bits.
  std::uint32_t param = 0;
  std::uint32_t mapping = 0; // RecordMapping: how the plane's pixels map to the op's VRAM space
  std::uint32_t kind = kShapeRect;
  std::array<RecordCorner, 3> corners{};
  // r, g, b: each channel's value at pixel (x0, y0) and its steps a pixel right and down, modulo 2^kColourPlaneBits,
  // value | right << 21 then right >> 11 | down << 10 (record.frag's gouraud). Perspective-correct: each channel's
  // values at the three corners, packed alike.
  std::array<std::array<std::uint32_t, 2>, 3> colours{};
  // A textured triangle's texels: u low | u high << 8 | v low << 16 | v high << 24, inclusive. The hardware covers edge
  // pixels the console's walk does not, whose interpolants lie just past the polygon's texels.
  std::uint32_t texels = 0;
  // Bit 0: its texels and colours are perspective-correct, interpolated over z and divided by 1/z; a kShapeSmooth's
  // patch above it.
  std::uint32_t perspective = 0;
  // A depth-tested triangle's 1/z at each corner, which the hardware interpolates and tests; then how much nearer than
  // its vertices that depth lies, which all three share when it is shaded against a shadow map.
  std::array<float, 4> depths{};
};
static_assert(sizeof(RecordShape) == 128, "record.vert's Shape layout");

// The most segments a curved edge is cut into, and the chord error that picks how many: under a quarter target pixel.
inline constexpr int kSmoothMaxLevel = 6;
inline constexpr float kSmoothChordError = 0.25F;

// A kShapeSmooth's cubic patch (SmoothPatch) as one plane draws it; record.vert reads it as std430.
struct RecordPatch {
  // View space: corners 0, 1, 2 (w: each one's RecordVertex::nearer), edge 0-1's control points near 0 then 1, edge
  // 1-2's, edge 2-0's, then the centre.
  std::array<std::array<float, 4>, 10> points{};
  // Target x = view x / view z * [0] + [1]; target y = view y / view z * [0] + [2].
  std::array<float, 4> projection{};
  // Edges 0-1, 1-2, 2-0: segments | 1 << 16 when it runs from its far end (SmoothPatch::reversed); then the level, the
  // most segments of the three.
  std::array<std::uint32_t, 4> edges{};
};
static_assert(sizeof(RecordPatch) == 192, "record.vert's Patch layout");

// A quad's mapping: the plane's own scale and origin, or a crop canvas's world or UI layer (RecordCanvas).
enum RecordMapping : std::uint32_t {
  kMappingPlane = 0,
  kMappingCropWorld = 1,
  kMappingCropUi = 2,
};

// The draw area is the buffer: its columns exactly, its rows covered.
bool drawAreaSpansBuffer(const present::RecordDrawState &state, const RecordRect &buffer);

// A display buffer's wide canvas: `buffer` (native VRAM pixels) with `reach` more columns allocated each side, of
// which the window `left` and `right` (each at most `reach`) is drawn and shown.
// Its pixel (x, y) is VRAM-space pixel (originX() + x, originY() + y), which may lie outside VRAM.
//
// A crop canvas (plan 0203) has no reach: `buffer` is the band of the display it shows, its pixels `worldScale`
// target pixels per native pixel, and the primitives the title marks UI draw the whole display `uiBuffer` at
// `uiScale`, its target pixel (x, y) being UI-scaled VRAM-space pixel (uiOriginX + x, uiOriginY + y).
struct RecordCanvas {
  RecordRect buffer;
  int reach = 0;
  int left = 0;
  int right = 0;
  int worldScale = 0;
  int uiScale = 0;
  RecordRect uiBuffer;
  int uiOriginX = 0;
  int uiOriginY = 0;

  bool crop() const {
    return uiScale > 0;
  }

  int originX() const {
    return buffer.x0 - reach;
  }
  int originY() const {
    return buffer.y0;
  }
  int width() const {
    return buffer.x1 - buffer.x0 + 2 * reach;
  }
  int height() const {
    return buffer.y1 - buffer.y0;
  }
  // The window in canvas pixels.
  RecordRect window() const {
    return {reach - left, 0, reach + buffer.x1 - buffer.x0 + right, height()};
  }
  bool operator==(const RecordCanvas &) const = default;
};

// Whether a kept canvas still serves displays of this width at this reach. The two buffers of a double-buffered
// title may differ in height, so each keeps its own canvas and only a widening or width change retires one.
bool canvasSurvives(const RecordCanvas &canvas, int displayWidth, int reach);

// Whether display buffers `a` and `b` are one buffer shown at two heights: one lies within the other. The title's two
// buffers may share edge rows, as Spyro 2's do: 240 rows shown from row 0 and from row 228.
bool sameBuffer(const RecordRect &a, const RecordRect &b);

// Whether margin canvas `canvas` holds `display`: the same columns and reach, and rows around its rows. A display
// shorter than its draw area, as a title's opening and closing bars make it, keeps the canvas its frame drew into. A
// canvas taller than one field's rows holds only its exact display, never one of two buffers stacked in those rows.
bool canvasHolds(const RecordCanvas &canvas, const RecordRect &display, int reach);

// The buffer of margin canvas `canvas` with its rows grown to those of `record`'s draw areas that draw into it, within
// one field's rows.
RecordRect canvasRowsDrawn(const RecordCanvas &canvas, const present::FrameRecord &record);

// The crop canvas of `display` keeping `p`/`q` of its rows at unit `unit` (present::CropBand, present::cropUnit): the
// world at q * unit, the UI at p * unit, centred over it.
RecordCanvas cropCanvas(const RecordRect &display, int p, int q, int unit);

// Plane 0 is the VRAM image; plane 1 + i is canvas i.
inline constexpr int kRecordMaxCanvases = 2;
inline constexpr int kRecordPlanes = 1 + kRecordMaxCanvases;

// Quads [first, end) of one plane, in that plane's pixels. `dirty` (native pixels of the plane) covers what they
// write, a few rects so that a texture page written beside the drawn buffer does not span the VRAM between them;
// `reads` holds what the batch's passes read of the plane's snapshot, which must equal the plane there first: on the
// image, every op's texels and copy source, and on any plane the destinations of ops that read them from the snapshot
// (not in-pass).
struct RecordPlaneBatch {
  std::uint32_t firstShape = 0;
  std::uint32_t endShape = 0;
  RectRegion dirty;
  RectRegion reads;
};

// One render pass per plane. Every pass of a batch reads the snapshots as they were before it.
struct RecordBatch {
  std::array<RecordPlaneBatch, kRecordPlanes> planes;
};

// A read-back texture page, sampled from the rasterizer's capture until something writes the page.
struct RecordReadBack {
  RecordRect page;     // texels at `texMode`, VRAM rows
  RecordRect pageVram; // the same, VRAM halfwords
  int texMode = 0;
  RecordRect read;     // VRAM-space native pixels; the page's first texel is read's first pixel
  RecordRect captured; // what the capture holds: `read`, widened by that side's margin where it meets its canvas edge
  std::uint32_t weights = 0; // kOpReadBackWeights

  bool operator==(const RecordReadBack &) const = default;
};

// Canvas pixels (`rect`, native VRAM space) copied into the read-back capture before batch `beforeBatch`.
struct RecordCapture {
  std::uint32_t beforeBatch = 0;
  int plane = 0;
  RecordRect rect;
};

struct RecordRasterPlan {
  int scale = 1;
  std::vector<RecordOp> ops;
  // Per op, the depth run a kOpDepthTest op draws in: a Model part's stencil id (kModelIds) or a tested Polygon's depth
  // group number; 0 for the rest.
  std::vector<std::uint32_t> depthRuns;
  std::array<std::vector<RecordShape>, kRecordPlanes> shapes;
  std::vector<RecordBatch> batches;
  std::span<const std::uint16_t> clutPool;
  std::span<const std::uint16_t> uploadPool;
  // The record's last read-back declaration that lands in a canvas, captured where it stands.
  std::optional<RecordCapture> capture;
  // The read-back texture in force after this record.
  std::optional<RecordReadBack> readBack;
  // Per plane (not a crop canvas), plane pixels an opaque fill of the record writes before the record reads any of
  // them, by sampling, copying, capturing or reading its destination: what they held before the record never shows.
  std::array<std::vector<RecordRect>, kRecordPlanes> overwritten;
  // Per plane, ascending shape indices inside a batch before which the target's earlier writes must reach in-pass
  // reads (RecordPlanner::setDestinationReadsInPass, unordered).
  std::array<std::vector<std::uint32_t>, kRecordPlanes> syncs;
  // The canvas plane kOpCanvasTexels ops sample, 0 for none. A draw mapping a displayed buffer one texel per pixel at
  // 15 bits reads its canvas at scale, margins included; one canvas a record, and none while a capture is held.
  int sampledCanvas = 0;
  // The scene the record's depth-tested triangles after its ShadowSceneRef shade against (kOpShadow), and the camera
  // they are drawn through.
  std::shared_ptr<const present::ShadowScene> shadow;
  present::SceneCamera shadowView;
  // The scene its kOpSurface triangles shade under.
  std::optional<present::SurfaceScene> surface;
  // The clouds its Sky ops shade over their sky.
  std::optional<present::SkyScene> sky;
  // The puffs its Sky ops' pixels may meet.
  RecordSkyBins skyBins{};
  // The cover view each kShapeCover shape draws, and the drawing-coordinate columns it shows of it.
  struct Cover {
    std::shared_ptr<const present::CoverView> view;
    float left = 0.0F;
    float right = 0.0F;
  };
  std::vector<Cover> covers;
  // The kShapeSmooth shapes' patches, and each one's draw area in its plane's target pixels, which its draw scissors.
  std::vector<RecordPatch> patches;
  std::vector<RecordRect> patchScissors;
};

// Plans records into reused buffers; a plan stays valid until the next call.
class RecordPlanner {
public:
  RecordPlanner();
  ~RecordPlanner();
  RecordPlanner(const RecordPlanner &) = delete;
  RecordPlanner &operator=(const RecordPlanner &) = delete;

  // The rasterizer reads a draw's destination in-pass, so a draw that reads its destination where the batch already
  // wrote starts no new batch; only a draw that samples, as a texture, what the batch wrote still does. `ordered`: the
  // read sees every earlier draw (Metal framebuffer fetch); else it sees the draws before the plane's last sync
  // (RecordRasterPlan::syncs), and such a draw starts after a new one.
  void setDestinationReadsInPass(bool inPass, bool ordered);
  // The outline fonts, one bit each, whose glyphs draw from the atlas at native scale too: lettering, whose bitmap
  // need not hold its text (present::OutlineLettering).
  void setLetteredFonts(std::uint32_t fonts);
  // The replacements textured primitives sample where they lie in a replaced upload (kOpReplace), null for none.
  void setReplacements(const present::TextureReplacements *replacements);

  // Every entry of a complete record, in order, into VRAM and into each canvas it reaches. A primitive
  // whose draw area spans exactly a canvas's buffer columns and covers its rows draws there with the
  // horizontal clip widened by the margin; any other write lands in a canvas only where it lands in the
  // buffer, except a fill spanning the buffer's columns, which spans the canvas's. An in-between plans with
  // `declares` false: it samples `readBack` but captures nothing. The polygons `depth` tests carry their depth
  // plane; with no test, every primitive draws in slot order.
  const RecordRasterPlan &plan(const present::FrameRecord &record,
                               int scale,
                               std::span<const RecordCanvas> canvases,
                               const std::optional<RecordReadBack> &readBack,
                               bool declares,
                               const RecordDepth &depth);
  // The whole of `vram` written over the image and the band of each crop canvas, for a record that cannot be
  // replayed; ends any read-back texture.
  const RecordRasterPlan &
  planVramUpload(std::span<const std::uint16_t> vram, int scale, std::span<const RecordCanvas> canvases);
  // The band of each crop canvas among `canvases` copied from the image, for a canvas just made.
  const RecordRasterPlan &planCropSeed(int scale, std::span<const RecordCanvas> canvases);

private:
  class Builder;
  std::unique_ptr<Builder> builder_;
  std::vector<std::uint32_t> order_; // the entries' planning order (orderEntries), empty for record order
};

} // namespace psx::gpu
