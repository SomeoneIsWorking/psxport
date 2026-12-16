#include "timing.h"

#include "cdc_state.h"
#include "core.h"
#include "game.h"
#include "gpu_device.h"

#include <algorithm>
#include <optional>
#include <utility>

namespace psx::frame {

uint64_t Timing::readEmulatedCpuTicks(void *context) {
  return static_cast<Timing *>(context)->mEmulatedTime.nowTicks();
}

void Timing::bindCdcClock(psx::cd::CdController *cdc) {
  cdc->bindTickSource(this, readEmulatedCpuTicks);
}

void Timing::advanceGuestInstructionTicks(uint32_t ticks) {
  guestInstructionTicks += ticks;
  mEmulatedTime.advanceInstructions(ticks);
  game->sio.service();
  serviceCdc();
}

bool Timing::advanceDisplayFields(FieldCadence cadence, uint32_t fieldRateMilliHz) {
  if (cadence.fields <= 0 || cadence.parts <= 0 || fieldRateMilliHz == 0) {
    return false;
  }
  const std::optional<uint64_t> waitEnd = mEmulatedTime.displayWaitEndTicks(
      static_cast<uint32_t>(cadence.fields), static_cast<uint32_t>(cadence.parts), fieldRateMilliHz);
  if (waitEnd) {
    serviceDeviceEventsBefore(*waitEnd);
  }
  if (!mEmulatedTime.advanceDisplayFields(
          static_cast<uint32_t>(cadence.fields), static_cast<uint32_t>(cadence.parts), fieldRateMilliHz)) {
    return false;
  }
  // Re-anchored before the field's callbacks run, or one would request the field it is inside.
  game->core.hostTurn.onDisplayField(game->core);
  game->sio.service();
  const uint32_t completed = consumeCompletedDisplayFields(cadence);
  for (uint32_t field = 0; field < completed && !mTitleRunsVBlankHandler; ++field) {
    // The guest waits in VSync between turns and takes each field's VBlank before the next is latched.
    if (game->core.irqPendingEnabled(IRQ_BIT_VBLANK)) {
      game->hle.irqPoll(&game->core);
    }
    game->core.raiseInterrupt(IRQ_BIT_VBLANK);
  }
  serviceCdc();
  game->fieldDigest.recordField(*game);
  return true;
}

// The guest waits in VSync while the drive keeps reading: each deadline inside the wait raises its interrupt at its own
// time, so the guest's handler takes every sector the head reaches, not one per field edge.
void Timing::serviceDeviceEventsBefore(uint64_t endTicks) {
  uint64_t deadline = 0;
  std::optional<uint64_t> serviced;
  for (;;) {
    // An interrupt raised before this point is taken before the clock moves past it.
    if (game->core.irqPendingEnabled() != 0u) {
      game->hle.irqPoll(&game->core);
    }
    if (!game->cdc.nextDeadlineTicks(&deadline) || deadline >= endTicks) {
      return;
    }
    // An event the guest cannot take yet stays due; the field edge services it again.
    if (serviced && deadline <= *serviced) {
      return;
    }
    if (deadline > mEmulatedTime.nowTicks()) {
      mEmulatedTime.advanceTo(deadline);
    }
    serviced = mEmulatedTime.nowTicks();
    serviceCdc();
  }
}

namespace {

unsigned __int128 gcd128(unsigned __int128 a, unsigned __int128 b) {
  while (b != 0) {
    const unsigned __int128 remainder = a % b;
    a = b;
    b = remainder;
  }
  return a;
}

} // namespace

uint32_t Timing::consumeCompletedDisplayFields(FieldCadence cadence) {
  const auto fields = static_cast<uint32_t>(cadence.fields);
  const auto parts = static_cast<uint32_t>(cadence.parts);
  const unsigned __int128 common = gcd128(mDisplayFieldPhaseDenominator, parts);
  const unsigned __int128 leftScale = parts / common;
  const unsigned __int128 rightScale = mDisplayFieldPhaseDenominator / common;
  const unsigned __int128 denominator = mDisplayFieldPhaseDenominator * leftScale;
  const unsigned __int128 numerator = mDisplayFieldPhaseNumerator * leftScale + fields * rightScale;
  const unsigned __int128 completed = numerator / denominator;
  mDisplayFieldPhaseNumerator = numerator % denominator;
  mDisplayFieldPhaseDenominator = denominator;
  if (mDisplayFieldPhaseNumerator == 0) {
    mDisplayFieldPhaseDenominator = 1;
  } else {
    const unsigned __int128 reduction = gcd128(mDisplayFieldPhaseNumerator, mDisplayFieldPhaseDenominator);
    mDisplayFieldPhaseNumerator /= reduction;
    mDisplayFieldPhaseDenominator /= reduction;
  }
  return static_cast<uint32_t>(completed);
}

std::optional<uint64_t> Timing::ticksUntilDeviceEvent() const {
  uint64_t deadline = 0;
  if (!game->cdc.nextDeadlineTicks(&deadline)) {
    return std::nullopt;
  }
  const uint64_t now = mEmulatedTime.nowTicks();
  return deadline > now ? deadline - now : 0;
}

uint64_t Timing::emulatedCpuTicks() const {
  return mEmulatedTime.nowTicks();
}

uint64_t Timing::displayBoundaryTicks() const {
  return mEmulatedTime.boundaryTicks();
}

uint32_t Timing::vsyncFields(uint32_t requested) const {
  return std::max(requested, mEmulatedTime.fieldsSinceBoundary(fieldRateMilliHz(displayFieldRate())) + 1u);
}

uint64_t Timing::ticksToNextField() const {
  return mEmulatedTime.ticksToNextField(fieldRateMilliHz(displayFieldRate()));
}

void Timing::noteVSyncWait(uint32_t requested) {
  mVSyncWaitFields = vsyncFields(requested > mFieldsSinceVSyncWait ? requested - mFieldsSinceVSyncWait : 0u);
}

uint32_t Timing::fieldSpinFields(uint32_t requested) const {
  return vsyncFields(1u) + std::max(requested, 1u) - 1u;
}

void Timing::noteFieldSpin(uint32_t requested) {
  mVSyncWaitFields = fieldSpinFields(requested);
}

uint32_t Timing::takeStepFields() {
  if (mVSyncWaitFields != 0) {
    mFieldsSinceVSyncWait = 0;
    return std::exchange(mVSyncWaitFields, 0u);
  }
  const uint32_t fields = std::max(1u, mEmulatedTime.fieldsSinceBoundary(fieldRateMilliHz(displayFieldRate())));
  mFieldsSinceVSyncWait = std::min(mFieldsSinceVSyncWait, UINT32_MAX - fields) + fields;
  return fields;
}

// Root counter 2 on the emulated clock, wrapping at 16 bits; mode bit 9 is system clock / 8, and sync
// modes 0 and 3 stop it. The target/wrap IRQ and the reached-target status bits are not modelled.
uint16_t Timing::rootCounter2() const {
  const uint32_t syncMode = (rootCounter2Mode >> 1u) & 0x3u;
  const bool stopped = (rootCounter2Mode & 0x1u) != 0 && (syncMode == 0u || syncMode == 3u);
  if (stopped) {
    return rootCounter2BaseValue;
  }
  const unsigned shift = (rootCounter2Mode & 0x200u) ? 3u : 0u; // bit 9: system clock / 8
  const uint64_t count = rootCounter2BaseValue + ((mEmulatedTime.nowTicks() - rootCounter2OriginTicks) >> shift);
  if (rootCounter2Mode & 0x008u) { // reset on target: the programmed target is the wrap period
    const uint32_t period = rootCounter2Target > 1u ? rootCounter2Target : 1u;
    return static_cast<uint16_t>(count % period);
  }
  return static_cast<uint16_t>(count);
}

// Writing the value restarts counting from it.
void Timing::rootCounter2WriteValue(uint16_t value) {
  rootCounter2BaseValue = value;
  rootCounter2OriginTicks = mEmulatedTime.nowTicks();
}

// A mode write resets the counter to zero, as on hardware.
void Timing::rootCounter2WriteMode(uint32_t mode) {
  rootCounter2Mode = mode & 0x3FFu;
  rootCounter2BaseValue = 0;
  rootCounter2OriginTicks = mEmulatedTime.nowTicks();
}

void Timing::rootCounter2WriteTarget(uint32_t target) {
  rootCounter2Target = target & 0xFFFFu;
}

uint32_t Timing::takeRootCounter2Interrupts() {
  const uint64_t now = mEmulatedTime.nowTicks();
  const bool interrupting = (rootCounter2Mode & 0x18u) == 0x18u && rootCounter2Target > 1u;
  const std::optional<uint64_t> from = mRootCounter2Taken;
  mRootCounter2Taken = now;
  if (!interrupting || !from || *from < rootCounter2OriginTicks || *from > now) {
    return 0;
  }
  const unsigned shift = (rootCounter2Mode & 0x200u) ? 3u : 0u;
  const auto reached = [&](uint64_t ticks) {
    return (rootCounter2BaseValue + ((ticks - rootCounter2OriginTicks) >> shift)) / rootCounter2Target;
  };
  return static_cast<uint32_t>(reached(now) - reached(*from));
}

DisplayFieldRate Timing::displayFieldRate() const {
  return psx::frame::displayFieldRate(game != nullptr && game->core.gpuDevice().displayArea().pal);
}

uint64_t Timing::hSyncTotal() const {
  const DisplayFieldRate rate = displayFieldRate();
  return mEmulatedTime.hSyncCount(fieldRateMilliHz(rate), displayLinesPerField(rate == DISPLAY_FIELD_RATE_PAL));
}

uint64_t Timing::hSyncsSinceDisplayBoundary() const {
  const DisplayFieldRate rate = displayFieldRate();
  return mEmulatedTime.hSyncsSinceBoundary(fieldRateMilliHz(rate),
                                           displayLinesPerField(rate == DISPLAY_FIELD_RATE_PAL));
}

uint16_t Timing::hSyncCounter() const {
  return static_cast<uint16_t>(hSyncTotal() - rootCounter1Offset);
}

void Timing::hSyncCounterWrite(uint16_t value) {
  rootCounter1Offset = hSyncTotal() - value;
}

void Timing::serviceCdc() {
  if (game->cdc.service()) {
    game->core.irqStatLatch();
  }
}

void Timing::frameTick() {
  vblank += 1u;
}

uint64_t Timing::displayField() const {
  return hSyncTotal() / displayLinesPerField(displayFieldRate() == DISPLAY_FIELD_RATE_PAL);
}

Timing::ClockSnapshot Timing::clockSnapshot() const {
  return {mEmulatedTime.q32(),
          static_cast<uint64_t>(mDisplayFieldPhaseNumerator),
          static_cast<uint64_t>(mDisplayFieldPhaseDenominator),
          mVSyncWaitFields,
          mFieldsSinceVSyncWait};
}

void Timing::restoreClockSnapshot(const ClockSnapshot &clock) {
  mEmulatedTime.restore(clock.time);
  mDisplayFieldPhaseNumerator = clock.displayPhaseNumerator;
  mDisplayFieldPhaseDenominator = clock.displayPhaseDenominator;
  mVSyncWaitFields = clock.vsyncWaitFields;
  mFieldsSinceVSyncWait = clock.fieldsSinceVSyncWait;
}

} // namespace psx::frame
