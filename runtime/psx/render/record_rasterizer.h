// record_rasterizer.h — FrameRecords rasterized in record order into one VRAM image.
#pragma once

#include "frame_record.h"
#include "gpu_work.h"
#include "guest_widescreen_projection.h"
#include "outline_text.h"
#include "record_cover.h"
#include "record_raster_setup.h"
#include "record_shadow_map.h"
#include "render_device.h"
#include "vram_rect.h"

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace psx::render {

// A texture and the rect of it to show, in its native pixels, each `scale` texels a side. Only the columns of `drawn`
// (inside `rect`, same rows) hold picture; the rest of `rect` shows black.
struct RecordPicture {
  SDL_GPUTexture *texture = nullptr;
  gpu::RecordRect rect;
  gpu::RecordRect drawn;
  int scale = 1;
  // The VRAM point at the texture's (0, 0); none for a crop band, whose world and UI have their own scales.
  std::optional<gpu::VramPoint> origin;
  // A margin canvas's buffer columns (`interiorRect`, in the texture's pixels) are left in the VRAM image they are
  // drawn on, `interior`, at the same VRAM point; none for any other picture.
  SDL_GPUTexture *interior = nullptr;
  gpu::RecordRect interiorRect;
};

// A margin canvas's buffer and the windows of the record that last drew it, as a machine state carries it.
struct CanvasWindows {
  gpu::RecordRect buffer;
  present::HorizontalMargins view;
  present::HorizontalMargins drawn;
};

// What a present shows: the guest display (native VRAM pixels) and the widest margin either side can take, or the
// band of it a crop keeps.
struct RecordView {
  gpu::RecordRect display;
  int reach = 0;
  present::CropBand crop;
};

// The record.frag variant an op draws through: Opaque (RECORD_OPAQUE) for an op that never discards, so Apple GPUs keep
// hidden-surface removal; Triangle and Sprite (RECORD_LEAN with RECORD_TRIANGLE, RECORD_SPRITE) for the other triangles
// and sprites, each shader that kind's code alone; Lean (RECORD_LEAN) for the other line pixels and fills; Sky
// (RECORD_SKY) for Sky ops; Flame (RECORD_FLAME) for Flame ops; Lava (RECORD_LAVA) for Lava ops; Full for the rest.
enum class RecordShader : std::uint8_t { Opaque, Triangle, Sprite, Lean, Full, Sky, Flame, Lava };
inline constexpr std::size_t kRecordShaders = 8;

// The image is VRAM at an integer scale, RG8 holding 1555 halfwords. Each record applies on top of
// the one before it; when that chain breaks, the device's VRAM is uploaded instead. With a reach,
// each displayed buffer also has a wide canvas (RecordCanvas) that the record draws into beside VRAM, inside the
// drawn window of the record's own windows (FrameRecord::windows), and a present shows the view window of the record
// that last drew that canvas, black where that record drew nothing;
// the VRAM image stays exactly the device's, and textures and copies read only it, except a declared
// read-back page, which is read from the canvas pixels captured for it (gpu::RecordReadBack). With a crop, each
// displayed buffer instead has a crop canvas (gpu::cropCanvas) holding the band at its own scale, and a present shows
// it whole.
class RecordRasterizer {
public:
  explicit RecordRasterizer(RenderDevice &device);
  ~RecordRasterizer();
  RecordRasterizer(const RecordRasterizer &) = delete;
  RecordRasterizer &operator=(const RecordRasterizer &) = delete;

  // One present into `cmd`: `composed` when given and drawable, then with `advanceToRecord` the image is brought to
  // `record` without showing it; else `record` through update(). True when `composed` was drawn. The polygons
  // `depth` tests order by depth among themselves; with no test, everything draws in slot order. Under `gputime` the
  // work is submitted stage by stage (stage()), and `cmd` comes back as the buffer the caller submits last.
  bool show(SDL_GPUCommandBuffer *&cmd,
            const present::FrameRecord &record,
            const present::FrameRecord *composed,
            bool advanceToRecord,
            std::span<const std::uint16_t> vram,
            int scale,
            const RecordView &view,
            const gpu::RecordDepth &depth);
  // Brings the image to the end of `record` when it is the record after the last applied one and no present drew
  // it (a frame shown by the device picture, a dropped present), so every sealed record reaches the image.
  void catchUp(SDL_GPUCommandBuffer *&cmd, const present::FrameRecord &record);
  // A state load's records drawn again at `scale` under `view` now, submitting through `cmd`, for a read that comes
  // before the next show() would draw them; nothing when no load is pending.
  void redrawRestored(SDL_GPUCommandBuffer *&cmd, int scale, const RecordView &view);
  [[nodiscard]] bool restorePending() const {
    return restorePending_;
  }
  // Whether show() brings the image to `record` without the device's VRAM: the chain holds it or `record` follows it.
  [[nodiscard]] bool reaches(const present::FrameRecord &record) const {
    const ChainStep step = stepTo(record);
    return vram_.image != nullptr && !restorePending_ && (step == ChainStep::Held || step == ChainStep::Next);
  }
  // Whether the image holds VRAM as `record` left it.
  [[nodiscard]] bool holds(const present::FrameRecord &record) const {
    return vram_.image != nullptr && chained_ && !restorePending_ && applied_ == record.sequence();
  }
  // `rect` (inside VRAM) of the image at native scale into `out`, submitting `cmd` first: each pixel the sample at
  // its block's (0, 0), the one point the scaled raster shares with gpu.c's. With `prefix`, the record in progress
  // so far is drawn over the image on the in-between plane and read from there; the chain is untouched.
  // False, with `out` untouched, when the GPU refuses the copy.
  bool readNative(SDL_GPUCommandBuffer *&cmd,
                  gpu::VramRect rect,
                  const present::FrameRecord *prefix,
                  std::span<std::uint16_t> out);
  // Whether the chained image ends before `record`.
  [[nodiscard]] bool behind(const present::FrameRecord &record) const {
    return vram_.image != nullptr && chained_ && record.sequence() > applied_;
  }

  // The outline font atlas kOpOutline ops sample from the next show() on, uploaded when its generation is new, and
  // its button slots' face colours (present::buttonFaceColours).
  void useOutline(const present::OutlineAtlas *atlas, const std::array<std::uint32_t, 4> &faces);
  // The replacements kOpReplace ops sample from the next show() on, what they put into their atlas uploaded now.
  void useReplacements(const present::TextureReplacements *replacements);

  // Whether the next show() counts its covered pixels; every other GpuWork count is always kept.
  void countPixels(bool counting) {
    countPixels_ = counting;
  }
  // The GPU work the last show() recorded.
  [[nodiscard]] const GpuWork &work() const {
    return work_;
  }

  // `picture` at the image scale as row-major halfwords, after everything submitted before it; a margin canvas's
  // buffer columns are first copied in from its interior.
  MappedTransfer download(const RecordPicture &picture);

  // Each margin canvas's buffer and windows.
  std::vector<CanvasWindows> canvasWindows() const;
  // A state load: the image and canvases are the replaced run's. The next show uploads `vram` (the saved native VRAM,
  // 1024x512), makes a canvas for each of `canvases` and draws `records` (oldest first) again at scale on top, then
  // continues the chain from the last of them, so the pictures they drew show as the saving run showed them.
  void restore(std::vector<CanvasWindows> canvases,
               std::vector<present::FrameRecord> records,
               std::vector<std::uint16_t> vram);

  SDL_GPUTexture *image() const {
    return vram_.image;
  }
  // What the last update or drawInBetween put on screen.
  RecordPicture presented() const {
    return presented_;
  }
  int scale() const {
    return scale_;
  }
  std::uint64_t replayed() const {
    return replayed_;
  }
  std::uint64_t resynced() const {
    return resynced_;
  }

private:
  // Brings the image to the end of `record` and shows `view`. `vram` is the device's VRAM, which seeds the image
  // when it has none yet or a state load interrupted `record`.
  void
  update(const present::FrameRecord &record, std::span<const std::uint16_t> vram, int scale, const RecordView &view);

  // Rasterizes `record` onto copies of the VRAM state before it and shows `view` of them, leaving the
  // chain untouched. That state is the image when `record` follows the last applied record, or the
  // kept state before the last applied record with entries when `record` is that one. False, with
  // nothing drawn, when neither holds or `view` has no canvas yet.
  bool drawInBetween(const present::FrameRecord &record, int scale, const RecordView &view);

  // Under `gputime`, the work recorded since the last stage is timed as `label` (RenderDevice::stage).
  void stage(const char *label);

  struct Buffer {
    SDL_GPUBuffer *buffer = nullptr;
    std::uint32_t size = 0;
  };
  using Region = gpu::RectRegion;
  // A render target, the copy of it every pass reads, the target an in-between draws into, and the
  // target as it was before the last applied record.
  struct Plane {
    SDL_GPUTexture *image = nullptr;
    SDL_GPUTexture *snapshot = nullptr; // equals the target wherever a pass reads it (RecordPlaneBatch::reads)
    SDL_GPUTexture *inBetween = nullptr;
    SDL_GPUTexture *before = nullptr;
    SDL_GPUTexture *depth = nullptr; // made when a record first depth-tests on this plane; cleared per record
    int width = 0;                   // native pixels
    int height = 0;
    int scale = 0;   // texels per native pixel
    int originX = 0; // VRAM-space position of pixel (0, 0)
    int originY = 0;
    // The VRAM plane's copies refresh only where they may differ from the image (from the target, for the
    // snapshot): a record writes a draw buffer, not the whole of VRAM. Canvases copy their windows whole.
    Region beforeDiffers;
    Region inBetweenDiffers;
    Region snapshotDiffers;
    // Where `before` was not kept, because the last applied record filled it before reading it
    // (RecordRasterPlan::overwritten); an in-between drawn over `before` must overwrite it the same way.
    std::vector<gpu::RecordRect> staleBefore;
  };
  // `shape`'s window is the drawn window of the record that last drew it, `view` that record's view. A margin canvas's
  // buffer has the rows its frames draw, of which `display` is the part last shown.
  struct Canvas {
    gpu::RecordCanvas shape;
    gpu::RecordRect display;
    present::HorizontalMargins view;
    Plane plane;
    std::uint64_t shown = 0;
  };

  void ensureImage(int scale);
  // Applies `record` on top of the image, or uploads the device VRAM when it does not follow.
  void advance(const present::FrameRecord &record, std::span<const std::uint16_t> vram);
  // How `record` stands to the chain: unchained, the last applied record, the next one, the next one a state load
  // interrupted, or past a gap.
  enum class ChainStep : std::uint8_t { Unchained, Held, Next, Interrupted, Gap };
  [[nodiscard]] ChainStep stepTo(const present::FrameRecord &record) const;
  // Applies `record` on the chained image; false when the image needs seeding. A record that does not follow the
  // last applied one is a fault.
  bool follow(const present::FrameRecord &record);
  // Seeds the in-between planes from the image (`onImage`) or the kept state before it, then draws `plan` on them.
  void drawOver(const gpu::RecordRasterPlan &plan, const present::HorizontalMargins &margins, bool onImage);
  Plane makePlane(const gpu::RecordCanvas &shape, int scale);
  void releasePlane(Plane &plane);
  // Keeps a canvas for `view`'s display, created from the image with empty margins and `windows`.
  void showCanvas(const RecordView &view, const present::RecordWindows &windows);
  // A new margin canvas's image and before, black: only its margins are ever drawn or read, its buffer's columns
  // stay in the VRAM image (RecordPicture::interior).
  void clearCanvas(Canvas &canvas);
  // A new canvas of `shape` and `windows`, seeded from the image; the least recently shown goes when all are taken.
  Canvas &addCanvas(const gpu::RecordCanvas &shape, const present::RecordWindows &windows);
  // Every margin canvas grown to the rows `record` draws beside its buffer (gpu::canvasRowsDrawn), what it holds kept,
  // so a display that next shows more rows finds them drawn. Only before a present, which names the new textures.
  void growCanvases(const present::FrameRecord &record);
  // `record` rasterized on top of the image and canvases, the state before it kept.
  void apply(const present::FrameRecord &record);
  // The restore(): the device's VRAM, the carried canvases and the carried records drawn again.
  void redrawRestored(const RecordView &view);
  // A new crop canvas: its band copied from the image at the canvas's scale.
  void seedCrop(Canvas &canvas);
  // The canvas `view` shows at this image scale.
  gpu::RecordCanvas viewShape(const RecordView &view) const;
  Canvas *canvasFor(const RecordView &view);
  // The shapes the planner draws `margins` into, in plane order.
  std::span<const gpu::RecordCanvas> canvasShapes(present::HorizontalMargins margins);
  // Whether `plan` changed canvas `index`: drew into it, or into the image inside a margin canvas's buffer.
  bool drewCanvas(const gpu::RecordRasterPlan &plan, std::size_t index) const;
  // A canvas `plan` drew into takes its windows.
  void adoptWindows(const gpu::RecordRasterPlan &plan, const present::RecordWindows &windows);
  // The part of plane `index` a record of `margins` can change or show: the canvas windows before and after it.
  gpu::RecordRect copiedRect(int index, present::HorizontalMargins margins);
  // copiedRect less a margin canvas's buffer columns, which its before, in-between and snapshot copies never read:
  // only its margins are drawn, and its buffer's columns are the image's (RecordPicture::interior).
  std::array<gpu::RecordRect, 2> copiedStrips(int index, present::HorizontalMargins margins);
  Plane &plane(int index);
  // Shows the canvas's windows, or `windows` for an in-between that drew the canvas.
  void present(const RecordView &view, bool inBetween, const present::RecordWindows *windows);
  void execute(const gpu::RecordRasterPlan &plan, bool inBetween);
  // Shapes [first, end) of a pass, each run of depth-tested shapes through its depth pipelines.
  void drawShapes(SDL_GPURenderPass *pass,
                  const gpu::RecordRasterPlan &plan,
                  std::size_t plane,
                  std::span<const gpu::RecordShape> shapes,
                  std::uint32_t firstShape,
                  std::span<const std::uint32_t> syncs,
                  std::uint32_t planeVertexShape,
                  bool depthTarget,
                  const SDL_Rect &whole);
  // Copies the capture's canvas pixels into capture_, sized to them: a margin canvas's buffer columns from the image.
  void capture(const gpu::RecordCapture &capture);
  // `source` of `from` to (`toX`, `toY`) of `to`, both in native pixels of textures at `scale`.
  struct TextureCopy {
    SDL_GPUTexture *from = nullptr;
    gpu::RecordRect source;
    SDL_GPUTexture *to = nullptr;
    int toX = 0;
    int toY = 0;
    int scale = 1;
  };
  void copyTexture(const TextureCopy &copy);
  // `region` of `from` to the same place in `to`, but for `skip`.
  void copyRegion(SDL_GPUTexture *from,
                  SDL_GPUTexture *to,
                  const Region &region,
                  int scale,
                  std::span<const gpu::RecordRect> skip = {});
  // `rect` of `from` to the same place in `to`, but for `skip`.
  void copySame(SDL_GPUTexture *from,
                SDL_GPUTexture *to,
                const gpu::RecordRect &rect,
                int scale,
                std::span<const gpu::RecordRect> skip);
  void ensureBuffer(Buffer &buffer, std::uint32_t bytes);
  void ensureTransfer(SDL_GPUTransferBuffer *&transfer,
                      std::uint32_t &size,
                      SDL_GPUTransferBufferUsage usage,
                      std::uint32_t bytes);
  void releaseImage();
  // Puts the lava's noise in the outline indices' place, which no Lava op reads, or the indices back.
  void bindLavaLattice(SDL_GPURenderPass *pass, bool bound);

  RenderDevice &device_;
  RecordShadowMap shadowMap_;
  SDL_GPUCommandBuffer *cmd_ = nullptr; // the buffer show() records into
  // One draw path's pipelines: without a depth target, everything in record order; with one, slot order (no test,
  // no write), a depth group's test (colour where it passes, marked in stencil) and the group's depth written where
  // marked, moved back by its bin, an object over the scene writing its depth, a Model's four, and a test alone
  // (DepthOrder::Tested: colour where it passes, depth and stencil left).
  struct Pipelines {
    SDL_GPUGraphicsPipeline *plain = nullptr;
    SDL_GPUGraphicsPipeline *slot = nullptr;
    SDL_GPUGraphicsPipeline *slotUncover = nullptr; // where it painted over ground cover, the cover's depth goes
    SDL_GPUGraphicsPipeline *groupTest = nullptr;
    SDL_GPUGraphicsPipeline *groupMark = nullptr;
    SDL_GPUGraphicsPipeline *object = nullptr;
    SDL_GPUGraphicsPipeline *objectAmidCover = nullptr; // over ground cover, at its true depth
    SDL_GPUGraphicsPipeline *modelTest = nullptr;
    SDL_GPUGraphicsPipeline *modelPaint = nullptr;
    SDL_GPUGraphicsPipeline *modelUncover = nullptr; // as slotUncover, leaving the Model's own depth
    SDL_GPUGraphicsPipeline *modelMark = nullptr;
    SDL_GPUGraphicsPipeline *modelClear = nullptr;
    SDL_GPUGraphicsPipeline *tested = nullptr;
    SDL_GPUGraphicsPipeline *solid = nullptr; // DepthOrder::Solid: colour and depth where it passes, no Model's
  };
  Pipelines makePipelines(bool fetch, RecordShader shader);
  void release(Pipelines &pipelines);
  // The set an op draws through: the ops that read the target (a blend or a mask test) through a reading set, the rest
  // through a writing one; each set in the record.frag variant the op needs (RecordShader). Where the device fetches
  // its target in-pass, only the reading sets fetch; elsewhere both read the snapshot and the reading sets are the
  // writing ones.
  const Pipelines &pipelines(bool reads, RecordShader shader) const {
    return sets_[(reads && fetches_ ? kRecordShaders : 0) + static_cast<std::size_t>(shader)];
  }
  bool fetches_ = false;
  std::array<Pipelines, 2 * kRecordShaders> sets_;         // writing, then reading, each by RecordShader
  std::unique_ptr<RecordCover> cover_;                     // ground cover's meshes and draws
  std::vector<std::pair<std::size_t, std::size_t>> marks_; // drawShapes' unmarked tested shapes [from, end)
  gpu::RecordDepth depth_;                                 // this present's
  gpu::RecordPlanner planner_;
  Plane vram_;
  std::vector<Canvas> canvases_;
  std::array<gpu::RecordCanvas, gpu::kRecordMaxCanvases> shapes_{};
  std::uint64_t shows_ = 0;
  // A state load's canvases and records, until the next show draws them.
  std::vector<CanvasWindows> restoredCanvases_;
  std::vector<present::FrameRecord> restoredRecords_;
  std::vector<std::uint16_t> restoredVram_;
  RecordPicture presented_;
  int scale_ = 0;
  // The read-back texture records sample (gpu::RecordReadBack) and the canvas pixels captured for it.
  std::optional<gpu::RecordReadBack> readBack_;
  SDL_GPUTexture *capture_ = nullptr;
  int captureWidth_ = 0; // native pixels, at scale_
  int captureHeight_ = 0;
  // The outline atlas (present::OutlineAtlas) as uploaded.
  SDL_GPUTexture *outlineFields_ = nullptr;
  SDL_GPUTexture *outlineIndices_ = nullptr;
  std::uint64_t outlineGeneration_ = 0;
  int outlineScale_ = 0;
  std::array<present::OutlineAtlasFont, present::kMaxOutlineFonts> outlineFonts_{};
  std::array<std::uint32_t, 4> outlineFaces_{};
  // The replacement atlas (present::TextureReplacements::atlasSize) and what it holds.
  SDL_GPUTexture *replaceAtlas_ = nullptr;
  present::AtlasSpace::Size replaceSize_;
  // The lava's noise (lava_lattice.h), made when a record first draws lava.
  SDL_GPUTexture *lavaLattice_ = nullptr;

  Buffer shapeBuffer_;
  Buffer ops_;
  Buffer cluts_;
  Buffer pixels_;
  Buffer patches_; // gpu::RecordRasterPlan::patches
  SDL_GPUTransferBuffer *upload_ = nullptr;
  SDL_GPUTransferBuffer *readback_ = nullptr;
  std::uint32_t uploadSize_ = 0;
  std::uint32_t readbackSize_ = 0;

  std::uint64_t applied_ = 0;
  std::uint64_t beforeOf_ = 0; // the last applied record with entries; those after it changed nothing
  std::uint64_t replayed_ = 0;
  std::uint64_t resynced_ = 0;
  GpuWork work_;
  SDL_GPUTextureFormat depthFormat_ = SDL_GPU_TEXTUREFORMAT_INVALID;
  bool chained_ = false;    // the image holds the device's VRAM after record `applied_`
  bool beforeHeld_ = false; // every plane's `before` holds it before record `beforeOf_`
  bool restorePending_ = false;
  bool countPixels_ = false;
};

} // namespace psx::render
