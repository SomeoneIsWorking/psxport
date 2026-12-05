// gpu_device.h — the PSX GPU device: Beetle's gpu.c, the only VRAM and register file the guest sees.
#pragma once

#include "device_vram.h"
#include "drawn_pixels.h"
#include "emulated_time.h"
#include "gp0_record_tap.h"
#include "resolved_vram.h"
#include "rgb24_picture.h"
#include "vram_mirror.h"
#include "vram_rect.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace psx::gpu {

// Beetle gpu.c's default visible scanlines (LineVisFirst + 16 or 20, 240 or 288 lines).
inline constexpr int kNtscWindowFirstLine = 16;
inline constexpr int kNtscWindowLines = 240;
inline constexpr int kPalWindowFirstLine = 20;
inline constexpr int kPalWindowLines = 288;

// The VRAM rectangle the display scans out, as GP1(05/07/08) programmed it.
struct DisplayArea {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0; // GP1(07) range lines (x2 at 480-line interlace)
  // Beetle's fixed scanout window, scanlines 16 (NTSC) or 20 (PAL) on, 240 or 288 per field; the range sits
  // windowTop rows below its top and the window's other rows scan out black.
  int windowLines = 0;
  int windowTop = 0;
  bool depth24 = false;
  bool pal = false;     // GP1(08) video mode: 50 Hz fields
  bool enabled = false; // GP1(03) display enable: off scans out black
};

// One machine's GPU. gpu.c keeps its state in globals, so one device is bound to them at a time:
// every entry point binds its own device first, parking the previously bound one's state with it.
// gpu.c's own VRAM, settled when read (GPU_SetDeferPixels): what the tap checks the device against until the
// device stops drawing.
class BeetleVram final : public VramReader {
public:
  std::span<const std::uint16_t> settled(VramRect rect) override;
  void read(VramRect rect, std::span<std::uint16_t> out) override;
};

class GpuDevice {
public:
  GpuDevice();
  ~GpuDevice();
  GpuDevice(const GpuDevice &) = delete;
  GpuDevice &operator=(const GpuDevice &) = delete;

  void gp0(uint32_t word, const Gp0Origin &origin = {});
  // Draw work enters the GPU in display field `field` (an OT walk, a block DMA, a GP0 port write).
  void noteDrawEntry(std::uint32_t field);
  // A replayed draw section samples its moment in display field `field`: the record's draw entry.
  void noteSectionEntry(std::uint32_t field) {
    mTap.noteSectionEntry(field);
  }
  // The guest filled a page from display pixels it read back; only the record sees this (record_raster_setup.h).
  void declareReadBack(const present::ReadBackTexture &texture) {
    mTap.declareReadBack(texture);
  }
  // The OT walk reached a named bucket, or left the named tables (nullopt).
  void enterSlot(const std::optional<present::OtSlot> &slot, bool descending);
  // A DrawOTag walk of the chain at `head` begins and ends: the record notes its entries as one chain run.
  void beginChain(std::uint32_t head);
  void endChain();
  // The device's scanline clock runs from `now`.
  void gp1(uint32_t word, frame::CpuTicks now);
  uint32_t read();
  uint32_t status(frame::CpuTicks now);

  // A CPU->VRAM upload the guest's libgpu would have sent as GP0(A0) (an HLE'd LoadImage).
  // `owner` is the OwnerLedger handle of the code uploading (a LoadImage port writer).
  void loadImage(VramRect rect, std::span<const uint16_t> pixels, std::uint32_t owner);

  // 1024x512 1555 halfwords, row-major, settled as read.
  // VRAM as guest and host readers see it: the mirror, drawn pixels resolved through `drawn`.
  DeviceVram vram();
  // gpu.c's own VRAM, every draw in it: what seeds the record image and checks it, and what a device drawing offline
  // (picker art) reads, while gpu.c still draws.
  DeviceVram drawnVram() {
    return DeviceVram(mBeetleVram);
  }
  void useDrawnPixels(DrawnPixels *drawn) {
    mResolved.useDrawnPixels(drawn);
  }
  DisplayArea displayArea();
  // Top-left of the GP0(E3) drawing area: where the frame being drawn lands.
  VramPoint drawAreaOrigin();
  // A VRAM rectangle as 8-bit RGB, read as 15-bit pixels or as 24-bit display data.
  Rgb24Picture picture(VramRect rect, bool depth24);

  // Beetle's own state stream for this device.
  std::vector<uint8_t> saveState();
  // The CPU tick the scanline clock has reached; none before its first access.
  std::optional<uint64_t> clockTicks() const;
  // `clockTicks` resumes the scanline clock where the saving machine left it.
  bool loadState(std::span<const uint8_t> bytes, std::optional<uint64_t> clockTicks);
  // The record tap's sequences and record in progress, carried beside saveState(); resumeRecord follows loadState().
  void saveRecord(psx::platform::BlobWriter &out) const {
    mTap.save(out);
  }
  // After loadState and before resumeRecord: a machine state's native VRAM (1024x512), none of it drawn.
  void seedVram(std::span<const std::uint16_t> vram) {
    mMirror.seed(vram);
  }
  void resumeRecord(TapResume &&resume) {
    mTap.resume(std::move(resume));
  }

  // The GP0 work executed since the previous call, in execution order, into `into`, whose storage the next
  // record reuses.
  void sealRecord(present::FrameRecord &into);

  // gpu.c's frame-end callback (PSX_RequestMLExit) for the bound device.
  static void noteFieldEnd();

private:
  struct Scanout;

  void bind();
  // gpu.c's census counters before a step; probe() reports the step's delta from them.
  struct CensusMark {
    unsigned long dispatched = 0;
    unsigned long dropped = 0;
  };
  static CensusMark censusMark();
  void advanceTo(frame::CpuTicks now);
  DeviceProbe probe(CensusMark before) const;
  // The draw environment a primitive submitted now is drawn under.
  present::RecordDrawState drawState() const;

  std::unique_ptr<Scanout> mScanout;
  std::vector<uint8_t> mParked; // this device's state while another device is bound
  bool mPowered = false;
  bool mClockStarted = false;
  uint64_t mClockTicks = 0; // CPU tick the scanline clock has reached
  bool mFieldEnded = false;
  mutable BeetleVram mBeetleVram;
  VramMirror mMirror;
  Gp0RecordTap mTap;
  ResolvedVram mResolved{mMirror, mTap};

  static inline GpuDevice *sBound = nullptr;
  static inline int sLive = 0;
};

} // namespace psx::gpu
