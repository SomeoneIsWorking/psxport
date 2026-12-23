// Native memory-card backend. Memcard owns the host card image, descriptor table, and directory
// operations; BIOS libcard/libmcrd handlers preserve the guest-visible synchronous frame and event
// contracts while routing storage through that owner.

#include "memcard.h"
#include "card_autosave.h"
#include "config_vars.h"
#include "core.h"
#include "fs_util.h"
#include "game.h" // c->game->hle.deliverEvent — Hle subsystem lives on Game
#include "title_catalog.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <lucent/content.h>
#include <lucent/log.h>
#include <lucent/platform.h>
#include <optional>
#include <span>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <system_error>
#include <vector>

// class Memcard is a Game member (see memcard.h). All BIOS handlers below reach it via `c->game->memcard`.

// PSXPORT_CARD, else card.mcr in the title's user-data directory (Game::userDataDirectory); empty when neither.
std::string Memcard::resolvePath() const {
  if (!mOwnFile.empty()) {
    return mOwnFile;
  }
  const std::string configured = psx::config::card_path();
  if (!configured.empty()) {
    return configured;
  }
  if (game == nullptr) {
    return {};
  }
  const std::optional<std::filesystem::path> directory = game->userDataDirectory();
  return directory ? (*directory / "card.mcr").string() : std::string();
}

void Memcard::init() {
  if (mCard) {
    return;
  }
  mPath = resolvePath();
  if (mPath.empty()) {
    lucent::error("card", "no memory card: no title user-data directory on this host; set PSXPORT_CARD");
    return;
  }
  Fs::ensureParentDirs(mPath);
  if (mOwnFile.empty() && psx::config::card_path().empty() && game != nullptr && game->title != nullptr &&
      game->userDataName() != Game::kSharedUserDataName) {
    // Where the player's saves may already be, newest place first; the first card found starts this one.
    std::vector<std::filesystem::path> earlier;
    if (!game->config.usualUserData.empty()) { // a launcher moved the data folder
      earlier.push_back(game->config.usualUserData / game->userDataName());
      earlier.push_back(game->config.usualUserData / Game::kSharedUserDataName);
    }
    if (const std::optional<std::filesystem::path> shared =
            lucent::platform::user_data_directory(Game::kSharedUserDataName)) {
      earlier.push_back(*shared);
    }
    for (const std::filesystem::path &directory : earlier) {
      psx::platform::CardAutosave::adoptEarlier(directory / "card.mcr", mPath, game->title->serial);
    }
  }

  // Open existing for read+write; if absent, create zero-filled (a freshly formatted blank card).
  mCard = fopen(mPath.c_str(), "r+b");
  if (!mCard) {
    mCard = fopen(mPath.c_str(), "w+b");
    if (mCard) {
      constexpr uint8_t zero[kFrameSize] = {};
      for (uint32_t i = 0; i < kFrames; i++) {
        fwrite(zero, 1, kFrameSize, mCard);
      }
      fflush(mCard);
    }
  }
  if (!mCard) {
    lucent::error("card", "FAILED to open/create card image: {}", mPath);
    return;
  }
  // Ensure the file is at least full card size (in case of a truncated prior file).
  fseek(mCard, 0, SEEK_END);
  long sz = ftell(mCard);
  if (sz < (long)kSize) {
    constexpr uint8_t zero[kFrameSize] = {};
    fseek(mCard, sz, SEEK_SET);
    for (long i = sz; i < (long)kSize; i += kFrameSize) {
      fwrite(zero, 1, kFrameSize, mCard);
    }
    fflush(mCard);
  }

  // FORMAT a blank/unformatted card so the file API can allocate directory blocks immediately.
  // A zero-filled image has dir-entry byte[0]=0x00 (not 0xA0=free), so without this the native
  // open(create) would find no free block and saving would fail. Standard PSX layout: frame 0 = "MC"
  // magic; frames 1..15 = free directory entries. Only formats when UNFORMATTED.
  {
    fseek(mCard, 0, SEEK_SET);
    uint8_t hdr[kFrameSize];
    fread(hdr, 1, kFrameSize, mCard);
    if (hdr[0] != 'M' || hdr[1] != 'C') {
      const std::vector<uint8_t> directory = formattedDirectory();
      fseek(mCard, 0, SEEK_SET);
      fwrite(directory.data(), 1, directory.size(), mCard);
      fflush(mCard);
      lucent::info("card", "formatted blank card image (MC header + 15 free dir entries)");
    }
  }
  lucent::info("card", "{} ({} frames / 128 KB)", mPath, kFrames);
  adoptFileLayout();
}

void Memcard::adoptFileLayout() {
  constexpr uint32_t kOldBlockBytes = (kBlockFrames - 1u) * kFrameSize;
  for (uint32_t blk = 1; blk < kBlocks; blk++) {
    uint8_t e[kFrameSize];
    if (!readFrame(blk, e) || e[0] != kDirUsedFirst) {
      continue;
    }
    const uint32_t size = static_cast<uint32_t>(e[4]) | (static_cast<uint32_t>(e[5]) << 8) |
                          (static_cast<uint32_t>(e[6]) << 16) | (static_cast<uint32_t>(e[7]) << 24);
    if (size == 0u || size % kOldBlockBytes != 0u || size % kBlockBytes == 0u) {
      continue;
    }
    // The old layout's frames run on from the block's second frame; each moves down one, the last is cleared.
    const uint32_t blocks = size / kOldBlockBytes;
    const uint32_t first = blk * kBlockFrames;
    const uint32_t frames = std::min(blocks * kBlockFrames, kFrames - first);
    uint8_t fr[kFrameSize];
    for (uint32_t frame = first; frame + 1u < first + frames; frame++) {
      readFrame(frame + 1u, fr);
      writeFrame(frame, fr);
    }
    memset(fr, 0, sizeof fr);
    writeFrame(first + frames - 1u, fr);
    const uint32_t adopted = blocks * kBlockBytes;
    for (uint32_t i = 0; i < 4u; i++) {
      e[4 + i] = static_cast<uint8_t>(adopted >> (8u * i));
    }
    sealFrame(e);
    writeFrame(blk, e);
    lucent::info("card", "block {}: moved a {}-block file to its block's first frame", blk, blocks);
  }
  adoptFileChains();
}

