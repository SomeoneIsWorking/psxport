// voice_clips.h — VoiceClips: sounds of mods in place of the clips the game streams from its disc: speech, and music
// kept as CD-XA (plan 0329).
//
// A clip is known by the CRC-32 of its first three sectors that hold sound, as the player's own disc has them, so its
// name is the same wherever a disc keeps it. A mod's `voices/<name>....wav` plays from the clip's beginning for as long
// as the clip does. While the mods folder has a folder `heard`, each clip that starts is written there under its name.
#pragma once

#include "xa_state.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class Game;

namespace psx::mods {

class VoiceClips final : public psx::audio::XaReplacement {
public:
  static constexpr std::string_view kHeard = "heard";

  explicit VoiceClips(Game &game) : game_(game) {}

  std::optional<psx::audio::XaFormat> replace(const std::uint8_t *raw,
                                              std::uint32_t lba,
                                              const psx::audio::XaSpan &span,
                                              psx::audio::XaFormat format,
                                              std::int16_t *out) override;
  // The mods that count changed; a clip that plays follows.
  void renew();

private:
  using Sound = std::vector<std::int16_t>; // stereo pairs at kXaDefaultRateHz
  struct Clip {
    bool known = false;
    std::uint8_t file = 0;
    std::uint8_t channel = 0;
    psx::audio::XaSpan span;
    std::uint32_t first = 0; // its first sector of sound data, and the last one played
    std::uint32_t last = 0;
    std::shared_ptr<const Sound> sound;
  };

  // `clip`'s sectors from `lba` on, to its end where that is known, as long as `use` answers true.
  template <class Use> void eachSector(const Clip &clip, std::uint32_t lba, Use use) const;
  [[nodiscard]] std::string nameOf(const Clip &clip) const;
  std::shared_ptr<const Sound> soundOf(const std::string &name);
  void write(const Clip &clip, const std::string &name) const;
  void begin(Clip clip);

  Game &game_;
  Clip clip_;
  std::map<std::string, std::shared_ptr<const Sound>, std::less<>> sounds_;
};

} // namespace psx::mods
