#include "voice_clips.h"

#include "cd_position.h"
#include "game.h"
#include "pack_hash.h"
#include "path_text.h"
#include "wav_writer.h"

#include <SDL3/SDL.h>
#include <lucent/log.h>
#include <lucent/text.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <utility>

namespace psx::mods {
namespace {

using psx::audio::kXaDefaultRateHz;

// The drive reads XA at twice the speed of an audio CD.
constexpr std::uint32_t kSectorsPerSecond = 150;
constexpr std::uint32_t kFramesPerSector = kXaDefaultRateHz / kSectorsPerSecond;
static_assert(kXaDefaultRateHz % kSectorsPerSecond == 0);
constexpr std::size_t kNamedBy = 3;
// Sectors of other channels between two of one: 31 in the closest packing.
constexpr std::uint32_t kGap = 64;
// Ten minutes: longer is no clip.
constexpr std::uint32_t kLongest = 10 * 60 * kSectorsPerSecond;

constexpr std::size_t kSound = 24; // in a raw sector: 18 groups of 16 bytes of settings and 112 of sound
constexpr std::size_t kGroups = 18;
constexpr std::size_t kGroupBytes = 128;
constexpr std::size_t kGroupSettings = 16;

bool silent(const std::uint8_t *raw) {
  for (std::size_t group = 0; group < kGroups; ++group) {
    const std::uint8_t *at = raw + kSound + group * kGroupBytes;
    if (std::any_of(at + kGroupSettings, at + kGroupBytes, [](std::uint8_t byte) {
          return byte != 0;
        })) {
      return false;
    }
  }
  return true;
}

} // namespace

template <class Use> void VoiceClips::eachSector(const Clip &clip, std::uint32_t lba, Use use) const {
  // By the player's own disc, whatever a mod's disc changes make of it.
  const psx::cd::Disc::Original plain(game_.disc);
  std::array<std::uint8_t, psx::cd::kRawSectorBytes> raw{};
  std::uint32_t last = lba;
  const std::uint32_t end = clip.span.end != 0 ? clip.span.end : lba + kLongest;
  for (; lba <= end && lba - last <= kGap; ++lba) {
    if (!game_.disc.readRaw(lba, raw.data(), static_cast<std::uint32_t>(raw.size())) || !psx::cd::isMode2(raw.data())) {
      return;
    }
    const psx::cd::SectorSubheader header = psx::cd::sectorSubheader(raw.data());
    if (!header.audio() || header.file != clip.file || header.channel != clip.channel) {
      continue;
    }
    last = lba;
    if (!use(raw.data()) || (clip.span.end == 0 && header.endOfFile())) {
      return;
    }
  }
}

std::string VoiceClips::nameOf(const Clip &clip) const {
  std::vector<std::uint8_t> sound;
  std::size_t sectors = 0;
  eachSector(clip, clip.first, [&](const std::uint8_t *raw) {
    if (!silent(raw)) {
      sound.insert(sound.end(), raw + kSound, raw + kSound + kGroups * kGroupBytes);
      ++sectors;
    }
    return sectors < kNamedBy;
  });
  return sound.empty() ? std::string() : lucent::format("{:08x}", platform::crc32Of(sound));
}

std::shared_ptr<const VoiceClips::Sound> VoiceClips::soundOf(const std::string &name) {
  if (const auto known = sounds_.find(name); known != sounds_.end()) {
    return known->second;
  }
  std::shared_ptr<const Sound> &sound = sounds_[name];
  const std::optional<std::vector<std::uint8_t>> file = game_.playerMods.voice(name);
  if (!file) {
    return sound;
  }
  SDL_AudioSpec spec{};
  Uint8 *read = nullptr;
  Uint32 readBytes = 0;
  if (!SDL_LoadWAV_IO(SDL_IOFromConstMem(file->data(), file->size()), true, &spec, &read, &readBytes)) {
    lucent::warn("mods", "the voice {} is not a .wav that can be used: {}", name, SDL_GetError());
    return sound;
  }
  const SDL_AudioSpec wanted{.format = SDL_AUDIO_S16, .channels = 2, .freq = kXaDefaultRateHz};
  Uint8 *made = nullptr;
  int madeBytes = 0;
  if (SDL_ConvertAudioSamples(&spec, read, static_cast<int>(readBytes), &wanted, &made, &madeBytes)) {
    auto samples = std::make_shared<Sound>(static_cast<std::size_t>(madeBytes) / sizeof(std::int16_t) / 2 * 2);
    std::memcpy(samples->data(), made, samples->size() * sizeof(std::int16_t));
    sound = std::move(samples);
  } else {
    lucent::warn("mods", "the voice {} cannot be converted: {}", name, SDL_GetError());
  }
  SDL_free(made);
  SDL_free(read);
  return sound;
}

void VoiceClips::write(const Clip &clip, const std::string &name) const {
  const std::optional<std::filesystem::path> in = game_.playerMods.folder();
  std::error_code failed;
  if (!in || !std::filesystem::is_directory(*in / kHeard, failed)) {
    return;
  }
  const std::filesystem::path path = *in / kHeard / (name + ".wav");
  if (std::filesystem::exists(path, failed)) {
    return;
  }
  std::unique_ptr<psx::audio::WavWriter> file;
  std::array<std::int16_t, std::size_t{psx::audio::kXaMaxSectorFrames} * 2> pcm{};
  std::int16_t history[2][2] = {};
  eachSector(clip, clip.first, [&](const std::uint8_t *raw) {
    const psx::audio::XaFormat format = psx::audio::decodeXaSector(raw, pcm.data(), history);
    if (!file) {
      file = std::make_unique<psx::audio::WavWriter>(platform::pathText(path), static_cast<std::uint32_t>(format.rate));
    }
    file->append(pcm.data(), static_cast<std::uint32_t>(format.frames));
    return file->isOpen();
  });
  lucent::info("mods", "wrote the clip {}", platform::pathText(path));
}

void VoiceClips::begin(Clip clip) {
  clip_ = std::move(clip);
  const std::optional<std::filesystem::path> in = game_.playerMods.folder();
  std::error_code failed;
  const bool writes = in && std::filesystem::is_directory(*in / kHeard, failed);
  if (!writes && !game_.playerMods.hasVoices()) {
    return;
  }
  const std::string name = nameOf(clip_);
  if (name.empty()) {
    return;
  }
  clip_.sound = soundOf(name);
  lucent::debug("voices", "clip {} at sector {}: {}", name, clip_.first, clip_.sound ? "a mod's" : "the disc's");
  if (writes) {
    write(clip_, name);
  }
}

std::optional<psx::audio::XaFormat> VoiceClips::replace(const std::uint8_t *raw,
                                                        std::uint32_t lba,
                                                        const psx::audio::XaSpan &span,
                                                        psx::audio::XaFormat format,
                                                        std::int16_t *out) {
  const psx::cd::SectorSubheader header = psx::cd::sectorSubheader(raw);
  const bool goesOn = clip_.known && clip_.file == header.file && clip_.channel == header.channel &&
                      clip_.span == span && (span.end != 0 || (lba > clip_.last && lba - clip_.last <= kGap));
  if (!goesOn) {
    begin({.known = true,
           .file = header.file,
           .channel = header.channel,
           .span = span,
           .first = span.end != 0 ? span.begin : lba,
           .last = lba,
           .sound = nullptr});
  }
  clip_.last = lba;
  if (!clip_.sound) {
    return std::nullopt;
  }
  const auto frames =
      static_cast<std::size_t>(format.frames) * kXaDefaultRateHz / static_cast<std::size_t>(format.rate);
  const std::size_t from = std::size_t{lba - clip_.first} * kFramesPerSector * 2;
  const Sound &sound = *clip_.sound;
  const std::size_t have = from < sound.size() ? std::min(frames * 2, sound.size() - from) : 0;
  std::copy_n(sound.data() + (have != 0 ? from : 0), have, out);
  std::fill(out + have, out + frames * 2, std::int16_t{0});
  return psx::audio::XaFormat{.rate = kXaDefaultRateHz, .frames = static_cast<int>(frames)};
}

void VoiceClips::renew() {
  sounds_.clear();
  clip_ = {};
}

} // namespace psx::mods