namespace {

uint32_t entrySize(const uint8_t *entry) {
  return static_cast<uint32_t>(entry[4]) | (static_cast<uint32_t>(entry[5]) << 8) |
         (static_cast<uint32_t>(entry[6]) << 16) | (static_cast<uint32_t>(entry[7]) << 24);
}

uint32_t blocksFor(uint32_t size) {
  return std::max(1u, (size + Memcard::kBlockBytes - 1u) / Memcard::kBlockBytes);
}

void setNext(uint8_t *entry, uint32_t link) {
  entry[8] = static_cast<uint8_t>(link);
  entry[9] = static_cast<uint8_t>(link >> 8u);
}

constexpr uint32_t kNoNext = 0xFFFFu;

} // namespace

std::vector<uint32_t> Memcard::fileBlocks(uint32_t first) {
  std::vector<uint32_t> blocks;
  uint8_t e[kFrameSize];
  // An entry names the next block counted from 0, the directory's block left out.
  for (uint32_t blk = first; blk >= 1u && blk < kBlocks && blocks.size() < kBlocks && readFrame(blk, e);
       blk = (static_cast<uint32_t>(e[8]) | (static_cast<uint32_t>(e[9]) << 8u)) + 1u) {
    blocks.push_back(blk);
  }
  return blocks;
}

std::vector<uint32_t> Memcard::freeBlocks() {
  std::vector<uint32_t> blocks;
  uint8_t e[kFrameSize];
  for (uint32_t blk = 1; blk < kBlocks; blk++) {
    if (readFrame(blk, e) && e[0] == kDirFree) {
      blocks.push_back(blk);
    }
  }
  return blocks;
}

void Memcard::linkBlocks(std::span<const uint32_t> blocks) {
  for (size_t i = 0; i < blocks.size(); i++) {
    const bool last = i + 1u == blocks.size();
    uint8_t e[kFrameSize] = {};
    if (i == 0u) {
      readFrame(blocks[0], e);
    } else {
      e[0] = last ? kDirUsedLast : kDirUsedMiddle;
    }
    setNext(e, last ? kNoNext : blocks[i + 1u] - 1u);
    sealFrame(e);
    writeFrame(blocks[i], e);
  }
}

uint32_t Memcard::dataFrame(int block, uint32_t offset) {
  const std::vector<uint32_t> blocks = fileBlocks(static_cast<uint32_t>(block));
  const uint32_t index = offset / kBlockBytes;
  return index < blocks.size() ? blocks[index] * kBlockFrames + offset % kBlockBytes / kFrameSize : kFrames;
}

void Memcard::dirErase(int block) {
  for (const uint32_t blk : fileBlocks(static_cast<uint32_t>(block))) {
    uint8_t e[kFrameSize] = {};
    e[0] = kDirFree;
    setNext(e, kNoNext);
    sealFrame(e);
    writeFrame(blk, e);
  }
}

void Memcard::adoptFileChains() {
  // The older port wrote such a file into the blocks after its entry, whoever held them.
  const auto unlinkedBlocks = [this](uint32_t blk) -> uint32_t {
    uint8_t e[kFrameSize];
    if (!readFrame(blk, e) || e[0] != kDirUsedFirst || fileBlocks(blk).size() != 1u) {
      return 0;
    }
    const uint32_t blocks = blocksFor(entrySize(e));
    return blocks > 1u ? blocks : 0u;
  };
  const auto startsAFile = [this](uint32_t blk) {
    uint8_t title[kFrameSize];
    return readFrame(blk * kBlockFrames, title) && std::toupper(title[0]) == 'S' && std::toupper(title[1]) == 'C';
  };
  bool any = false;
  for (uint32_t blk = 1; blk < kBlocks; blk++) {
    any = any || unlinkedBlocks(blk) != 0u;
  }
  if (!any) {
    return;
  }
  if (!mPath.empty()) {
    std::error_code error;
    const std::filesystem::path card(mPath);
    std::filesystem::copy_file(card, card.parent_path() / (card.stem().string() + ".before-repair.mcr"), error);
    if (error) {
      lucent::warn("card", "no copy of the card kept before its repair: {}", error.message());
    }
  }
  // A file whose first block holds another's data is gone.
  for (uint32_t blk = 1; blk < kBlocks; blk++) {
    for (uint32_t other = blk + 1u; other < std::min(blk + unlinkedBlocks(blk), kBlocks); other++) {
      uint8_t e[kFrameSize];
      if (readFrame(other, e) && e[0] == kDirUsedFirst && !startsAFile(other)) {
        lucent::warn(
            "card", "block {}: this file was overwritten by the {}-block file before it", other, unlinkedBlocks(blk));
        dirErase(static_cast<int>(other));
      }
    }
  }
  // The last file first: of two that overlap, the later block's file holds the data.
  for (uint32_t blk = kBlocks - 1u; blk >= 1u; blk--) {
    const uint32_t count = unlinkedBlocks(blk);
    if (count == 0u) {
      continue;
    }
    std::vector<uint32_t> blocks{blk};
    std::vector<uint32_t> spare = freeBlocks();
    uint32_t lost = 0;
    for (uint32_t i = 1; i < count; i++) {
      const auto own = std::ranges::find(spare, blk + i);
      if (own != spare.end()) {
        blocks.push_back(*own);
        spare.erase(own);
      } else {
        blocks.push_back(0u);
        lost++;
      }
    }
    if (lost > spare.size()) {
      lucent::warn("card", "block {}: a {}-block file lost {} blocks and is removed", blk, count, lost);
      dirErase(static_cast<int>(blk));
      continue;
    }
    for (uint32_t &block : blocks) {
      if (block == 0u) {
        block = spare.back();
        spare.pop_back();
      }
    }
    linkBlocks(blocks);
    lucent::info("card", "block {}: a {}-block file has its own blocks now, {} of them overwritten", blk, count, lost);
  }
}

