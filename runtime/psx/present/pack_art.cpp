#include "pack_art.h"

#include "content_hash.h"
#include "pack_hash.h"

#include <lucent/log.h>

#include <algorithm>
#include <cstring>
#include <ranges>
#include <utility>

namespace psx::present {
namespace {

#if defined(__ANDROID__)
constexpr int kMaxScale = 4;
#else
constexpr int kMaxScale = 8;
#endif
// Pixels given to the graphics card in one frame, and pixels decoded ahead of it.
constexpr std::size_t kWriteBytesPerFrame = 32u << 20;
constexpr std::size_t kMostDoneBytes = 96u << 20;
// Frames a picture stays after its last draw, and frames before one that found no room is tried again.
constexpr std::uint64_t kKeepTicks = 4;
constexpr std::uint64_t kRetryTicks = 120;
constexpr std::size_t kMostKnown = 8192;
constexpr std::size_t kPalettes = 64;

std::span<const std::uint8_t> bytesOf(std::span<const std::uint16_t> halfwords) {
  return {reinterpret_cast<const std::uint8_t *>(halfwords.data()), halfwords.size_bytes()};
}

std::uint64_t hashOf(PackImage::Hash hash, std::span<const std::uint16_t> halfwords) {
  return hash == PackImage::Hash::Crc32 ? platform::crc32Of(bytesOf(halfwords)) : platform::xxh3Of(bytesOf(halfwords));
}

int perHalfword(int texMode) {
  return 1 << (2 - texMode);
}

gpu::RecordRect inTexels(const gpu::RecordRect &halfwords, int per) {
  return {halfwords.x0 * per, halfwords.y0, halfwords.x1 * per, halfwords.y1};
}

gpu::RecordRect common(const gpu::RecordRect &a, const gpu::RecordRect &b) {
  return {std::max(a.x0, b.x0), std::max(a.y0, b.y0), std::min(a.x1, b.x1), std::min(a.y1, b.y1)};
}

bool empty(const gpu::RecordRect &rect) {
  return rect.x0 >= rect.x1 || rect.y0 >= rect.y1;
}

// A polygon's corner may name the texel past the last one it draws, which the shader clamps into the art.
bool holds(const gpu::RecordRect &art, const gpu::RecordRect &texels) {
  return texels.x0 >= art.x0 && texels.y0 >= art.y0 && texels.x1 <= art.x1 + 1 && texels.y1 <= art.y1 + 1;
}

// `image` at `width` x `height`: the nearest pixel, and going down the mean colour of the pixels that are there.
PackPixels resized(const PackPixels &image, int width, int height) {
  PackPixels out{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * height * 4u)};
  const auto edge = [](int at, int from, int to) {
    return static_cast<int>(static_cast<std::int64_t>(at) * from / to);
  };
  for (int y = 0; y < height; ++y) {
    const int y0 = edge(y, image.height, height);
    const int y1 = std::max(y0 + 1, edge(y + 1, image.height, height));
    for (int x = 0; x < width; ++x) {
      const int x0 = edge(x, image.width, width);
      const int x1 = std::max(x0 + 1, edge(x + 1, image.width, width));
      const auto pixel = [&image](int px, int py) {
        return image.rgba.data() + ((static_cast<std::size_t>(py) * image.width + px) * 4u);
      };
      const std::uint8_t alpha = pixel((x0 + x1) / 2, (y0 + y1) / 2)[3];
      std::array<unsigned, 3> sum{};
      unsigned count = 0;
      for (int py = y0; py < y1; ++py) {
        for (int px = x0; px < x1; ++px) {
          const std::uint8_t *from = pixel(px, py);
          if (from[3] == alpha) {
            sum[0] += from[0];
            sum[1] += from[1];
            sum[2] += from[2];
            ++count;
          }
        }
      }
      std::uint8_t *to = out.rgba.data() + ((static_cast<std::size_t>(y) * width + x) * 4u);
      for (std::size_t channel = 0; channel < 3; ++channel) {
        to[channel] = static_cast<std::uint8_t>(sum.at(channel) / std::max(count, 1u));
      }
      to[3] = alpha;
    }
  }
  return out;
}

} // namespace

