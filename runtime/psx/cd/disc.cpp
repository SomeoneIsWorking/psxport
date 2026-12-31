// disc.cpp — the title's disc image read by LBA: 2048-byte user data and raw sectors for the
// CD controller, the stock libcd reads and a title's own CD overrides.
#include "disc.h"
#include "cd_position.h"
#include "config.h"
#include "host_clock.h"
#include <lucent/log.h>
#include <string.h>

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace psx::cd {

void Disc::close() {
  image_.reset();
  memset(tracks, 0, sizeof tracks);
  track_count = 0;
}

namespace {

uint32_t readLe32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// An ISO9660 record name (length `nlen`, no NUL) against path component `want`; case and ";version" ignored.
bool isoNameEquals(const uint8_t *name, int nlen, const char *want) {
  int i = 0;
  for (; i < nlen; i++) {
    char nc = (char)name[i];
    char wc = want[i];
    if (nc == ';') {
      break;
    }
    if (wc == ';' || wc == 0) {
      return false;
    }
    char a = (nc >= 'a' && nc <= 'z') ? (char)(nc - 32) : nc;
    char b = (wc >= 'a' && wc <= 'z') ? (char)(wc - 32) : wc;
    if (a != b) {
      return false;
    }
  }
  return want[i] == 0 || want[i] == ';';
}

} // namespace

// The game's key then PSXPORT_DISC, from the environment then ./.env; then the first-run choice; then a drop-in.
bool Disc::open() {
  if (image_) {
    return true;
  }
  std::string path = psx::config::launch_setting({env_key, "PSXPORT_DISC"});
  if (path.empty() && saved_path[0] != '\0') {
    path = saved_path;
  }
  if (path.empty()) {
    char buf[512];
    if (findDropinImage(buf, sizeof buf)) {
      path = buf;
    }
  }
  if (path.empty()) {
    lucent::warn("disc",
                 "no disc image: tried {}PSXPORT_DISC (env and ./.env), the first-run choice and a "
                 "*.chd, *.cue or *.bin drop-in in the working directory. The CD model will run with NO MEDIA.",
                 env_key ? std::string(env_key) + ", " : std::string());
    return false;
  }
  return openImage(path);
}

bool Disc::openImage(const std::filesystem::path &path) {
  const uint64_t started = psx::platform::hostNowNs();
  close();
  std::string error;
  std::unique_ptr<DiscImage> opened = openDiscImage(path, error);
  if (!opened) {
    refusal_ = std::move(error);
    lucent::error("disc", "cannot open {}: {}", path.string(), refusal_);
    return false;
  }
  refusal_.clear();
  opened_ = path;
  image_ = layer_ ? layer_(std::move(opened)) : std::move(opened);
  track_count = static_cast<uint8_t>(image_->tracks().size());
  std::copy(image_->tracks().begin(), image_->tracks().end(), tracks);
  lucent::info("disc",
               "opened {} ({}) in {} us",
               path.string(),
               image_->summary(),
               (psx::platform::hostNowNs() - started) / 1000);
  return true;
}

void Disc::setLayer(Layer layer) {
  layer_ = std::move(layer);
  if (image_) {
    openImage(std::filesystem::path(opened_));
  }
}

bool Disc::subqPosition(uint32_t lba, uint8_t out[8]) {
  if (!out || (track_count == 0 && !open())) {
    return false;
  }

  const int64_t position = lba;
  const DiscTrackInfo *track = &tracks[0];
  for (uint8_t index = 0; index < track_count; ++index) {
    const DiscTrackInfo &candidate = tracks[index];
    const int64_t begin = static_cast<int64_t>(candidate.lba) - candidate.pregap_dv - candidate.pregap;
    const int64_t end = static_cast<int64_t>(candidate.lba) + candidate.sectors + candidate.postgap;
    if (position >= begin && position < end) {
      track = &candidate;
      break;
    }
  }

  const uint32_t relative =
      static_cast<uint32_t>(position >= track->lba ? position - track->lba : track->lba - position);
  const std::array<uint8_t, 3> trackMsf = sectorsToMsf(relative);
  const std::array<uint8_t, 3> absoluteMsf = lbaToMsf(static_cast<int>(lba));
  out[0] = toBcd(track->number);
  out[1] = toBcd(position < track->lba ? 0u : 1u);
  std::copy(trackMsf.begin(), trackMsf.end(), out + 2);
  std::copy(absoluteMsf.begin(), absoluteMsf.end(), out + 5);
  return true;
}

void Disc::readReport(const char *when) const {
  if (image_) {
    image_->readReport(when);
  }
}

uint32_t Disc::sectorCount() const {
  return image_ ? shown().sectorCount() : 0u;
}

bool Disc::readSector(uint32_t lba, uint8_t *out) {
  if (!image_ && !open()) {
    return false;
  }
  if (lba >= shown().sectorCount()) {
    lucent::info("disc", "LBA {} out of range", lba);
    return false;
  }
  const uint8_t *raw = shown().sector(lba, "sector");
  if (!raw) {
    return false;
  }
  // Mode-2 sectors carry an 8-byte subheader before user data.
  const uint32_t data_off = isMode2(raw) ? 24 : 16;
  memcpy(out, raw + data_off, kDataSectorBytes);
  return true;
}

// The raw sector keeps the Mode2 subheader (raw[16..23]) that tells XA audio from MDEC video.
bool Disc::readRaw(uint32_t lba, uint8_t *out, uint32_t n) {
  if (!image_ && !open()) {
    return false;
  }
  const uint8_t *raw = shown().sector(lba, "raw");
  if (!raw) {
    return false;
  }
  memcpy(out, raw, std::min(n, kRawSectorBytes));
  return true;
}

// Walks the directory tree from the Primary Volume Descriptor; the native CdSearchFile.
std::optional<DiscFile> Disc::findFile(const char *path, DiscRecord *record) {
  if (!image_ && !open()) {
    return std::nullopt;
  }
  uint8_t sec[kDataSectorBytes];
  // Primary Volume Descriptor at sector 16; its root directory record sits at offset 156 (34 bytes).
  if (!readSector(16, sec)) {
    return std::nullopt;
  }
  if (sec[0] != 1) {
    return std::nullopt;
  }
  uint32_t dir_lba = readLe32(sec + 156 + 2);
  uint32_t dir_size = readLe32(sec + 156 + 10);

  const char *p = path;
  while (*p == '\\' || *p == '/') {
    p++;
  }
  while (*p) {
    char comp[64];
    int cn = 0;
    while (*p && *p != '\\' && *p != '/' && cn < (int)sizeof(comp) - 1) {
      comp[cn++] = *p++;
    }
    comp[cn] = 0;
    while (*p == '\\' || *p == '/') {
      p++;
    }
    const bool is_last = (*p == 0);

    // Records never cross a 2048-byte sector boundary.
    uint32_t nsec = (dir_size + kDataSectorBytes - 1u) / kDataSectorBytes;
    bool found = false;
    for (uint32_t s = 0; s < nsec && !found; s++) {
      if (!readSector(dir_lba + s, sec)) {
        return std::nullopt;
      }
      uint32_t o = 0;
      while (o < kDataSectorBytes) {
        uint32_t rlen = sec[o];
        if (rlen == 0 || o + rlen > kDataSectorBytes) {
          break;
        }
        int nlen = sec[o + 32];
        if (isoNameEquals(sec + o + 33, nlen, comp)) {
          uint32_t e_lba = readLe32(sec + o + 2);
          uint32_t e_size = readLe32(sec + o + 10);
          if (is_last) {
            if (record != nullptr) {
              *record = {dir_lba + s, o};
            }
            return DiscFile{e_lba, e_size};
          }
          dir_lba = e_lba;
          dir_size = e_size;
          found = true;
          break;
        }
        o += rlen;
      }
    }
    if (!found) {
      return std::nullopt;
    }
  }
  return std::nullopt; // path ended on a directory, not a file
}

std::vector<std::pair<std::string, DiscFile>> Disc::listFiles() {
  std::vector<std::pair<std::string, DiscFile>> files;
  uint8_t sec[kDataSectorBytes];
  if ((!image_ && !open()) || !readSector(16, sec) || sec[0] != 1) {
    return files;
  }
  constexpr std::size_t kMostFolders = 4096; // a damaged disc's folders may name one another
  std::vector<std::pair<std::string, DiscFile>> folders{{"", {readLe32(sec + 156 + 2), readLe32(sec + 156 + 10)}}};
  for (std::size_t i = 0; i < folders.size() && i < kMostFolders; i++) {
    const auto [path, folder] = folders[i];
    for (uint32_t s = 0; s < (folder.size + kDataSectorBytes - 1u) / kDataSectorBytes; s++) {
      if (!readSector(folder.lba + s, sec)) {
        break;
      }
      for (uint32_t o = 0; o + 33 < kDataSectorBytes && sec[o] != 0; o += sec[o]) {
        const uint32_t length = std::min<uint32_t>(sec[o + 32], kDataSectorBytes - o - 33);
        const std::string name(reinterpret_cast<const char *>(sec + o + 33), length);
        if (length == 1 && (name[0] == '\0' || name[0] == '\1')) {
          continue; // the folder itself and the one above
        }
        const DiscFile entry{readLe32(sec + o + 2), readLe32(sec + o + 10)};
        auto &list = (sec[o + 25] & 2u) != 0 ? folders : files;
        list.emplace_back((path.empty() ? "" : path + "/") + name.substr(0, name.find(';')), entry);
      }
    }
  }
  return files;
}

} // namespace psx::cd