// Standard PSX layout for a blank card: frame 0 = "MC" magic, frames 1..15 = free directory entries,
// each with its XOR checksum at byte 0x7F. The ONE spelling of "format", used by init() on an
// unformatted image and by identity() to name the card a missing file will become.
std::vector<uint8_t> Memcard::formattedDirectory() {
  std::vector<uint8_t> frames(static_cast<size_t>(kBlocks) * kFrameSize, 0);
  frames[0] = 'M';
  frames[1] = 'C';
  sealFrame(frames.data());
  for (uint32_t blk = 1; blk < kBlocks; blk++) {
    uint8_t *frame = frames.data() + static_cast<size_t>(blk) * kFrameSize;
    frame[0] = kDirFree;
    frame[8] = 0xFF;
    frame[9] = 0xFF;
    sealFrame(frame);
  }
  return frames;
}

psx::input::CardSnapshot Memcard::snapshot() {
  using psx::input::CardIdentity;
  using psx::input::CardSnapshot;
  std::string path = mPath;
  if (mCard) {
    fflush(mCard);
  } else {
    path = resolvePath();
  }
  if (path.empty()) {
    lucent::error("card", "no memory card: no title user-data directory on this host; set PSXPORT_CARD");
    return {.identity = {.kind = CardIdentity::Kind::Unknown, .sha256 = {}}, .image = {}};
  }
  // A card file that does not exist yet is the blank formatted image init() will create on first
  // access. Naming it that way keeps this query free of side effects: nothing is created to answer it.
  std::vector<uint8_t> image;
  std::error_code missing;
  if (!mCard && !std::filesystem::exists(path, missing)) {
    image = formattedDirectory();
    image.resize(kSize, 0);
  } else {
    FILE *file = fopen(path.c_str(), "rb");
    if (file) {
      image.resize(kSize);
      image.resize(fread(image.data(), 1, kSize, file));
      fclose(file);
    }
    if (!file || image.empty()) {
      lucent::error("card", "cannot read the card image {}", path);
      return {.identity = {.kind = CardIdentity::Kind::Unknown, .sha256 = {}}, .image = {}};
    }
  }
  const lucent::content::Sha256 digest = lucent::content::sha256(std::as_bytes(std::span<const uint8_t>(image)));
  return {.identity = {.kind = CardIdentity::Kind::Image, .sha256 = digest}, .image = std::move(image)};
}

// A frame that cannot be moved returns FALSE and says why once. It used to return silently — zeros
// for a read, nothing at all for a write — which is the "silently-skipped input" failure: the file
// API above could not tell a completed transfer from one that never happened, so it announced
// success either way. The caller is what turns this into the card ERROR event the guest reads.
bool Memcard::readFrame(uint32_t frame, uint8_t *out128) {
  if (!mCard) {
    init();
  }
  memset(out128, 0, kFrameSize);
  if (!mCard) {
    lucent::error("card", "read frame {}: no card image is open ({})", frame, mPath);
    return false;
  }
  if (frame >= kFrames) {
    lucent::error("card", "read frame {} is past the end of a {}-frame card — refusing", frame, kFrames);
    return false;
  }
  fseek(mCard, (long)frame * kFrameSize, SEEK_SET);
  return fread(out128, 1, kFrameSize, mCard) == kFrameSize;
}

bool Memcard::writeFrame(uint32_t frame, const uint8_t *in128) {
  if (!mCard) {
    init();
  }
  if (!mCard) {
    lucent::error("card", "write frame {}: no card image is open ({})", frame, mPath);
    return false;
  }
  if (frame >= kFrames) {
    lucent::error("card", "write frame {} is past the end of a {}-frame card — refusing", frame, kFrames);
    return false;
  }
  fseek(mCard, (long)frame * kFrameSize, SEEK_SET);
  const bool ok = fwrite(in128, 1, kFrameSize, mCard) == kFrameSize;
  fflush(mCard);
  return ok;
}

// ---- PSX card-filesystem: directory helpers ------------------------------------------------------

namespace {

// "bu00:NAME" is the device and the file; a ':' later in the name (Toy Story 2's TOK00:00) is the name's own.
const char *mc_strip_dev(const char *name) {
  const char *colon = strchr(name, ':');
  const bool device =
      (name[0] == 'b' || name[0] == 'B') && (name[1] == 'u' || name[1] == 'U') && colon != nullptr && colon - name <= 4;
  return device ? colon + 1 : name;
}

} // namespace

int Memcard::dirFind(const char *name) {
  const char *want = mc_strip_dev(name);
  for (uint32_t blk = 1; blk < kBlocks; blk++) {
    uint8_t e[kFrameSize];
    readFrame(blk, e);
    if (e[0] != kDirUsedFirst) {
      continue;
    }
    char fn[0x80];
    size_t k = 0;
    for (uint32_t j = 0x0A; j < kFrameSize && e[j] && k + 1 < sizeof fn; j++) {
      fn[k++] = (char)e[j];
    }
    fn[k] = 0;
    if (strcmp(fn, want) == 0) {
      return (int)blk;
    }
  }
  return -1;
}