PackArt::~PackArt() {
  {
    const std::scoped_lock lock(mutex_);
    stopping_ = true;
  }
  wake_.notify_all();
  for (std::thread &thread : threads_) {
    thread.join();
  }
}

void PackArt::forget() {
  ++uses_;
  pictures_.clear();
  wanted_.clear();
  {
    const std::scoped_lock lock(mutex_);
    jobs_.clear();
    done_.clear();
    doneBytes_ = 0;
  }
  wake_.notify_all();
}

void PackArt::use(std::shared_ptr<const PackSource> source) {
  for (const auto &[key, picture] : pictures_) {
    if (picture.state == Picture::State::Ready) {
      space_.give(picture.atlas);
    }
  }
  forget();
  known_.clear();
  for (auto &byTexels : byTexels_) {
    byTexels.clear();
  }
  source_ = std::move(source);
  counts_ = {};
  matched_.clear();
  if (!source_) {
    return;
  }
  const std::span<const PackImage> images = source_->images();
  counts_.images = images.size();
  matched_.resize(images.size());
  for (std::size_t i = 0; i < images.size(); ++i) {
    byTexels_.at(static_cast<std::size_t>(images[i].hash))[images[i].texels].push_back(static_cast<std::uint32_t>(i));
  }
  if (threads_.empty()) {
    const unsigned count = std::thread::hardware_concurrency() > 4 ? 2 : 1;
    for (unsigned i = 0; i < count; ++i) {
      threads_.emplace_back([this] {
        work();
      });
    }
  }
}

void PackArt::lost() {
  forget();
}

PackArt::Matches PackArt::match(std::uint64_t content, int width, int height, std::span<const std::uint16_t> pixels) {
  if (!source_ || pixels.empty()) {
    return nullptr;
  }
  if (const auto found = known_.find(content); found != known_.end()) {
    return found->second;
  }
  std::vector<Match> matches;
  for (const PackImage::Hash hash : {PackImage::Hash::Crc32, PackImage::Hash::Xxh3}) {
    const auto &byTexels = byTexels_.at(static_cast<std::size_t>(hash));
    const auto found = byTexels.empty() ? byTexels.end() : byTexels.find(hashOf(hash, pixels));
    if (found == byTexels.end()) {
      continue;
    }
    for (const std::uint32_t index : found->second) {
      const PackImage &image = source_->images()[index];
      if ((image.uploadWidth != 0 && image.uploadWidth != width) ||
          (image.uploadHeight != 0 && image.uploadHeight != height)) {
        continue;
      }
      auto match = std::ranges::find_if(matches, [&image](const Match &made) {
        return made.hash == image.hash && made.texMode == image.texMode && made.blends == image.blends &&
               made.paletteFirst == image.paletteFirst && made.paletteLast == image.paletteLast &&
               made.part == image.part;
      });
      if (match == matches.end()) {
        matches.push_back({.hash = image.hash,
                           .texMode = image.texMode,
                           .blends = image.blends,
                           .paletteFirst = image.paletteFirst,
                           .paletteLast = image.paletteLast,
                           .part = image.part,
                           .candidates = {}});
        match = std::prev(matches.end());
      }
      // The first pack with an image for a palette wins.
      match->candidates.push_back({image.palette, index});
    }
  }
  if (known_.size() >= kMostKnown) {
    known_.clear();
  }
  Matches made = matches.empty() ? nullptr : std::make_shared<const std::vector<Match>>(std::move(matches));
  known_.emplace(content, made);
  return made;
}

