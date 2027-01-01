// render_state.h — RenderState: one Game's present targets on the RenderDevice it presents through.
#pragma once
#include "art_scene.h"
#include "depth_test.h"
#include "drawn_pixels.h"
#include "pixel_size.h"
#include "present_clip.h"
#include "present_plan.h"
#include "present_sink.h"
#include "present_worker.h"
#include "readback_queue.h"
#include "record_rasterizer.h"
#include "render_pane.h"
#include "renderdoc_capture.h"
#include "shadow_scene.h"
#include "viewport_layout.h"

#include <lucent/log.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

class Game;

namespace psx::render {

class RenderDevice;

// Pictures RenderState::capturePresent and captureClip brought to host memory: 4 bytes a pixel, a refused one empty.
struct Captures {
  PixelSize size; // of a present
  bool bgra = false;
  std::vector<std::vector<std::uint8_t>> presents;
  std::vector<std::vector<std::uint8_t>> clip; // PresentClip's frames, in pieces
  std::vector<std::uint16_t> clipDelaysMs;
};

class RenderState final : public gpu::DrawnPixels {
public:
  RenderState(Game &game, RenderDevice &device);
  // Releases this Game's device objects; the device outlives this.
  ~RenderState();
  RenderState(const RenderState &) = delete;
  RenderState &operator=(const RenderState &) = delete;

  RenderDevice &device() const {
    return device_;
  }
  // The device and this Game's overlay, brought up on first use.
  void bringUp();

  // A present is built, then shown. A display present to the window is drawn straight into the swapchain image at
  // show, in one pass from its source (the record image or device VRAM); the present image is built from it only
  // when something reads that image (a present shot, a window resized since the build). Panes and host pictures are
  // built into the present image, which show() letterboxes into the window. `display` is the guest display rect in VRAM
  // at its native width. A record present's rasterization and submit run on the render thread; every other entry
  // here waits for it first (settle()).
  void buildDisplay(gpu::VramRect display, present::ScanoutWindow window);
  // Waits for the build on the render thread and hands its work to the meter.
  void settle() const;
  // The record image takes `record` when no present drew it: called with the last sealed record before the next seal.
  void catchUp(const present::FrameRecord &record);
  // Drawn VRAM pixels from the record image at native scale, after the last sealed record reached it; false when the
  // image does not hold that record or the GPU refuses the copy.
  bool resolve(gpu::VramRect rect, const present::FrameRecord *inProgress, std::span<std::uint16_t> out) override;
  // A host RGBA8 picture (movie frame, splash) letterboxed 4:3 and faded by `fade`.
  void buildImage(const std::uint8_t *rgba, PixelSize size, float fade);
  // A host screen assembled from panes, drawn in order (render_panes.cpp).
  void buildPanes(std::span<const Pane> panes);
  // Shows the last build in the window, or hands it to the host it was given to (presentToHost).
  void show();
  // From here every present is built into the present image and `shown` is called in place of the window: another Game
  // draws this one's picture in its own.
  void presentToHost(std::function<void()> shown) {
    hostShown_ = std::move(shown);
  }
  // The present image; what a host draws. Null before the first present.
  SDL_GPUTexture *presentedImage() const {
    return presentImage_;
  }
  // The present image read back, opaque and at most `maxHeight` lines high; none before the first present.
  std::optional<present::ArtImage> presentPicture(int maxHeight);
  // Re-shows the last build without building anything (debug-server pause loop).
  void repaint();
  // What the window shows: the letterboxed picture with the overlay, at the sink's size, either leg.
  void presentShot(const char *path);
  // Every picture the window shows from now on, as raw frames into one file or pipe, until an empty path. A pipe holds
  // the game back until its reader has the picture. What was opened, or why nothing was.
  std::string film(const std::string &path);
  // The last second of window presents as an animated PNG; false when none is held.
  bool writeClip(const char *path) {
    settle();
    return clip_.write(path);
  }
  // What the window shows now, or the last second of presents, on its way to host memory while the game runs on; false
  // when there is none. takeCaptures() gives them once capturesReady().
  bool capturePresent();
  // The clip goes in pieces, one a call: true while there was one.
  bool beginClipCapture();
  bool captureClipPiece();
  bool capturesReady() const {
    return readbacks_.drained();
  }
  Captures takeCaptures();
  // The record picture, or the device's displayed VRAM.
  void shot(const char *path);
  // REPL `preseq`: the next `count` presents written as numbered PPMs.
  void preseqArm(int count, const char *dir);
  void preseqCapture();