void Memcard::sealFrame(uint8_t *frame) {
  uint8_t x = 0;
  for (uint32_t i = 0; i < kFrameSize - 1u; i++) {
    x ^= frame[i];
  }
  frame[kFrameSize - 1u] = x;
}

std::optional<uint64_t> Memcard::writtenAt(int block) {
  uint8_t e[kFrameSize];
  if (!readFrame(static_cast<uint32_t>(block), e)) {
    return std::nullopt;
  }
  uint64_t seconds = 0;
  for (uint32_t i = 0; i < 8u; i++) {
    seconds |= static_cast<uint64_t>(e[kDirWrittenAt + i]) << (8u * i);
  }
  return seconds != 0u ? std::optional<uint64_t>(seconds) : std::nullopt;
}

void Memcard::stampWritten(int block) {
  uint8_t e[kFrameSize];
  if (!readFrame(static_cast<uint32_t>(block), e)) {
    return;
  }
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  const auto seconds = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(now).count());
  for (uint32_t i = 0; i < 8u; i++) {
    e[kDirWrittenAt + i] = static_cast<uint8_t>(seconds >> (8u * i));
  }
  sealFrame(e);
  writeFrame(static_cast<uint32_t>(block), e);
}

int Memcard::dirCreate(const char *name, uint32_t size) {
  const char *bare = mc_strip_dev(name);
  std::vector<uint32_t> blocks = freeBlocks();
  const uint32_t count = blocksFor(size);
  if (blocks.size() < count) {
    return -1;
  }
  blocks.resize(count);
  uint8_t e[kFrameSize] = {};
  e[0] = kDirUsedFirst;
  for (uint32_t i = 0; i < 4u; i++) {
    e[4 + i] = static_cast<uint8_t>(size >> (8u * i));
  }
  for (size_t k = 0; bare[k] && (0x0A + k) < kFrameSize - 1; k++) {
    e[0x0A + k] = static_cast<uint8_t>(bare[k]);
  }
  writeFrame(blocks[0], e);
  linkBlocks(blocks);
  return static_cast<int>(blocks[0]);
}

namespace {

// Shell-glob match for a card filename: `*` any run, `?` any one character. Sony's BIOS matches the
// same two, and the browser only ever asks for "*" — but a pattern the matcher silently ignored
// would enumerate the whole card and look exactly like a correct answer, so it is implemented.
bool mc_glob(const char *pat, const char *s) {
  const char *star = nullptr, *sAtStar = nullptr;
  while (*s) {
    if (*pat == '?' || *pat == *s) {
      pat++;
      s++;
      continue;
    }
    if (*pat == '*') {
      star = pat++;
      sAtStar = s;
      continue;
    }
    if (!star) {
      return false;
    }
    pat = star + 1;
    s = ++sAtStar;
  }
  while (*pat == '*') {
    pat++;
  }
  return *pat == 0;
}

} // namespace

void Memcard::dirScanBegin(const char *pattern) {
  snprintf(mScanPat, sizeof mScanPat, "%s", pattern);
  mScanBlk = 1; // block 0 is the card header; entries are 1..15
}

bool Memcard::dirScanNext(Core *c, uint32_t direntVa) {
  if (!direntVa) {
    return false;
  }
  for (; mScanBlk < kBlocks; mScanBlk++) {
    uint8_t e[kFrameSize];
    if (!readFrame(mScanBlk, e)) {
      continue;
    }
    if (e[0] != kDirUsedFirst) {
      continue; // free, or a continuation block of a longer file
    }
    char fn[0x80];
    size_t k = 0;
    for (uint32_t j = 0x0A; j < kFrameSize && e[j] && k + 1 < sizeof fn; j++) {
      fn[k++] = (char)e[j];
    }
    fn[k] = 0;
    if (!mc_glob(mScanPat, fn)) {
      continue;
    }
    const uint32_t size = (uint32_t)e[4] | ((uint32_t)e[5] << 8) | ((uint32_t)e[6] << 16) | ((uint32_t)e[7] << 24);
    for (uint32_t i = 0; i < kDirEntBytes; i++) {
      c->mem_w8(direntVa + i, 0);
    }
    // A 20-character name fills the field; the zero attribute word after it ends the string, as on a real card.
    for (uint32_t i = 0; i < kDirEntNameLen && fn[i]; i++) {
      c->mem_w8(direntVa + i, (uint8_t)fn[i]);
    }
    c->mem_w32(direntVa + kDirEntAttr, 0);
    c->mem_w32(direntVa + kDirEntSize, size);
    c->mem_w32(direntVa + kDirEntNext, 0);
    c->mem_w32(direntVa + kDirEntHead, mScanBlk);
    lucent::debug("card", "dir scan '{}' -> '{}' (block {}, {} bytes)", mScanPat, fn, mScanBlk, size);
    mScanBlk++;
    return true;
  }
  lucent::debug("card", "dir scan '{}' -> no (further) match; {} directory block(s) examined", mScanPat, kBlocks - 1);
  return false;
}

// The file's size is the one its directory frame records.
int Memcard::fdAlloc(int block, bool async) {
  uint8_t entry[kFrameSize];
  readFrame(static_cast<uint32_t>(block), entry);
  const uint32_t size = entrySize(entry);
  for (int i = kFdBase; i < kFdMax; i++) {
    if (!mFd[i].used) {
      mFd[i].used = 1;
      mFd[i].block = block;
      mFd[i].pos = 0;
      mFd[i].size = size;
      mFd[i].async = async;
      return i;
    }
  }
  return -1;
}