std::uint64_t PackArt::paletteHash(const Match &match, std::span<const std::uint16_t> clut) const {
  const std::size_t last = match.paletteLast < 0 ? clut.size() - 1 : static_cast<std::size_t>(match.paletteLast);
  const auto first = static_cast<std::size_t>(match.paletteFirst);
  if (clut.empty() || last >= clut.size() || first > last) {
    return 0;
  }
  const auto same = std::ranges::find_if(palettes_, [&clut](const Palette &palette) {
    return std::ranges::equal(palette.entries, clut);
  });
  if (same == palettes_.end()) {
    if (palettes_.size() >= kPalettes) {
      palettes_.pop_back();
    }
    palettes_.insert(palettes_.begin(), Palette{{clut.begin(), clut.end()}, {}});
  } else {
    std::rotate(palettes_.begin(), same, std::next(same));
  }
  Palette &palette = palettes_.front();
  const std::uint32_t key = (static_cast<std::uint32_t>(match.hash) << 16) | static_cast<std::uint32_t>(first << 8) |
                            static_cast<std::uint32_t>(last);
  for (const auto &[made, value] : palette.hashes) {
    if (made == key) {
      return value;
    }
  }
  const std::uint64_t value = hashOf(match.hash, clut.subspan(first, last - first + 1));
  palette.hashes.emplace_back(key, value);
  return value;
}

std::optional<std::uint32_t> PackArt::imageFor(const Match &match, const Wish &wish) const {
  const std::uint64_t palette = wish.texMode == 2 ? 0 : paletteHash(match, wish.clut);
  for (const Match::Candidate &candidate : match.candidates) {
    if (candidate.palette == palette) {
      matched_[candidate.image] = true;
      return candidate.image;
    }
  }
  return std::nullopt;
}

PackArt::Picture &
PackArt::picture(std::uint64_t key, const Wish &wish, const gpu::RecordRect &covers, std::vector<Piece> pieces) const {
  Picture &made = pictures_[key];
  const bool retry = made.state == Picture::State::NoRoom && made.used + kRetryTicks < tick_;
  if (made.pieces.empty() || retry) {
    made.state = Picture::State::Wanted;
    made.texMode = wish.texMode;
    made.width = covers.x1 - covers.x0;
    made.height = covers.y1 - covers.y0;
    made.pieces = std::move(pieces);
    wanted_.push_back(key);
  }
  if (made.state != Picture::State::NoRoom) {
    made.used = tick_;
  }
  return made;
}

