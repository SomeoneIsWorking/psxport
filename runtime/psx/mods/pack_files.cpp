#include "pack_files.h"

#include "path_text.h"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <mutex>
#include <system_error>

namespace psx::mods {
namespace {

// A file in a pack larger than this is no picture.
constexpr std::uint64_t kMaxFileBytes = 256ull << 20;
constexpr std::uint64_t kMaxDirectoryBytes = 512ull << 20;

class FolderFiles final : public PackFiles {
public:
  FolderFiles(std::filesystem::path root, std::string &error) : root_(std::move(root)) {
    std::error_code failed;
    using Walk = std::filesystem::recursive_directory_iterator;
    for (Walk at(root_, std::filesystem::directory_options::skip_permission_denied, failed); !failed && at != Walk();
         at.increment(failed)) {
      std::error_code unknown;
      if (at->is_regular_file(unknown)) {
        names_.push_back(platform::pathText(at->path().lexically_relative(root_)));
      }
    }
    if (failed && names_.empty()) {
      error = "The folder could not be read.";
    }
    std::ranges::sort(names_);
  }
  std::optional<std::vector<std::uint8_t>> read(std::size_t file, std::string &error) const override {
    std::ifstream in(root_ / platform::pathOf(names_[file]), std::ios::binary | std::ios::ate);
    const std::streamoff size = in ? static_cast<std::streamoff>(in.tellg()) : -1;
    if (size < 0 || static_cast<std::uint64_t>(size) > kMaxFileBytes) {
      error = "cannot open it";
      return std::nullopt;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char *>(bytes.data()), size)) {
      error = "cannot read it";
      return std::nullopt;
    }
    return bytes;
  }

private:
  std::filesystem::path root_;
};

// The parts of the .ZIP format a pack needs (PKWARE's APPNOTE): the central directory, its 64-bit form, and entries
// stored or deflated.
class ZipFiles final : public PackFiles {
public:
  ZipFiles(const std::filesystem::path &path, std::string &error) : in_(path, std::ios::binary) {
    if (!in_ || !list()) {
      names_.clear();
      entries_.clear();
      error = "The .zip file could not be read. It may be damaged or not fully downloaded.";
    }
  }
  std::optional<std::vector<std::uint8_t>> read(std::size_t file, std::string &error) const override {
    const Entry &entry = entries_[file];
    if ((entry.flags & 1u) != 0u || (entry.method != kStored && entry.method != kDeflated) ||
        entry.packed > kMaxFileBytes || entry.size > kMaxFileBytes) {
      error = "packed in a way that is not supported";
      return std::nullopt;
    }
    std::vector<std::uint8_t> packed;
    {
      const std::scoped_lock lock(mutex_);
      const std::vector<std::uint8_t> local = bytesAt(entry.at, kLocalHeader);
      if (local.size() != kLocalHeader || u32(local, 0) != 0x04034B50u) {
        error = "damaged";
        return std::nullopt;
      }
      packed =
          bytesAt(entry.at + kLocalHeader + u16(local, 26) + u16(local, 28), static_cast<std::size_t>(entry.packed));
    }
    if (packed.size() != entry.packed) {
      error = "damaged";
      return std::nullopt;
    }
    if (entry.method == kStored) {
      return packed;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(entry.size));
    z_stream stream{};
    stream.next_in = packed.data();
    stream.avail_in = static_cast<uInt>(packed.size());
    stream.next_out = bytes.data();
    stream.avail_out = static_cast<uInt>(bytes.size());
    const bool whole = inflateInit2(&stream, -MAX_WBITS) == Z_OK && inflate(&stream, Z_FINISH) == Z_STREAM_END &&
                       stream.total_out == bytes.size();
    inflateEnd(&stream);
    if (!whole) {
      error = "damaged";
      return std::nullopt;
    }
    return bytes;
  }

private:
  static constexpr std::uint16_t kStored = 0;
  static constexpr std::uint16_t kDeflated = 8;
  static constexpr std::size_t kLocalHeader = 30;
  static constexpr std::size_t kCentralHeader = 46;
  static constexpr std::size_t kEnd = 22;
  static constexpr std::size_t kEnd64Locator = 20;
  static constexpr std::size_t kEnd64 = 56;
  static constexpr std::uint32_t kIn64 = 0xFFFFFFFFu;

  struct Entry {
    std::uint64_t at = 0;
    std::uint64_t packed = 0;
    std::uint64_t size = 0;
    std::uint16_t method = 0;
    std::uint16_t flags = 0;
  };

  static std::uint16_t u16(std::span<const std::uint8_t> bytes, std::size_t at) {
    return static_cast<std::uint16_t>(bytes[at] | (bytes[at + 1] << 8));
  }
  static std::uint32_t u32(std::span<const std::uint8_t> bytes, std::size_t at) {
    return u16(bytes, at) | (static_cast<std::uint32_t>(u16(bytes, at + 2)) << 16);
  }
  static std::uint64_t u64(std::span<const std::uint8_t> bytes, std::size_t at) {
    return u32(bytes, at) | (static_cast<std::uint64_t>(u32(bytes, at + 4)) << 32);
  }