// ---- BIOS dispatch handlers ----------------------------------------------------------------------

bool Memcard::readFile(int block, uint32_t offset, std::span<uint8_t> out) {
  uint8_t fr[kFrameSize];
  bool ok = true;
  std::size_t i = 0;
  while (i < out.size()) {
    const uint32_t off = offset + static_cast<uint32_t>(i);
    ok = readFrame(dataFrame(block, off), fr) && ok;
    for (uint32_t at = off % kFrameSize; at < kFrameSize && i < out.size(); ++at, ++i) {
      out[i] = fr[at];
    }
  }
  return ok;
}

bool Memcard::writeFile(int block, uint32_t offset, std::span<const uint8_t> in) {
  uint8_t fr[kFrameSize];
  bool ok = true;
  std::size_t i = 0;
  while (i < in.size()) {
    const uint32_t off = offset + static_cast<uint32_t>(i);
    const uint32_t frame = dataFrame(block, off);
    ok = readFrame(frame, fr) && ok;
    for (uint32_t at = off % kFrameSize; at < kFrameSize && i < in.size(); ++at, ++i) {
      fr[at] = in[i];
    }
    ok = writeFrame(frame, fr) && ok;
  }
  return ok;
}

// Deliver the libcard I/O-complete event so callers waiting on TestEvent (SwCARD-0x8000 SUCCESS +
// EvSpIOE for save/load and card-detect flows) fall through immediately.
void Memcard::deliverComplete(Core *c) {
  // ONLY the I/O-end spec. 0x8000 is EvSpERROR, not success — this used to deliver it as well, on a
  // comment that called it "SwCARD save/load SUCCESS", and that is an announcement of a card FAULT.
  //
  // It is not harmless, and Spider-Man shows exactly how it bites. Its card-status routine at
  // 0x80015300 TestEvents all four opened SwCARD specs IN ORDER and writes a status code each time
  // one fires, with NO early exit:
  //
  //   TestEvent(0x0004) -> status 1   (I/O end)
  //   TestEvent(0x8000) -> status 2   (error)
  //   TestEvent(0x0100) -> status 3
  //   TestEvent(0x2000) -> status 4
  //
  // so a later match OVERWRITES an earlier one. Delivering 0x0004 and 0x8000 together set success and
  // then immediately replaced it with error, and the game sat on "CHECKING MEMORY CARD" forever.
  //   python3 external/psxport/tools/disasm.py <ram.bin> 0x80015300 0x80015370
  //
  // A caller that needs to report a genuine FAILURE should deliver 0x8000 explicitly at that point,
  // not have it ride along with every completion.
  c->game->hle.deliverEvent(0xF4000001u, 0x0004u); // SwCARD I/O end (EvSpIOE)
  c->game->hle.deliverEvent(0xF0000011u, 0x0004u); // HwCARD BIOS-level completion
}

// The failure half. THE RETURN VALUE CANNOT CARRY AN ERROR on this API — libmcrd retries the BIOS
// call while it is non-zero (see file_read below) — so a transfer the backend could not perform is
// still ACCEPTED and then completed with the ERROR spec. That is not a convention invented here: the
// guest's next state reads exactly this distinction. Spyro's 0x8006841C sums the four SwCARD flags
// and 0x80068264 maps them to a code, where the error code drives a bounded retry (16) and then an
// access code the game reports to the player.
void Memcard::deliverError(Core *c) {
  c->game->hle.deliverEvent(0xF4000001u, 0x8000u); // SwCARD error (EvSpERROR)
  c->game->hle.deliverEvent(0xF0000011u, 0x8000u); // HwCARD error
}

