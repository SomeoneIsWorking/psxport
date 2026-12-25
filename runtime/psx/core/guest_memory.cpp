#include "core.h"
#include "guest_memory_map.h"
#include "invalidation.h"
#include "io_peripherals.h"
#include "render_substrate.h"
#include "side_effect_journal.h"

#include <cstdlib>
#include <cstring>
#include <lucent/log.h>

void Core::readCString(uint32_t address, char *out, size_t cap) {
  size_t i = 0;
  for (; i + 1 < cap; i++) {
    const uint8_t ch = mem_r8(address + (uint32_t)i);
    out[i] = (char)ch;
    if (!ch) {
      break;
    }
  }
  out[i < cap ? i : cap - 1] = 0;
}
std::span<uint8_t> Core::mapTitleData(uint32_t bytes, TitleData kind) {
  if (titleData_ || bytes == 0u || bytes > psx::kExpansion1Bytes) {
    lucent::error("mem", "title data window: {} bytes asked, {} mapped", bytes, titleDataBytes_);
    std::abort();
  }
  titleData_ = std::make_unique<uint8_t[]>(bytes);
  titleDataBytes_ = bytes;
  titleDataKind_ = kind;
  lucent::info("mem", "title data window: {} bytes at 0x{:08X}", bytes, psx::kExpansion1PhysicalBase);
  return titleData();
}
void Core::readBytes(uint32_t address, std::span<std::byte> out) {
  if (const uint8_t *p = host_ptr({address, static_cast<uint32_t>(out.size())})) {
    memcpy(out.data(), p, out.size());
    return;
  }
  for (size_t i = 0; i < out.size(); i++) {
    out[i] = static_cast<std::byte>(mem_r8(address + static_cast<uint32_t>(i)));
  }
}
uint32_t Core::deviceRead(uint32_t a, uint32_t bytes) {
  if (sideEffectJournal == nullptr) {
    return io_read(a, bytes);
  }
  // A discarded run holds guest time, so a counter derived from it reads its held value and touches nothing.
  if (sideEffectJournal->mode() == psx::cpu::SideEffectMode::Discard && psx::platform::readsGuestClock(a)) {
    return io_read(a, bytes);
  }
  if (const auto replayed = sideEffectJournal->replayDeviceRead(a, bytes)) {
    return *replayed;
  }
  const uint32_t value = io_read(a, bytes);
  sideEffectJournal->recordDeviceRead(a, bytes, value);
  return value;
}
void Core::deviceWrite(uint32_t a, uint32_t v, uint32_t bytes) {
  if (sideEffectJournal == nullptr || sideEffectJournal->admitDeviceWrite(a, bytes, v)) {
    io_write(a, v, bytes);
  }
}
void Core::keepStores(GuestSpan span) {
  uint8_t *p = host_ptr(span);
  if (p == nullptr) {
    lucent::error("redraw", "kept span 0x{:08X}+0x{:X} is not guest storage", span.address, span.bytes);
    std::abort();
  }
  writeRollback.keep(p, span.bytes);
  vertexPlaces.keepPlaces(span.address, span.bytes);
}

void Core::restoreWhole(GuestSpan span) {
  uint8_t *p = host_ptr(span);
  if (p == nullptr) {
    lucent::error("redraw", "whole span 0x{:08X}+0x{:X} is not guest storage", span.address, span.bytes);
    std::abort();
  }
  writeRollback.restoreWhole(p, span.bytes);
}

void Core::mem_write(uint32_t a, std::span<const uint8_t> bytes, psx::cpu::ExecutableWriteSource source) {
  if (bytes.empty()) {
    return;
  }
  const auto size = static_cast<uint32_t>(bytes.size());
  uint8_t *p = host_ptr({a, size});
  if (!p) {
    // Device registers, or a span leaving its region, take one store per byte.
    for (uint32_t i = 0; i < size; i++) {
      mem_w8_unnotified(a + i, bytes[i]);
    }
    psx::cpu::notifyExecutableWrite(*this, {a, a + size}, source);
    return;
  }
  if (storeWatch.armed()) {
    for (uint32_t i = 0; i < size; i++) {
      storeWatch.observe(*this, {a + i, bytes[i], 1});
    }
  }
  const bool booked = bookStore(p, {a, size});
  memcpy(p, bytes.data(), size);
  if (booked && executor_->storeReachesCode(a, size)) {
    psx::cpu::notifyExecutableWrite(*this, {a, a + size}, source);
  }
}