  // The record canvases' buffers and windows for a machine state.
  std::vector<CanvasWindows> canvasWindows() const;
  // A state load's canvases, the records drawn again at scale and the saved native VRAM under them, handed to the
  // rasterizer now or when it is made (RecordRasterizer::restore).
  void restoreRecords(std::vector<CanvasWindows> canvases,
                      std::vector<present::FrameRecord> records,
                      std::vector<std::uint16_t> vram);
  // A state load: the guest display plan relatched for the restored display, before any frame seals its windows.
  void latchRestoredDisplay();

  // The size this Game's present image is built at: the sink's.
  PixelSize presentImageSize() const;
  // Where the last display present put guest VRAM on the sink; none for a host picture or a crop band.
  std::optional<present::SinkPlacement> placement() const {
    settle();
    return placement_;
  }

private:
  void ensureVramTexture();
  void uploadDeviceVram(SDL_GPUCommandBuffer *cmd, std::span<const std::uint16_t> vram);
  void ensurePresentImage(PixelSize size);
  void ensureHostImage(PixelSize size);
  present::PresentInputs presentInputs(gpu::VramRect display, int nativeWidth, present::ScanoutWindow window);
  // Whether the record picture presents the display rather than the device's VRAM.
  bool recordPresents() const;
  // This present's guest display plan, latched before anything sizes, announces or draws it.
  void latchDisplay(gpu::VramRect display);
  // What a record present's build takes from the guest thread, so the guest goes on while it runs.
  struct RecordBuild {
    const present::FrameRecord *record = nullptr;
    const present::FrameRecord *composed = nullptr;
    bool advances = false;
    int scale = 1;
    RecordView view;
    const present::OutlineAtlas *outline = nullptr;
    std::array<std::uint32_t, 4> faces{};
    bool countPixels = false;
    bool depth = false;
    bool perspective = false;
    gpu::RecordSmooth smooth;
  };
  // Nothing when the display is not presented from the record picture.
  std::optional<RecordBuild> recordBuild(const present::PresentInputs &inputs);
  // The guest's depth marks and shadow scenes as they stand, for the rasterizer to read.
  void snapshotDepth();
  // The rest of buildDisplay: the record picture when `record`, then the present's own draw and submit.
  void buildPresent(present::PresentInputs inputs, const std::optional<RecordBuild> &record);
  void presentRecord(const RecordBuild &build, present::PresentInputs &inputs);
  // A state load's records drawn into the record image now (RecordRasterizer::redrawRestored).
  void redrawRestored();
  // A state load's records become the record image's, before anything draws over them.
  void takeRestored();
  // redrawRestored() whatever the scanout depth.
  void redrawLoaded();
  // The record view of `display` under this frame's guest display plan.
  RecordView recordView(const gpu::RecordRect &display) const;
  bool recordShot(const char *path);
  void drawPresentImage(SDL_GPUCommandBuffer *cmd,
                        const present::PresentPlan &plan,
                        SDL_GPUTexture *source,
                        SDL_GPUTexture *interior);
  // The pending direct picture into the present image, in its own submit; nothing when none is pending.
  void buildDirectImage();
  // Counts the present and marks it for show().
  void finishBuild(bool built);
  void buildHostImage(SDL_GPUCommandBuffer *cmd, float fade);
  void showPresentImage(SDL_GPUCommandBuffer *cmd);
  void takeHostEvents();
  // The window's contents drawn into `target`: the present image letterboxed, the overlay on top.
  void recordScreen(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *target, PixelSize size);
  // The built present image into the motion clip when it goes to the window.
  void clipPresent(SDL_GPUCommandBuffer *cmd);

  Game &game_;
  RenderDevice &device_;
  bool overlayBound_ = false;

  // The device VRAM image the Device path and a 24bpp display present from.
  SDL_GPUTexture *vramTexture_ = nullptr;
  SDL_GPUTransferBuffer *vramUpload_ = nullptr;
  // A host picture's source.
  SDL_GPUTexture *hostImage_ = nullptr;
  SDL_GPUTransferBuffer *hostUpload_ = nullptr;
  PixelSize hostImageSize_;