namespace {

// open() mode bit: the transfer only starts, and the card event reports how it ended.
constexpr uint32_t kOpenAsync = 0x8000u;

// An async fd answers 0 (libmcrd retries while non-zero, Spyro 0x80066F34); a sync one answers the byte count
// or -1 (Mega Man X4 0x8001C8F4 retries until it reads the length).
uint32_t transferResult(const McFd &fd, bool ok, uint32_t len) {
  if (fd.async) {
    return 0;
  }
  return ok ? len : 0xFFFFFFFFu;
}

// B0:0x4F _card_read(chan, sector, dst): copy one 128-byte frame into guest memory.
//
// WHICH NUMBER IS WHICH was wrong here until Spyro 3: the two were swapped (0x4E read, 0x4F write).
// SCUS_944.67's libcard wrapper at 0x8007E954 is `li $t2,0xB0 ; jr $t2 ; li $t1,0x4E`, and its caller
// (0x8007DFC0..0x8007E00C) builds a directory frame in the buffer at 0x80081244, XORs the first 0x7E
// bytes into byte 127, and only THEN calls it -- the shape of a write, not a read. With the numbers
// swapped, the guest's four reads of frame 0 into that buffer were executed as writes of the (zeroed)
// buffer over the card header, erasing its "MC" magic, and the title reported a corrupt card.
void card_read(Core *c) {
  Memcard &m = c->game->memcard;
  const uint32_t sector = c->r[psx::cpu::kA1], buf = c->r[psx::cpu::kA2];
  uint8_t f[Memcard::kFrameSize];
  const bool moved = m.readFrame(sector, f);
  for (uint32_t i = 0; i < Memcard::kFrameSize; i++) {
    c->mem_w8(buf + i, f[i]);
  }
  lucent::debug("card",
                "read  frame {} -> 0x{:08X}{}",
                sector,
                buf,
                moved ? "" : " — BACKEND DID NOT MOVE THE FRAME, yet this call reports success");

  c->r[psx::cpu::kV0] = 1;
}

// B0:0x4E _card_write(chan, sector, src): store one 128-byte frame from guest memory.
//
// A NULL source is a presence PROBE, not a transfer: libcard calls `_card_write(chan, 0x3F, 0)` once
// per slot at boot to see whether a card answers (and to clear the card-changed flag). It used to be
// executed as a read INTO guest address 0 -- over the exception-vector page, twice every boot
// (Spyro issue 0123) -- and was then "fixed" by skipping the copy; the call is a write with nothing
// to write, so it moves nothing in either direction.
void card_write(Core *c) {
  Memcard &m = c->game->memcard;
  const uint32_t sector = c->r[psx::cpu::kA1], buf = c->r[psx::cpu::kA2];
  if (buf == 0) {
    lucent::debug("card", "write frame {} <- (probe, no source)", sector);
    c->r[psx::cpu::kV0] = 1;
    return;
  }
  uint8_t f[Memcard::kFrameSize];
  for (uint32_t i = 0; i < Memcard::kFrameSize; i++) {
    f[i] = c->mem_r8(buf + i);
  }
  m.writeFrame(sector, f);
  lucent::debug("card", "write frame {} <- 0x{:08X}", sector, buf);

  c->r[psx::cpu::kV0] = 1;
}

// B0:0x5C _card_status(chan): always transfer-complete (our I/O is synchronous).
void card_status(Core *c) {
  c->r[psx::cpu::kV0] = 1;
}

// B0:0x32 open(name, mode). mode bit 0x0200 = create; block count = (mode >> 16) (Tomba uses 1).
// A create of a name the card already holds fails, the BIOS's "file already exists" (0x11): Tomba! 1's save
// (DSPSUB2 0x800E7B98) creates, closes, and writes only once a second create fails.
void file_open(Core *c) {
  Memcard &m = c->game->memcard;
  char name[0x100];
  c->readCString(c->r[psx::cpu::kA0], name, sizeof name);
  uint32_t mode = c->r[psx::cpu::kA1];
  int blk = m.dirFind(name);
  if (blk >= 0 && (mode & 0x0200u)) {
    c->r[psx::cpu::kV0] = 0xFFFFFFFFu;
    lucent::debug("card", "open '{}' mode={:X} -> FAIL, the file exists", name, mode);
    return;
  }
  if (blk < 0 && (mode & 0x0200u)) {
    uint32_t nblocks = (mode >> 16) & 0xFFFFu;
    if (!nblocks) {
      nblocks = 1;
    }
    blk = m.dirCreate(name, nblocks * Memcard::kBlockBytes);
  }
  if (blk < 0) {
    c->r[psx::cpu::kV0] = 0xFFFFFFFFu;
    lucent::debug("card", "open '{}' mode={:X} -> FAIL", name, mode);

    return;
  }
  int fd = m.fdAlloc(blk, (mode & kOpenAsync) != 0u);
  c->r[psx::cpu::kV0] = (fd < 0) ? 0xFFFFFFFFu : (uint32_t)fd;
  lucent::debug("card", "open '{}' mode={:X} -> fd={} block={}", name, mode, fd, blk);
}

// B0:0x33 lseek(fd, off, whence).
void file_lseek(Core *c) {
  Memcard &m = c->game->memcard;
  int fd = (int)c->r[psx::cpu::kA0];
  int32_t off = (int32_t)c->r[psx::cpu::kA1];
  uint32_t whence = c->r[psx::cpu::kA2];
  if (fd >= 0 && fd <= 2) {
    c->r[psx::cpu::kV0] = 0;
    return;
  } // console device fds: no-op
  auto *f = m.fdAt(fd);
  if (!f) {
    c->r[psx::cpu::kV0] = 0xFFFFFFFFu;
    return;
  }
  uint32_t base = (whence == 1) ? f->pos : (whence == 2) ? f->size : 0u;
  f->pos = base + (uint32_t)off;
  c->r[psx::cpu::kV0] = f->pos;
  lucent::debug("card", "lseek fd={} off={} whence={} -> pos={}", fd, off, whence, f->pos);
}

// B0:0x34 read(fd, buf, len). fd 0..2 are the console devices.
void file_read(Core *c) {
  Memcard &m = c->game->memcard;
  int fd = (int)c->r[psx::cpu::kA0];
  uint32_t buf = c->r[psx::cpu::kA1], len = c->r[psx::cpu::kA2];
  if (fd >= 0 && fd <= 2) {
    c->r[psx::cpu::kV0] = 0;
    return;
  }
  auto *f = m.fdAt(fd);
  // A bad descriptor returns -1 with no card event; a guest that reads after a failed open lands here.
  if (!f) {
    lucent::debug("card", "read on fd {}, not an open card file: -1", fd);
    c->r[psx::cpu::kV0] = 0xFFFFFFFFu;
    return;
  }
  std::vector<uint8_t> bytes(len);
  const bool ok = m.readFile(f->block, f->pos, bytes);
  for (uint32_t i = 0; i < len; i++) {
    c->mem_w8(buf + i, bytes[i]);
  }
  f->pos += len;
  c->r[psx::cpu::kV0] = transferResult(*f, ok, len);
  lucent::debug(
      "card", "read  fd={} -> 0x{:08X} len={} (pos now {}) {}", fd, buf, len, f->pos, ok ? "-> IOEND" : "-> ERROR");

  if (ok) {
    Memcard::deliverComplete(c);
  } else {
    Memcard::deliverError(c);
  }
}

// B0:0x35 write(fd, buf, len).
void log_guest_file_output(Core &core, int fd, GuestSpan output) {
  std::string text;
  text.reserve(output.bytes);
  for (uint32_t index = 0; index < output.bytes; ++index) {
    text.push_back(static_cast<char>(core.mem_r8(output.address + index)));
  }
  lucent::log(fd == 2 ? lucent::Level::Error : lucent::Level::Info, fd == 2 ? "guest-stderr" : "guest-stdout", text);
}

void file_write(Core *c) {
  Memcard &m = c->game->memcard;
  int fd = (int)c->r[psx::cpu::kA0];
  uint32_t buf = c->r[psx::cpu::kA1], len = c->r[psx::cpu::kA2];
  if (fd == 1 || fd == 2) { // stdout/stderr
    log_guest_file_output(*c, fd, {buf, len});
    c->r[psx::cpu::kV0] = len;
    return;
  }
  auto *f = m.fdAt(fd);
  // No title is known to write after a failed open, so a write here is still our defect until one is.
  if (!f) {
    lucent::error("card", "write on fd {}, not an open card file: -1", fd);
    c->r[psx::cpu::kV0] = 0xFFFFFFFFu;
    return;
  }
  std::vector<uint8_t> bytes(len);
  for (uint32_t i = 0; i < len; i++) {
    bytes[i] = c->mem_r8(buf + i);
  }
  const bool ok = m.writeFile(f->block, f->pos, bytes);
  f->pos += len;
  if (ok) {
    m.stampWritten(f->block);
  }
  c->r[psx::cpu::kV0] = transferResult(*f, ok, len);
  lucent::debug(
      "card", "write fd={} <- 0x{:08X} len={} (pos now {}) {}", fd, buf, len, f->pos, ok ? "-> IOEND" : "-> ERROR");

  if (ok) {
    Memcard::deliverComplete(c);
  } else {
    Memcard::deliverError(c);
  }
}

// B0:0x36 close(fd).
void file_close(Core *c) {
  Memcard &m = c->game->memcard;
  int fd = (int)c->r[psx::cpu::kA0];
  if (fd >= 0 && fd <= 2) {
    c->r[psx::cpu::kV0] = (uint32_t)fd;
    return;
  }
  bool ok = m.fdValid(fd);
  if (ok) {
    m.fdFree(fd);
  }
  c->r[psx::cpu::kV0] = ok ? (uint32_t)fd : 0xFFFFFFFFu;
  lucent::debug("card", "close fd={}", fd);
}

// B0:0x45 erase(name).
void file_erase(Core *c) {
  Memcard &m = c->game->memcard;
  char name[0x100];
  c->readCString(c->r[psx::cpu::kA0], name, sizeof name);
  int blk = m.dirFind(name);
  if (blk < 0) {
    c->r[psx::cpu::kV0] = 0;
    lucent::debug("card", "erase '{}' -> not found", name);

    return;
  }
  m.dirErase(blk);
  c->r[psx::cpu::kV0] = 1;
  lucent::debug("card", "erase '{}' (block {}) -> ok", name, blk);
}

// B0:0x44 rename(old, new): 1 on success; 0 when `old` is missing, `new` exists or does not fit the entry.
void file_rename(Core *c) {
  Memcard &m = c->game->memcard;
  char from[0x100];
  char to[0x100];
  c->readCString(c->r[psx::cpu::kA0], from, sizeof from);
  c->readCString(c->r[psx::cpu::kA1], to, sizeof to);
  const char *bare = mc_strip_dev(to);
  const size_t len = strlen(bare);
  const int blk = m.dirFind(from);
  uint8_t e[Memcard::kFrameSize];
  if (blk < 0 || len == 0 || len > Memcard::kDirEntNameLen || m.dirFind(to) >= 0 || !m.readFrame((uint32_t)blk, e)) {
    c->r[psx::cpu::kV0] = 0;
    lucent::debug("card", "rename '{}' -> '{}' refused", from, to);
    return;
  }
  memset(e + 0x0A, 0, Memcard::kDirWrittenAt - 0x0A);
  memcpy(e + 0x0A, bare, len);
  Memcard::sealFrame(e);
  m.writeFrame((uint32_t)blk, e);
  c->r[psx::cpu::kV0] = 1;
  lucent::debug("card", "rename '{}' -> '{}' (block {}) -> ok", from, to, blk);
}

// B0:0x42 firstfile(name, dirent) / B0:0x43 nextfile(dirent) — DIRECTORY ENUMERATION.
//
// This is how a save/load browser finds out what is on the card: it cannot open a slot by name until
// it knows the names. B0:0x43 used to be wired to a stub that answered "no more files" — and it was
// wired under the wrong number as well (0x42 is firstfile, 0x43 is nextfile), so firstfile was not
// handled AT ALL: the BIOS-miss path returns without writing $v0 and the guest read a stale register
// as its DIRENTRY pointer. Tomba!2's browser reaches both through FUN_80080940 / FUN_80080900.
//
// `name` is a full device path ("bu00:*"); the pattern is everything after the colon. The device
// PORT digits are deliberately not honoured — this backend is one host card file and open()/erase()
// resolve every port to it, so enumerating per port would report files on a card that open() would
// then read through the other port's name. One card, consistently, until the backend grows a second
// image; that is a backend limitation, not a per-call decision.
void file_firstfile(Core *c) {
  Memcard &m = c->game->memcard;
  char name[0x100];
  c->readCString(c->r[psx::cpu::kA0], name, sizeof name);
  const uint32_t dirent = c->r[psx::cpu::kA1];
  m.dirScanBegin(mc_strip_dev(name));
  // Guest code patches the DCB's firstfile slot with its own restore-trampoline before calling here
  // and expects the BIOS to run it; this HLE *is* the device's firstfile, so put the slot back
  // rather than dispatching a pointer with no code behind it. See the DCB note in hle.cpp.
  c->game->hle.deviceUnhook(c->game->hle.deviceFind("bu"));
  c->r[psx::cpu::kV0] = m.dirScanNext(c, dirent) ? dirent : 0;
  // Directory enumeration is a completed card operation even when the card contains no matching
  // entry. Stock libmcrd observes BOTH results: V0 carries DIRENTRY-or-zero, then its zero-result
  // path waits for the HwCARD completion callback before deciding that the directory is empty.
  // Omitting this event leaves that callback flag at zero and turns a valid empty scan into an
  // unbounded guest wait (Crash Bash FUN_8003A554 -> FUN_800476EC).
  Memcard::deliverComplete(c);
  lucent::debug("card", "firstfile '{}' dirent=0x{:08X} -> 0x{:08X}", name, dirent, c->r[psx::cpu::kV0]);
}

void file_nextfile(Core *c) {
  Memcard &m = c->game->memcard;
  const uint32_t dirent = c->r[psx::cpu::kA0];
  c->r[psx::cpu::kV0] = m.dirScanNext(c, dirent) ? dirent : 0;
  Memcard::deliverComplete(c);
  lucent::debug("card", "nextfile dirent=0x{:08X} -> 0x{:08X}", dirent, c->r[psx::cpu::kV0]);
}

// B0:0x4C _card_info(chan): host-backed card is always healthy/present.
void card_info(Core *c) {
  Memcard::deliverComplete(c);
  c->r[psx::cpu::kV0] = 1;
}

} // namespace

