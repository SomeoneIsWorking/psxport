// class Fmv: the native .STR movie player, one per Game. STR demux, BS decode and MDEC (fmv_decode) present
// each frame on its sector-clock due field; the interleaved XA audio plays through its own host stream at the XA
// rate, which is that clock (movie_clock.h). begin() then one step() per host turn, each presenting at most one
// frame, so the frame loop, the control channel and a Start skip all run between frames.
#pragma once
#include "cd_position.h"
#include "fmv_decode.h"
#include "host_audio_output.h"
#include "host_clock.h"
#include "movie_clock.h"
#include "pixel_size.h"
#include "xa_adpcm.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
class Core;
class Game;

namespace psx::movie {

// Where a movie's raw 2352-byte sectors come from: the disc, in the product.
class SectorSource {
public:
  virtual ~SectorSource() = default;
  virtual bool readRaw(std::uint32_t lba, std::uint8_t *out) = 0;
};

} // namespace psx::movie

class Fmv {
public:
  Game *game = nullptr;

  // Open the movie at `lba` for `size_bytes` and arm playback. False leaves the player finished, and the
  // caller answers as the retail player would for a movie that never played.
  bool begin(uint32_t lba, uint32_t size_bytes);
  // The same, reading `source`, which must outlive the movie.
  bool begin(psx::movie::SectorSource &source, uint32_t lba, uint32_t size_bytes);
  // End the movie when frame `frame` has been read, without showing it or the audio after it: a player
  // that stops at a frame count short of the stream's end. 0, the default from begin(), plays to the end.
  void endAtFrame(int frame);
  // Decode and present at most one frame. Ends the movie at end of stream or on a Start press.
  void step();
  // End the movie at its next step as a held Start would, so its caller leaves the way a skip does.
  void requestSkip() {
    skip_requested_ = active_;
  }
  // Drop the movie and the fields it owes: a machine state replaces the guest call that was playing it.
  void abandon();
  // Display fields the last step() covered: the shown frame's hold, or the wait to the movie's end. A frame
  // driver delivers them to the guest's field clock while presenting() so guest time follows the movie.
  int stepFields() const {
    return step_fields_;
  }
  // The fields every step() since the last take covered, nullopt when no movie began or stepped since: a frame
  // driver that delivers a turn's fields at the top of the next turn takes them there, the movie's opening turn
  // (0 fields) and the turn after its end (the wait to the end) included.
  std::optional<int> takeStepFields() {
    return std::exchange(owed_fields_, std::nullopt);
  }
  bool finished() const {
    return finished_;
  }
  // Between begin() and the movie's end the movie presents its own frames.
  bool presenting() const {
    return active_;
  }
  bool skipped() const {
    return skipped_;
  }
  int framesPlayed() const {
    return frames_;
  }

  // Resolve `path` on the disc and open it; the caller then drives step().
  bool beginPath(const char *path);
  // Resolve and play to the end, blocking the turn (a boot movie). Returns frames played, -1 when unresolved.
  int play(const char *path);

private:
  void audioOpen(int freq);
  // Pumps host input and steps until the movie ends.
  int playToEnd();
  // Learn the stream's sector clock and frame slot from its leading sectors.
  void learnLayout();
  // Wait until `dueMs` after the movie began, feeding audio meanwhile; returns 1 if Start is held (skip).
  int pace(double dueMs);
  double elapsedMs() const;
  // When the next XA sector is queued; nullopt when none is left. Loads it into audio_raw_.
  std::optional<double> nextAudioQueueMs();
  // Queue every XA sector whose queue time is at or before `nowMs`.
  void feedAudio(double nowMs);
  // How far the audio device's position trails the movie clock, in ms; nullopt without audio.
  std::optional<double> audioLagMs() const;
  void buildFrame(psx::present::PixelSize size);
  // Show the built frame due `dueMs` after the movie began, the previous one having been held for `heldFields`.
  void showFrame(double dueMs, int heldFields);
  void ensureScratch();
  // The ordinary end (stream exhausted, or the dev cap) and the Start skip; both idempotent.
  void endAtEndOfStream();
  // Wait for `endMs` after the movie began, then end it.
  void endAt(double endMs);
  void endWithSkip();
  // A step covered `fields`: they are the step's and are owed to the frame driver.
  void cover(int fields);

  psx::audio::HostAudioOutput::Stream audio_;
  psx::movie::FrameAssembler assembler_;
  psx::movie::FrameDecoder decoder_;
  std::vector<uint16_t> codes_;
  std::vector<uint8_t> rgba_; // the decoded frame, VRAM-sized
  std::array<int16_t, std::size_t{psx::audio::kXaMaxSectorFrames} * 2> xa_pcm_{};

  std::unique_ptr<psx::movie::SectorSource> disc_source_;
  psx::movie::SectorSource *source_ = nullptr;
  // Audio reads ahead of video on its own cursor; audio_raw_ holds the XA sector at audio_sector_.
  uint32_t audio_sector_ = 0;
  bool audio_loaded_ = false;
  std::vector<uint8_t> audio_raw_ = std::vector<uint8_t>(psx::cd::kRawSectorBytes);
  uint32_t base_lba_ = 0;
  uint32_t sector_count_ = 0;
  uint32_t sector_ = 0;
  long media_frames_ = 0; // audio sample-pairs queued: the media clock
  int xa_freq_ = psx::audio::kXaDefaultRateHz;
  int16_t xa_hist_[2][2] = {{0, 0}, {0, 0}};
  psx::movie::MovieClock clock_;
  psx::movie::MovieFieldGrid grid_{1.0}; // replaced at begin() with the display's field period
  psx::platform::HostClock::time_point origin_{};
  // Audio lag over the movie: a drift shows as last moving away from first.
  struct AudioLag {
    double first = 0.0;
    double last = 0.0;
    double min = 0.0;
    double max = 0.0;
    int samples = 0;
    void add(double lagMs);
  } audio_lag_;
  std::uint64_t intervals_at_begin_ = 0;
  std::uint64_t missed_at_begin_ = 0;
  int max_frames_ = 0; // PSXPORT_FMV_MAXFRAMES; 0 plays the whole movie
  bool uncapped_ = false;
  bool finished_ = true;
  bool active_ = false;
  bool skipped_ = false;
  bool skip_requested_ = false;
  int frames_ = 0;
  int end_frame_ = 0;
  int step_fields_ = 0;
  std::optional<int> owed_fields_;
  int movie_fields_ = 0;             // fields the movie's steps covered, for the done line
  std::uint64_t begin_field_ = 0;    // the guest's display field at begin()
  bool start_held_at_begin_ = false; // a Start down when the movie opened needs a release first
};
