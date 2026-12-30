// The SPU register file, DMA port and mixer, served by Beetle's spu.c on the bound SpuDevice.
#pragma once

#include <cstdint>
#include <span>

class Core;

namespace psx::audio::spu {

// `debug spu` print counters; log numbering only, never machine state.
struct DebugCounters {
  long writes = 0;
  long dataPortWrites = 0;
  long voiceWrites = 0;
  long keyOffWrites = 0;
  long mainVolumeWrites = 0;
  long cdVolumeWrites = 0;
  std::uint32_t transferAddress = 0;
  long dmaCalls = 0;
  long dmaWords = 0;
};

void write(std::uint32_t addr, std::uint32_t val);
std::uint32_t read(std::uint32_t addr);
void dmaWrite(const std::uint32_t *words, int count);
int dmaRead(std::uint32_t *words, int count);
// A field owing `clocks` starts at emulated CPU tick `now`: register and DMA accesses inside it first run
// the SPU to the guest's time, up to those clocks.
void beginField(std::uint64_t now, std::int32_t clocks);
// End the field: run whatever of its `clocks` the accesses did not.
void finishField(std::int32_t clocks);
// Drain up to `maxFrames` mixed 44.1 kHz stereo frames; returns the frames written.
int render(std::int16_t *out, int maxFrames);
// Samples beside sound RAM, for sounds the console has no room for: `samples` stand at byte `address` of a second sound
// RAM of 512 KB, which stays until it is written again. A machine state does not hold it.
void writeHostSamples(std::uint32_t address, std::span<const std::uint8_t> samples);
// Whether the next start address the guest writes to these voices (a bit each) lies in the second sound RAM.
void startFromHostSamples(std::uint32_t voices, bool host);
// Lets a game that has run out of voices take a busy one without cutting its sound off: what `voice` plays now goes on
// to its end in one of eight voices beside the console's, as loud as it is, and `voice` is silent until its next start.
// False, with nothing moved, for noise and for a sample that loops, which only the game can stop.
bool keepPlaying(unsigned voice);
// Ends what was kept, for a game that silences everything.
void endKept();
// The SPU interrupt line into `core` (spu_device.cpp).
void raiseIrq(Core &core, bool asserted);

} // namespace psx::audio::spu