std::optional<PackArt::Place> PackArt::find(std::span<const Landed> landed, const Wish &wish) const {
  const int per = perHalfword(wish.texMode);
  const auto placed = [](const Picture &picture, const gpu::RecordRect &covers) -> std::optional<Place> {
    if (picture.state != Picture::State::Ready) {
      return std::nullopt;
    }
    return Place{covers.x0, covers.y0, picture.width, picture.height, picture.scale, picture.atlas};
  };
  // An image made for draws that blend as this one does, then any.
  for (const bool strict : {true, false}) {
    std::vector<Piece> pieces;
    bool reached = false;
    for (const Landed &upload : landed) {
      const gpu::RecordRect there = common(inTexels(upload.shown, per), wish.page);
      if (upload.matches == nullptr || empty(there)) {
        continue;
      }
      std::vector<gpu::RecordRect> written;
      for (const gpu::RecordRect &part : upload.written) {
        written.push_back(inTexels(part, per));
      }
      const bool hidden = std::ranges::any_of(written, [&wish](const gpu::RecordRect &part) {
        return gpu::rectsOverlap(part, wish.texels);
      });
      for (const Match &match : *upload.matches) {
        if ((match.texMode && *match.texMode != wish.texMode) ||
            (strict && match.blends && *match.blends != wish.blends)) {
          continue;
        }
        const gpu::RecordRect whole = inTexels(upload.rect, per);
        const gpu::RecordRect art = empty(match.part) ? whole
                                                      : gpu::RecordRect{whole.x0 + match.part.x0,
                                                                        whole.y0 + match.part.y0,
                                                                        whole.x0 + match.part.x1,
                                                                        whole.y0 + match.part.y1};
        const gpu::RecordRect shown = common(art, there);
        if (empty(shown)) {
          continue;
        }
        const std::optional<std::uint32_t> image = imageFor(match, wish);
        if (!image) {
          continue;
        }
        // The first draw of a repeated tile may have read all but its first row or column, and the image was named for
        // that one: its own first ones stand for them.
        const int before = wish.repeats && !empty(match.part) ? 1 : 0;
        const gpu::RecordRect covers{art.x0 - before, art.y0 - before, art.x1, art.y1};
        if (!hidden && holds(covers, wish.texels) && holds(inTexels(upload.shown, per), common(art, wish.texels))) {
          const std::uint64_t key = (static_cast<std::uint64_t>(before) << 40) |
                                    (static_cast<std::uint64_t>(wish.texMode + 1) << 32) | *image;
          const gpu::RecordRect lies{before, before, covers.x1 - covers.x0, covers.y1 - covers.y0};
          return placed(picture(key, wish, covers, {Piece{*image, lies, {0, 0, lies.x1, lies.y1}}}), covers);
        }
        // Where it lies on the page, so the page's picture is the same wherever the page is.
        const auto onPage = [&wish](const gpu::RecordRect &rect) {
          return gpu::RecordRect{
              rect.x0 - wish.page.x0, rect.y0 - wish.page.y0, rect.x1 - wish.page.x0, rect.y1 - wish.page.y0};
        };
        for (const gpu::RecordRect &left : gpu::subtractRects(shown, written)) {
          reached = reached || gpu::rectsOverlap(left, wish.texels);
          pieces.push_back({*image, onPage(art), onPage(left)});
        }
      }
    }
    if (reached) {
      platform::ContentHash key;
      key.add({reinterpret_cast<const std::uint8_t *>(&wish.texMode), sizeof wish.texMode});
      for (const Piece &piece : pieces) {
        key.add({reinterpret_cast<const std::uint8_t *>(&piece), sizeof piece});
      }
      return placed(picture(key.value() | (1ull << 63), wish, wish.page, std::move(pieces)), wish.page);
    }
  }
  return std::nullopt;
}

std::optional<gpu::RecordRect> PackArt::takeRoom(int width, int height) {
  std::optional<gpu::RecordRect> room = space_.take(width, height, true);
  if (room) {
    return room;
  }
  std::vector<std::pair<std::uint64_t, std::uint64_t>> oldest; // last use, key
  for (const auto &[key, picture] : pictures_) {
    if (picture.state == Picture::State::Ready && picture.used + kKeepTicks < tick_) {
      oldest.emplace_back(picture.used, key);
    }
  }
  std::ranges::sort(oldest);
  for (const auto &[used, key] : oldest) {
    space_.give(pictures_.at(key).atlas);
    pictures_.erase(key);
    if ((room = space_.take(width, height, true))) {
      break;
    }
  }
  return room;
}

void PackArt::advance(std::vector<AtlasWrite> &writes) {
  if (!source_) {
    return;
  }
  ++tick_;
  std::size_t bytes = 0;
  while (bytes < kWriteBytesPerFrame) {
    Done done;
    {
      const std::scoped_lock lock(mutex_);
      if (done_.empty()) {
        break;
      }
      done = std::move(done_.front());
      done_.pop_front();
      doneBytes_ -= done.rgba.size();
    }
    const auto found = pictures_.find(done.key);
    if (done.use != uses_ || found == pictures_.end()) {
      continue;
    }
    if (done.scale == 0) {
      found->second.state = Picture::State::Failed;
      ++counts_.unreadable;
      continue;
    }
    const std::optional<gpu::RecordRect> room = takeRoom(done.width, done.height);
    // takeRoom() may have dropped others; this one is not Ready and stays.
    Picture &picture = pictures_.at(done.key);
    if (!room) {
      picture.state = Picture::State::NoRoom;
      picture.used = tick_;
      lucent::debug("textures", "no room for a {}x{} image", done.width, done.height);
      continue;
    }
    picture.state = Picture::State::Ready;
    picture.scale = done.scale;
    picture.atlas = *room;
    bytes += done.rgba.size();
    writes.push_back({*room, std::move(done.rgba)});
  }
  if (!wanted_.empty()) {
    const std::scoped_lock lock(mutex_);
    for (const std::uint64_t key : wanted_) {
      Picture &picture = pictures_.at(key);
      picture.state = Picture::State::Reading;
      jobs_.push_back({key, uses_, source_, picture.texMode, picture.width, picture.height, picture.pieces});
    }
    wanted_.clear();
  }
  wake_.notify_all();
  counts_.matched = static_cast<std::size_t>(std::ranges::count(matched_, true));
}