// ---- Public BIOS dispatch entries (called from `class Hle::dispatchBios`) -----------------------

// A0 libcard: _card_info / _card_load. Tomba2's "Checking MEMORY CARD" uses A0:0xAB.
int Memcard::dispatchBiosA0(uint32_t fn, Core *c) {
  Memcard &m = c->game->memcard;
  switch (fn) {
  case 0xABu: // _card_info(port)
  case 0xACu: // _card_load(slot)
    lucent::debug("card",
                  "A0:0x{:02X}(a0={:X} a1={:X} a2={:X})",
                  fn,
                  c->r[psx::cpu::kA0],
                  c->r[psx::cpu::kA1],
                  c->r[psx::cpu::kA2]);
    m.syscallLog().record(psx::platform::card::Vector::A0, fn, true);
    Memcard::deliverComplete(c);
    c->r[psx::cpu::kV0] = 1;
    return 1;
  default:
    m.syscallLog().record(psx::platform::card::Vector::A0, fn, false);
    return 0;
  }
}

namespace {

// B0 libcard: _card_info/_card_read/_card_write/_card_chan/_card_status + the file API used by the
// save/load menu (open/lseek/read/write/close/erase/firstfile).
// The dispatch itself, separated from the accounting so every outcome -- including the
// `default` that tells the guest the call was NOT taken -- is recorded at exactly one site.
int card_dispatch_b0(uint32_t fn, Core *c) {
  switch (fn) {
  case 0x32u:
    file_open(c);
    return 1; // open(name, mode)
  case 0x33u:
    file_lseek(c);
    return 1; // lseek(fd, off, whence)
  case 0x34u:
    file_read(c);
    return 1; // read(fd, buf, len)
  case 0x35u:
    file_write(c);
    return 1; // write(fd, buf, len)
  case 0x36u:
    file_close(c);
    return 1; // close(fd)
  case 0x42u:
    file_firstfile(c);
    return 1; // firstfile(path, dirent)
  case 0x43u:
    file_nextfile(c);
    return 1; // nextfile(dirent)
  case 0x44u:
    file_rename(c);
    return 1; // rename(old, new)
  case 0x45u:
    file_erase(c);
    return 1; // erase(name)
  case 0x4Cu:
    card_info(c);
    return 1; // _card_info(chan)
  case 0x4Eu:
    card_write(c);
    Memcard::deliverComplete(c);
    return 1; // _card_write
  case 0x4Fu:
    card_read(c);
    Memcard::deliverComplete(c);
    return 1; // _card_read
  case 0x50u:
    c->r[psx::cpu::kV0] = 0;
    return 1; // _card_chan() -> 0
  case 0x5Cu:
    card_status(c);
    return 1; // _card_status(chan)
  default:
    return 0;
  }
}

} // namespace