  // The presented picture at sink resolution: what the window shows and what a present shot reads.
  SDL_GPUTexture *presentImage_ = nullptr;
  PixelSize presentImageSize_;
  // The last display present to the window, not built into the present image: show() draws it from its source.
  struct DirectPicture {
    present::PresentPlan plan;
    SDL_GPUTexture *source = nullptr;
    SDL_GPUTexture *interior = nullptr; // RecordPicture::interior
  };
  std::optional<DirectPicture> direct_;
  SinkIdleState sink_;
  // The window's contents off-screen, for a present shot.
  SDL_GPUTexture *screenImage_ = nullptr;
  SDL_GPUTransferBuffer *screenReadback_ = nullptr;
  PixelSize screenImageSize_;

  bool showPending_ = false;
  std::function<void()> hostShown_;

  std::uint64_t presentSerial_ = 0;

  // RenderPath::Record's rasterizer and what the last present took from it.
  std::unique_ptr<RecordRasterizer> record_;
  // A state load's canvases, records and native VRAM while there is no rasterizer to take them.
  struct RestoredPicture {
    std::vector<CanvasWindows> canvases;
    std::vector<present::FrameRecord> records;
    std::vector<std::uint16_t> vram;
  };
  std::optional<RestoredPicture> restored_;
  bool presentsRecord_ = false;
  debug::RenderDocCapture renderDoc_;
  // The fences of the last two presents' build and show submits, newest at `newestPresentFence_`. A window that gives
  // no swapchain image (hidden, minimised, a GPU behind) puts no other bound on the work in flight, and the kernel then
  // blocks a submit until work queued seconds earlier retires.
  std::array<SDL_GPUFence *, 4> presentFences_{};
  std::size_t newestPresentFence_ = 0;
  // The slots of the last two builds' fences, empty once a later submit took the slot. dropsInBetween() reads the
  // older.
  std::optional<std::size_t> newestBuildFence_;
  std::optional<std::size_t> olderBuildFence_;
  // Submits a present's `cmd` once the GPU has finished the oldest present still in flight.
  void submitPresent(SDL_GPUCommandBuffer *cmd, const char *where);
  bool dropsInBetween();
  // `gputime` (with `perf`): every submit waits for the GPU and the wait is charged per present (RenderDevice).
  lucent::Channel gpuTime_{"gputime"};
  int recordFade_[4] = {};     // mode, r, g, b
  bool recordBlanked_ = false; // the display was off at the present: the shot is black
  // The last present's display rect in VRAM, for a Device-path shot.
  gpu::VramRect lastDisplay_{0, 0, 320, 240};
  // The VRAM point at the present source's (0, 0), and where the last display present placed VRAM.
  std::optional<gpu::VramPoint> sourceOrigin_;
  std::optional<present::SinkPlacement> placement_;

  // The window presents a bug report's motion clip is cut from.
  PresentClip clip_;

  // The render thread and what its last build left for the guest thread. The build reads the snapshots, never the
  // guest's own state, which the next logic frame changes while it runs.
  mutable PresentWorker worker_;
  mutable GpuWork builtWork_;
  mutable bool built_ = false;
  mutable double builtInMs_ = 0.0; // what the last build took, until settle() hands it to the meter
  std::vector<std::uint16_t> buildVram_;
  present::DepthTest buildDepth_;
  present::ShadowScenes buildShadows_;
  present::CoverViews buildCovers_;

  // The window's picture, drawn again and read back; empty when the GPU refused.
  MappedTransfer screenPixels(const char *what);
  void ensureScreenImage(PixelSize size);
  void filmScreen();

  struct FileCloser {
    void operator()(std::FILE *file) const {
      std::fclose(file);
    }
  };
  std::unique_ptr<std::FILE, FileCloser> film_;
  long filmed_ = 0;

  // capturePresent and captureClip: the pictures in flight, which of them are the clip, and what they are.
  ReadbackQueue readbacks_;
  std::vector<bool> readbackIsClip_;
  Captures captures_;

  int preseqLeft_ = 0;
  int preseqIndex_ = 0;
  char preseqDir_[128] = {0};
};

} // namespace psx::render
