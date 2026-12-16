// gpu_device.h — the PSX GPU device: GP0 into the record, GP1/GPUSTAT/GPUREAD, VRAM as readers see it.
#pragma once

#include "device_vram.h"
#include "display_registers.h"
#include "drawn_pixels.h"
#include "emulated_time.h"
#include "gp0_record_tap.h"
#include "gpu_read_port.h"
#include "gpu_registers.h"
#include "resolved_vram.h"
#include "rgb24_picture.h"
#include "vram_mirror.h"
#include "vram_rect.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace psx::gpu {

// One machine's GPU, powered on.
class GpuDevice {
public:
  GpuDevice() = default;
  GpuDevice(const GpuDevice &) = delete;
  GpuDevice &operator=(const GpuDevice &) = delete;

  void gp0(uint32_t word, const Gp0Origin &origin = {});
  // A guest packet's words in order, as gp0 of each with its origin: whole commands go to the tap at once.
  void gp0Packet(const Gp0Packet &packet);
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
  // The guest recoloured displayed pixels in place (record_raster_setup.h); the record does it at scale, margins too.
  void recolour(const present::Recolour &recolour) {
    mTap.recolour(recolour);
  }
  // The OT walk reached a named bucket, or left the named tables (nullopt).
  void enterSlot(const std::optional<present::OtSlot> &slot, bool descending);
  // A DrawOTag walk of the chain at `head` begins and ends: the record notes its entries as one chain run.
  void beginChain(std::uint32_t head);
  void endChain();
  // The device's scanline clock runs to `now` first.
  void gp1(uint32_t word, frame::CpuTicks now);
  uint32_t read();
  uint32_t status(frame::CpuTicks now);

  // A CPU->VRAM upload the guest's libgpu would have sent as GP0(A0) (an HLE'd LoadImage).
  // `owner` is the OwnerLedger handle of the code uploading (a LoadImage port writer).
  void loadImage(VramRect rect, std::span<const uint16_t> pixels, std::uint32_t owner);

  // 1024x512 1555 halfwords, row-major, settled as read.
  // VRAM as guest and host readers see it: the mirror, drawn pixels resolved through `drawn`.
  DeviceVram vram();
  // VRAM as uploads, fills and copies left it, drawn pixels as last known: what seeds a new record image.
  DeviceVram writtenVram() {
    return DeviceVram(mMirror);
  }
  void useDrawnPixels(DrawnPixels *drawn) {
    mResolved.useDrawnPixels(drawn);
  }
  DisplayArea displayArea() const {
    return mRegisters.display().area();
  }
  // Top-left of the GP0(E3) drawing area: where the frame being drawn lands.
  VramPoint drawAreaOrigin() const;
  // A VRAM rectangle as 8-bit RGB, read as 15-bit pixels or as 24-bit display data.
  Rgb24Picture picture(VramRect rect, bool depth24);

  // The registers, scanline clock and GPUREAD latch; refused while a command is partly sent or a read is unfinished.
  bool save(psx::platform::BlobWriter &out, std::string &error) const;
  // Replaces the device's state with save()'s; the record tap follows with resumeRecord.
  bool load(psx::platform::BlobReader &in, std::string &error);
  // The record tap's sequences and record in progress, carried beside save(); resumeRecord follows load().
  void saveRecord(psx::platform::BlobWriter &out) const {
    mTap.save(out);
  }
  // After load and before resumeRecord: a machine state's native VRAM (1024x512), none of it drawn.
  void seedVram(std::span<const std::uint16_t> vram) {
    mMirror.seed(vram);
  }
  void resumeRecord(TapResume &&resume) {
    mTap.resume(std::move(resume), mRegisters.texDisableAllowed());
  }

  // The GP0 work executed since the previous call, in execution order, into `into`, whose storage the next
  // record reuses.
  void sealRecord(present::FrameRecord &into);

private:
  void advanceTo(frame::CpuTicks now);
  // The GP1 side of the draw environment, after a GP1 write or a clock step.
  void syncControl();

  GpuRegisters mRegisters;
  GpuReadPort mReadPort;
  std::uint32_t mReadPacket = 0; // the ordering-table packet that began the read, 0 when none
  VramMirror mMirror;
  Gp0RecordTap mTap{mMirror, mResolved};
  ResolvedVram mResolved{mMirror, mTap};
};

} // namespace psx::gpu