int Memcard::dispatchBiosB0(uint32_t fn, Core *c) {
  switch (fn) {
  case 0x4Cu:
  case 0x4Eu:
  case 0x4Fu:
  case 0x50u:
  case 0x5Cu:
    lucent::debug("card",
                  "B0:0x{:02X}(a0={:X} a1={:X} a2={:X})",
                  fn,
                  c->r[psx::cpu::kA0],
                  c->r[psx::cpu::kA1],
                  c->r[psx::cpu::kA2]);
    break;
  default:
    break;
  }
  const int handled = card_dispatch_b0(fn, c);
  c->game->memcard.syscallLog().record(psx::platform::card::Vector::B0, fn, handled != 0);
  return handled;
}

void Memcard::install() {
  // Publish the card as an installed BIOS device. Guest code that resolves a path prefix walks the
  // kernel device table itself instead of calling a BIOS vector (Tomba!2's card browser does, in
  // FUN_80080940), and an unpublished table is not "no devices" — it is a garbage base and length
  // that the walk dereferences. See the DCB note in hle.cpp.
  game->hle.deviceAdd("bu");
  // Low-level libcard B0 frame primitives + BIOS file API dispatch through dispatchBiosB0 above;
  // no address overrides needed.
}

// The directory-enumeration cursor, for the save-state owner (device_bus.cpp). Defined here rather
// than inline because mScanPat/mScanBlk are private to this class's home file — the same reason the
// descriptor table is reached through Memcard's narrow accessors.
void Memcard::restoreScanCursor(const char *pattern, uint32_t block) {
  std::snprintf(mScanPat, sizeof mScanPat, "%s", pattern);
  mScanBlk = block;
}
