// pack_art.h — PackArt: the images of the player's texture packs, found by the hash of what the game uploads and
// brought into the replacement atlas as they are first drawn (plan 0319).
//
// An upload is matched once, when it lands: its texels are hashed the way each pack's maker's emulator did, and the
// images made for it are remembered with it. A draw then only compares its palette. An image is read and decoded on a
// worker thread when a draw first wants it; until it lies in the atlas the game's own texels show. The atlas has a
// largest size, and an image not drawn lately leaves it for one that is.
#pragma once

#include "atlas_space.h"
#include "frame_record.h"
#include "record_geometry.h"

#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace psx::present {

// What an image stands for: an upload whose whole pixels hash to `texels`, seen through a palette.
struct PackImage {
  enum class Hash : std::uint8_t { Crc32, Xxh3 };
  Hash hash = Hash::Crc32;
  std::uint64_t texels = 0;
  std::uint64_t palette = 0;
  // 0 4-bit, 1 8-bit, 2 direct; none when only the image's size tells.
  std::optional<int> texMode;
  // Made for draws that blend, or for draws that do not; none for both.
  std::optional<bool> blends;
  // The upload's size in halfwords and rows, 0 for any.
  int uploadWidth = 0;
  int uploadHeight = 0;
  // The part of the upload the image shows, in texels; empty for the whole.
  gpu::RecordRect part;
  // The palette entries hashed; the mode's whole palette when `paletteLast` is below 0.
  int paletteFirst = 0;
  int paletteLast = -1;
};

struct PackPixels {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgba;
};

// The packs in use, first ones first: fixed once made, read from any thread.
class PackSource {
public:
  // An art pixel's alpha says what is there: nothing, the game's own texel, a texel that blends, one that blends where
  // the game's own does, a solid one. record.frag packTexel reads them.
  static constexpr std::uint8_t kClear = 0;
  static constexpr std::uint8_t kGuest = 64;
  static constexpr std::uint8_t kBlends = 170;
  static constexpr std::uint8_t kAsGuest = 220;
  static constexpr std::uint8_t kSolid = 255;

  virtual ~PackSource() = default;
  [[nodiscard]] virtual std::span<const PackImage> images() const = 0;
  // Image `image` decoded, its alpha one of the values above; none when it cannot be read.
  [[nodiscard]] virtual std::optional<PackPixels> read(std::size_t image) const = 0;
};

// A rectangle of the atlas and what goes into it.
struct AtlasWrite {
  gpu::RecordRect rect;
  std::vector<std::uint8_t> rgba;
};

class PackArt {
public:
  // The images made for one part of an upload, by their palettes' hash over the same entries.
  struct Match {
    struct Candidate {
      std::uint64_t palette = 0;
      std::uint32_t image = 0;
    };
    PackImage::Hash hash = PackImage::Hash::Crc32;
    std::optional<int> texMode;
    std::optional<bool> blends;
    int paletteFirst = 0;
    int paletteLast = -1;
    gpu::RecordRect part; // PackImage::part
    std::vector<Candidate> candidates;
  };
  using Matches = std::shared_ptr<const std::vector<Match>>;
  // A live upload as find() reads it.
  struct Landed {
    gpu::RecordRect rect;  // the whole upload, in halfwords
    gpu::RecordRect shown; // the part of it that is there: all, or what a copy inside VRAM took
    std::span<const gpu::RecordRect> written;
    const std::vector<Match> *matches = nullptr;
  };
  struct Wish {
    gpu::RecordRect page;   // the texture page, in texels across VRAM
    gpu::RecordRect texels; // what the draw reads, likewise
    int texMode = 0;
    bool blends = false;
    bool repeats = false; // through a texture window
    std::span<const std::uint16_t> clut;
  };
  struct Place {
    int texelX = 0;
    int texelY = 0;
    int width = 0;
    int height = 0;
    int scale = 1;
    gpu::RecordRect atlas;
  };
  struct Counts {
    std::size_t images = 0;  // in the packs
    std::size_t matched = 0; // of them, wanted by a draw so far
    std::size_t unreadable = 0;
  };

