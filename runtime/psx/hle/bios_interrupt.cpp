#include "bios_interrupt.h"
#include "core.h"
#include "execution_control.h"
#include "guest_call.h"
#include <cstdlib>
#include <lucent/log.h>

namespace {

constexpr uint32_t kResumeOffset = 0x00u;
constexpr uint32_t kSpOffset = 0x04u;
constexpr uint32_t kFpOffset = 0x08u;
constexpr uint32_t kS0Offset = 0x0Cu;
constexpr uint32_t kGpOffset = 0x2Cu;

uint32_t enterInterruptCustomExit(Core *c, uint32_t buffer) {
  if (!buffer) {
    return 0;
  }
  const uint32_t resume = c->mem_r32(buffer + kResumeOffset);
  if (!resume) {
    return 0;
  }
  psx::hle::enterInterruptHandlerContext(c, buffer);
  c->r[psx::cpu::kV0] = 1;
  return resume;
}

} // namespace

void psx::hle::saveJmpBuf(Core *c, uint32_t buffer) {
  c->mem_w32(buffer + kResumeOffset, c->r[psx::cpu::kRa]);
  c->mem_w32(buffer + kSpOffset, c->r[psx::cpu::kSp]);
  c->mem_w32(buffer + kFpOffset, c->r[psx::cpu::kFp]);
  for (uint32_t i = 0; i < 8; i++) {
    c->mem_w32(buffer + kS0Offset + 4u * i, c->r[psx::cpu::kS0 + i]);
  }
  c->mem_w32(buffer + kGpOffset, c->r[psx::cpu::kGp]);
}

void psx::hle::traceInterruptCustomExit(Core *c, uint32_t buffer) {
  if (!buffer || !lucent::channel_on("bios")) {
    return;
  }
  lucent::debug("bios",
                "B0:0x19 custom-exit buf=0x{:08X}: ra=0x{:08X} sp=0x{:08X} fp=0x{:08X} gp=0x{:08X}",
                buffer,
                c->mem_r32(buffer + kResumeOffset),
                c->mem_r32(buffer + kSpOffset),
                c->mem_r32(buffer + kFpOffset),
                c->mem_r32(buffer + kGpOffset));
  for (uint32_t i = 0; i < 8; i++) {
    lucent::debug("bios", "  s{} = 0x{:08X}", i, c->mem_r32(buffer + kS0Offset + 4u * i));
  }
}

bool psx::hle::enterInterruptHandlerContext(Core *c, uint32_t buffer) {
  if (!buffer) {
    return false;
  }
  c->r[psx::cpu::kSp] = c->mem_r32(buffer + kSpOffset);
  c->r[psx::cpu::kFp] = c->mem_r32(buffer + kFpOffset);
  for (uint32_t i = 0; i < 8; i++) {
    c->r[psx::cpu::kS0 + i] = c->mem_r32(buffer + kS0Offset + 4u * i);
  }
  c->r[psx::cpu::kGp] = c->mem_r32(buffer + kGpOffset);
  return true;
}

BiosInterruptDispatchResult
psx::hle::dispatchInterruptCustomExit(Core *c, uint32_t buffer) {
  const uint32_t resume = enterInterruptCustomExit(c, buffer);
  if (!resume) {
    return BiosInterruptDispatchResult::Refused;
  }
  const psx::cpu::ExecutionResult result = psx::cpu::dispatchGuestNow(*c, resume);
  if (result.reason == psx::cpu::ExecutionExitReason::ExceptionReturn) {
    return BiosInterruptDispatchResult::ReturnedFromException;
  }
  if (!psx::cpu::requireGuestReturn(result, "BIOS custom exception exit")) {
    abort();
  }
  return BiosInterruptDispatchResult::FellThrough;
}

void psx::hle::returnFromException(Core &core, bool custom_exit_active) {
  if (!custom_exit_active) {
    lucent::error("irq", "B0:0x17 ReturnFromException called without an active custom exit");
    abort();
  }
  psx::cpu::requestExecutionExit(core, psx::cpu::ExecutionExitReason::ExceptionReturn);
}