PackArt::Done PackArt::make(const Job &job) {
  struct Read {
    const Piece *piece;
    PackPixels pixels;
  };
  std::vector<Read> read;
  int scale = 0;
  for (const Piece &piece : job.pieces) {
    if (std::optional<PackPixels> pixels = job.source->read(piece.image); pixels && pixels->height > 0) {
      const int rows = piece.art.y1 - piece.art.y0;
      scale = std::max(scale, std::max(1, (pixels->height + (rows / 2)) / rows));
      read.push_back({&piece, std::move(*pixels)});
    }
  }
  if (read.empty()) {
    return {.key = job.key, .use = job.use, .rgba = {}};
  }
  scale = std::min(scale, kMaxScale);
  Done done{.key = job.key,
            .use = job.use,
            .scale = scale,
            .width = job.width * scale,
            .height = job.height * scale,
            .rgba = {}};
  // An earlier piece lies over a later one, as an earlier pack wins.
  for (Read &from : std::views::reverse(read)) {
    const gpu::RecordRect &art = from.piece->art;
    const int width = (art.x1 - art.x0) * scale;
    const int height = (art.y1 - art.y0) * scale;
    if (from.pixels.width != width || from.pixels.height != height) {
      from.pixels = resized(from.pixels, width, height);
    }
    if (job.pieces.size() == 1 && width == done.width && height == done.height) {
      done.rgba = std::move(from.pixels.rgba);
      return done;
    }
    if (done.rgba.empty()) {
      done.rgba.assign(static_cast<std::size_t>(done.width) * done.height * 4u, 0);
      for (std::size_t alpha = 3; alpha < done.rgba.size(); alpha += 4) {
        done.rgba[alpha] = PackSource::kGuest;
      }
    }
    const gpu::RecordRect &shown = from.piece->shown;
    const int before = std::max(0, art.x0 - shown.x0) * scale; // pixels of a row left of the image
    const auto rowBytes = (static_cast<std::size_t>(shown.x1 - shown.x0) * scale - before) * 4u;
    for (int row = shown.y0 * scale; row < shown.y1 * scale; ++row) {
      std::uint8_t *const to =
          done.rgba.data() +
          (static_cast<std::size_t>(row) * done.width + static_cast<std::size_t>(shown.x0) * scale) * 4u;
      const std::uint8_t *const at =
          from.pixels.rgba.data() + (static_cast<std::size_t>(std::max(0, row - (art.y0 * scale))) * width +
                                     static_cast<std::size_t>(std::max(0, shown.x0 - art.x0)) * scale) *
                                        4u;
      for (int column = 0; column < before; ++column) {
        std::memcpy(to + (static_cast<std::size_t>(column) * 4u), at, 4u);
      }
      std::memcpy(to + (static_cast<std::size_t>(before) * 4u), at, rowBytes);
    }
  }
  return done;
}

void PackArt::work() {
  while (true) {
    Job job;
    {
      std::unique_lock lock(mutex_);
      wake_.wait(lock, [this] {
        return stopping_ || (!jobs_.empty() && doneBytes_ < kMostDoneBytes);
      });
      if (stopping_) {
        return;
      }
      job = std::move(jobs_.front());
      jobs_.pop_front();
    }
    Done done = make(job);
    const std::scoped_lock lock(mutex_);
    doneBytes_ += done.rgba.size();
    done_.push_back(std::move(done));
  }
}

} // namespace psx::present