  explicit PackArt(AtlasSpace &space) : space_(space) {}
  ~PackArt();
  PackArt(const PackArt &) = delete;
  PackArt &operator=(const PackArt &) = delete;

  // Uses `source`, or nothing; what the last one brought into the atlas leaves it.
  void use(std::shared_ptr<const PackSource> source);
  [[nodiscard]] bool used() const {
    return source_ != nullptr;
  }
  // The images made for an upload of `pixels`, whose content is `content`; null when there are none.
  [[nodiscard]] Matches match(std::uint64_t content, int width, int height, std::span<const std::uint16_t> pixels);
  // Once a sealed frame, while no present is planned: asks for what draws wanted and places what is ready. The writes
  // go to `writes`.
  void advance(std::vector<AtlasWrite> &writes);
  // The atlas texture was lost: every image is read again when wanted.
  void lost();
  // The image to draw `wish` with; none while there is none ready.
  [[nodiscard]] std::optional<Place> find(std::span<const Landed> landed, const Wish &wish) const;
  // As of the last advance().
  [[nodiscard]] const Counts &counts() const {
    return counts_;
  }

private:
  // An image, or the page put together from several, in texels of `texMode`.
  struct Piece {
    std::uint32_t image = 0;
    gpu::RecordRect art;   // where the whole image lies
    gpu::RecordRect shown; // the part of it that shows; before the image its first row and column repeat
  };
  struct Picture {
    enum class State : std::uint8_t { Wanted, Reading, Ready, NoRoom, Failed };
    State state = State::Wanted;
    int texMode = 0;
    int width = 0;
    int height = 0;
    int scale = 1;
    std::vector<Piece> pieces;
    gpu::RecordRect atlas;
    std::uint64_t used = 0; // the tick a draw last asked for it, or found no room at
  };
  struct Job {
    std::uint64_t key = 0;
    std::uint64_t use = 0; // uses_ when it was asked for
    std::shared_ptr<const PackSource> source;
    int texMode = 0;
    int width = 0;
    int height = 0;
    std::vector<Piece> pieces;
  };
  struct Done {
    std::uint64_t key = 0;
    std::uint64_t use = 0;
    int scale = 0; // 0: nothing could be read
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
  };
  // A CLUT and its hashes, so a draw through the palette of the draw before it hashes nothing.
  struct Palette {
    std::vector<std::uint16_t> entries;
    std::vector<std::pair<std::uint32_t, std::uint64_t>> hashes; // hash kind, first and last entry; and the hash
  };

  static Done make(const Job &job);
  void work();
  void forget();
  [[nodiscard]] std::uint64_t paletteHash(const Match &match, std::span<const std::uint16_t> clut) const;
  [[nodiscard]] std::optional<std::uint32_t> imageFor(const Match &match, const Wish &wish) const;
  // The picture `key`, made of `pieces` when it is new.
  Picture &picture(std::uint64_t key, const Wish &wish, const gpu::RecordRect &covers, std::vector<Piece> pieces) const;
  std::optional<gpu::RecordRect> takeRoom(int width, int height);

  AtlasSpace &space_;
  std::shared_ptr<const PackSource> source_;
  std::array<std::unordered_map<std::uint64_t, std::vector<std::uint32_t>>, 2> byTexels_; // by PackImage::Hash
  std::unordered_map<std::uint64_t, Matches> known_;                                      // by an upload's content
  std::uint64_t tick_ = 0;
  std::uint64_t uses_ = 0; // counts use() and lost(), so what was asked for before them is told apart
  Counts counts_;
  // What draws ask for is noted by the planner, which runs alone while the frame that owns this waits.
  mutable std::unordered_map<std::uint64_t, Picture> pictures_;
  mutable std::vector<std::uint64_t> wanted_;
  mutable std::vector<bool> matched_;
  mutable std::vector<Palette> palettes_;

  mutable std::mutex mutex_;
  std::condition_variable wake_;
  std::deque<Job> jobs_;
  std::deque<Done> done_;
  std::size_t doneBytes_ = 0;
  bool stopping_ = false;
  std::vector<std::thread> threads_;
};

} // namespace psx::present