  // Fewer bytes than asked at the end of the file.
  std::vector<std::uint8_t> bytesAt(std::uint64_t at, std::size_t count) const {
    in_.clear();
    in_.seekg(0, std::ios::end);
    const auto end = static_cast<std::uint64_t>(std::max<std::streamoff>(in_.tellg(), 0));
    std::vector<std::uint8_t> bytes(at < end ? static_cast<std::size_t>(std::min<std::uint64_t>(count, end - at)) : 0u);
    in_.seekg(static_cast<std::streamoff>(at));
    in_.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!in_) {
      bytes.clear();
    }
    return bytes;
  }

  bool list() {
    in_.seekg(0, std::ios::end);
    const auto length = static_cast<std::uint64_t>(std::max<std::streamoff>(in_.tellg(), 0));
    // The end record is last but for a comment of up to 64 KiB.
    const auto tailBytes = static_cast<std::size_t>(std::min<std::uint64_t>(length, kEnd + 0xFFFFu + kEnd64Locator));
    const std::uint64_t tailAt = length - tailBytes;
    const std::vector<std::uint8_t> tail = bytesAt(tailAt, tailBytes);
    if (tail.size() < kEnd) {
      return false;
    }
    std::size_t end = tail.size() - kEnd;
    while (u32(tail, end) != 0x06054B50u) {
      if (end == 0) {
        return false;
      }
      --end;
    }
    std::uint64_t count = u16(tail, end + 10);
    std::uint64_t bytes = u32(tail, end + 12);
    std::uint64_t at = u32(tail, end + 16);
    if (end >= kEnd64Locator && u32(tail, end - kEnd64Locator) == 0x07064B50u) {
      const std::vector<std::uint8_t> wide = bytesAt(u64(tail, end - kEnd64Locator + 8), kEnd64);
      if (wide.size() != kEnd64 || u32(wide, 0) != 0x06064B50u) {
        return false;
      }
      count = u64(wide, 32);
      bytes = u64(wide, 40);
      at = u64(wide, 48);
    }
    if (bytes > kMaxDirectoryBytes) {
      return false;
    }
    const std::vector<std::uint8_t> directory = bytesAt(at, static_cast<std::size_t>(bytes));
    if (directory.size() != bytes) {
      return false;
    }
    std::size_t next = 0;
    for (std::uint64_t i = 0; i < count; ++i) {
      if (next + kCentralHeader > directory.size() || u32(directory, next) != 0x02014B50u) {
        return false;
      }
      const std::span<const std::uint8_t> header = std::span(directory).subspan(next);
      const std::size_t nameBytes = u16(header, 28);
      const std::size_t extraBytes = u16(header, 30);
      const std::size_t whole = kCentralHeader + nameBytes + extraBytes + u16(header, 32);
      if (whole > header.size()) {
        return false;
      }
      Entry entry{.at = u32(header, 42),
                  .packed = u32(header, 20),
                  .size = u32(header, 24),
                  .method = u16(header, 10),
                  .flags = u16(header, 8)};
      widen(entry, header.subspan(kCentralHeader + nameBytes, extraBytes));
      std::string name(reinterpret_cast<const char *>(header.data()) + kCentralHeader, nameBytes);
      std::ranges::replace(name, '\\', '/');
      if (!name.empty() && name.back() != '/') {
        names_.push_back(std::move(name));
        entries_.push_back(entry);
      }
      next += whole;
    }
    return true;
  }

  // The 64-bit fields of the extra record 1, there for each field its 32-bit form leaves at the mark.
  static void widen(Entry &entry, std::span<const std::uint8_t> extra) {
    while (extra.size() >= 4) {
      const std::size_t length = u16(extra, 2);
      if (length + 4 > extra.size()) {
        return;
      }
      if (u16(extra, 0) == 1u) {
        std::span<const std::uint8_t> fields = extra.subspan(4, length);
        for (std::uint64_t *field : {&entry.size, &entry.packed, &entry.at}) {
          if (*field == kIn64 && fields.size() >= 8) {
            *field = u64(fields, 0);
            fields = fields.subspan(8);
          }
        }
        return;
      }
      extra = extra.subspan(length + 4);
    }
  }

  mutable std::mutex mutex_;
  mutable std::ifstream in_;
  std::vector<Entry> entries_;
};

} // namespace

std::shared_ptr<const PackFiles> PackFiles::open(const std::filesystem::path &pack, std::string &error) {
  error.clear();
  std::error_code unknown;
  std::shared_ptr<const PackFiles> files;
  if (std::filesystem::is_directory(pack, unknown)) {
    files = std::make_shared<FolderFiles>(pack, error);
  } else if (!std::filesystem::exists(pack, unknown)) {
    error = "It is not there any more.";
  } else {
    std::array<char, 6> start{};
    std::ifstream(pack, std::ios::binary).read(start.data(), start.size());
    const std::string_view magic(start.data(), start.size());
    if (magic.starts_with("PK")) {
      files = std::make_shared<ZipFiles>(pack, error);
    } else if (magic.starts_with("7z\xBC\xAF") || magic.starts_with("Rar!")) {
      error = "This kind of archive cannot be read. Unpack it and choose the folder.";
    } else {
      error = "Choose a folder or a .zip file.";
    }
  }
  return error.empty() ? files : nullptr;
}

} // namespace psx::mods
