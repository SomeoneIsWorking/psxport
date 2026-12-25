// gpu_device.cpp — GpuDevice: GP0 framed by the record tap; the GP1 registers, scanline clock and read port beside it.
#include "gpu_device.h"

#include "vram_pixel.h"

#include <lucent/log.h>

#include <algorithm>
#include <cstdlib>

namespace psx::gpu {

void GpuDevice::advanceTo(frame::CpuTicks now) {
  mRegisters.advanceTo(static_cast<std::uint64_t>(now));
}

void GpuDevice::syncControl() {
  mTap.setControl(mRegisters.texDisableAllowed());
}

void GpuDevice::noteDrawEntry(std::uint32_t field) {
  mTap.noteDrawEntry(field);
}

void GpuDevice::beginChain(std::uint32_t head) {
  mTap.beginChain(head, mTap.drawRegisters().state);
}

void GpuDevice::endChain() {
  mTap.endChain();
}

void GpuDevice::enterSlot(const std::optional<present::OtSlot> &slot, bool descending) {
  mTap.enterSlot(slot, descending, mTap.drawRegisters().state);
}

void GpuDevice::gp0(uint32_t word, const Gp0Origin &origin) {
  if (mReadPort.reading()) {
    // A GP0 word while a VRAM read still has words to send is not modelled: the read ends there.
    lucent::error("gpu-device",
                  "GP0 word {:#010x} at {:08X} (packet {:08X}) behind an unfinished VRAM read begun by packet {:08X}",
                  word,
                  origin.sourceAddress,
                  origin.packet,
                  mReadPacket);
    mReadPort.cancel();
  }
  mTap.onGp0(word, origin);
  if (const std::optional<Gp0RectWords> request = mTap.takeReadRequest()) {
    mReadPort.begin(*request, mResolved);
    mReadPacket = origin.packet;
  }
  if (mTap.takeInterruptRequest()) {
    mRegisters.requestInterrupt();
  }
}

void GpuDevice::gp0Packet(const Gp0Packet &packet) {
  std::size_t at = mReadPort.reading() ? 0 : mTap.onPacket(packet);
  for (; at < packet.words.size(); ++at) {
    gp0(packet.words[at], packet.origin(at));
  }
}

void GpuDevice::gp1(uint32_t word, frame::CpuTicks now) {
  advanceTo(now);
  const std::uint32_t command = mRegisters.gp1(word);
  if (command == kGp1Reset) {
    mReadPort.cancel();
    mTap.onSoftReset();
    mTap.onCommandReset();
  } else if (command == kGp1ResetCommandBuffer) {
    mReadPort.cancel();
    mTap.onCommandReset();
  } else if (command == kGp1Info) {
    mReadPort.info(word, mTap.drawRegisters());
  }
  syncControl();
}

uint32_t GpuDevice::read() {
  return mReadPort.read();
}

uint32_t GpuDevice::status(frame::CpuTicks now) {
  advanceTo(now);
  syncControl();
  return mRegisters.status(mTap.drawRegisters(), mTap.fifo(), mReadPort.reading());
}

void GpuDevice::sealRecord(present::FrameRecord &into) {
  mTap.seal(into);
}

void GpuDevice::loadImage(VramRect rect, std::span<const uint16_t> pixels, std::uint32_t owner) {
  const int x = rect.x;
  const int y = rect.y;
  const int width = rect.width;
  const int height = rect.height;
  if (width <= 0 || height <= 0) {
    return;
  }
  const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
  if (pixels.size() < count) {
    lucent::error("gpu-device", "loadImage {}x{} given {} pixels", width, height, pixels.size());
    std::abort();
  }
  const Gp0Origin origin{.owner = owner};
  gp0(0xA0000000u, origin);
  gp0((static_cast<uint32_t>(y & 0x1FF) << 16) | static_cast<uint32_t>(x & 0x3FF), origin);
  gp0((static_cast<uint32_t>(height) << 16) | static_cast<uint32_t>(width), origin);
  for (size_t i = 0; i < count; i += 2) {
    const uint32_t low = pixels[i];
    const uint32_t high = i + 1 < count ? pixels[i + 1] : 0u; // an odd count pads the last word
    gp0(low | (high << 16), origin);
  }
}

DeviceVram GpuDevice::vram() {
  return DeviceVram(mResolved);
}

VramPoint GpuDevice::drawAreaOrigin() const {
  const present::RecordDrawState &state = mTap.drawRegisters().state;
  return {state.clipX0, state.clipY0};
}

Rgb24Picture GpuDevice::picture(VramRect rect, bool depth24) {
  const int x = rect.x;
  const int y = rect.y;
  const int width = rect.width;
  const int height = rect.height;
  const uint16_t *vram = mResolved.settled(depth24 ? VramRect{x, y, (width * 3 + 1) / 2, height} : rect).data();
  const auto at = [vram](int column, int row) {
    return vram[static_cast<size_t>(row & (kVramHeight - 1)) * kVramWidth +
                static_cast<size_t>(column & (kVramWidth - 1))];
  };
  Rgb24Picture out{
      width,
      height,
      std::vector<uint8_t>(static_cast<size_t>(std::max(width, 0)) * static_cast<size_t>(std::max(height, 0)) * 3u)};
  uint8_t *dst = out.pixels.data();
  for (int row = 0; row < height; row++) {
    for (int column = 0; column < width; column++) {
      if (depth24) {
        // Three bytes per pixel, packed across the halfwords of the row.
        for (int channel = 0; channel < 3; channel++) {
          const int byteIndex = column * 3 + channel;
          const uint16_t half = at(x + byteIndex / 2, y + row);
          *dst++ = static_cast<uint8_t>((byteIndex & 1) ? (half >> 8) : (half & 0xFF));
        }
      } else {
        const VramPixel pixel = decodeVramPixel(at(x + column, y + row));
        *dst++ = static_cast<uint8_t>(scale5to8(pixel.red));
        *dst++ = static_cast<uint8_t>(scale5to8(pixel.green));
        *dst++ = static_cast<uint8_t>(scale5to8(pixel.blue));
      }
    }
  }
  return out;
}

bool GpuDevice::save(psx::platform::BlobWriter &out, std::string &error) const {
  if (!mTap.betweenCommands() || mReadPort.reading()) {
    error = "the GPU is inside a GP0 command or a VRAM read";
    return false;
  }
  mRegisters.save(out);
  mReadPort.save(out);
  return true;
}

bool GpuDevice::load(psx::platform::BlobReader &in, std::string &error) {
  if (!mRegisters.load(in)) {
    error = "gpu section: the GPU registers do not decode";
    return false;
  }
  mReadPort.load(in);
  mTap.onStateReplaced();
  return true;
}

} // namespace psx::gpu
