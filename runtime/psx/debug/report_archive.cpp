#include "report_archive.h"

#include "path_text.h"

#include <lucent/bug_report.h>
#include <lucent/log.h>
#include <lucent/privacy.h>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <system_error>
#include <vector>

namespace psx::debug {

namespace {

// GitHub takes a zip of 25 MB.
constexpr std::size_t kMostBytes = 24u * 1024u * 1024u;
constexpr std::string_view kCrashSuffix = "-crash";
constexpr std::array<std::string_view, 6> kTextEndings{".txt", ".log", ".json", ".jsonl", ".md", ".ini"};

// ZIP's fields are little-endian.
void put(std::string &out, std::uint32_t value, int bytes) {
  for (int at = 0; at < bytes; ++at) {
    out.push_back(static_cast<char>(value >> (8 * at)));
  }
}

class ZipText {
public:
  // One file, deflated, or stored where that is no smaller.
  bool add(const std::string &name, const std::string &bytes) {
    const uLong crc = crc32(0, reinterpret_cast<const Bytef *>(bytes.data()), static_cast<uInt>(bytes.size()));
    std::string packed;
    if (!deflated(bytes, packed)) {
      return false;
    }
    const bool stored = packed.size() >= bytes.size();
    const std::string &body = stored ? bytes : packed;

    std::string fields;
    put(fields, 20, 2);             // version needed: 2.0
    put(fields, 0x0800, 2);         // the name is UTF-8
    put(fields, stored ? 0 : 8, 2); // method
    put(fields, 0, 2);              // time: midnight
    put(fields, (1 << 5) | 1, 2);   // date: 1 January 1980, the earliest
    put(fields, static_cast<std::uint32_t>(crc), 4);
    put(fields, static_cast<std::uint32_t>(body.size()), 4);
    put(fields, static_cast<std::uint32_t>(bytes.size()), 4);
    put(fields, static_cast<std::uint32_t>(name.size()), 2);
    put(fields, 0, 2); // no extra field

    const auto at = static_cast<std::uint32_t>(mBytes.size());
    put(mBytes, 0x04034B50, 4);
    mBytes += fields + name + body;

    put(mDirectory, 0x02014B50, 4);
    put(mDirectory, 20, 2); // made by: 2.0
    mDirectory += fields;
    put(mDirectory, 0, 2); // no comment
    put(mDirectory, 0, 2); // the first disk
    put(mDirectory, 0, 2); // attributes
    put(mDirectory, 0, 4);
    put(mDirectory, at, 4);
    mDirectory += name;
    ++mCount;
    return true;
  }

  std::size_t size() const {
    return mBytes.size() + mDirectory.size();
  }

  std::string finish() const {
    std::string out = mBytes + mDirectory;
    put(out, 0x06054B50, 4);
    put(out, 0, 4); // disks
    put(out, mCount, 2);
    put(out, mCount, 2);
    put(out, static_cast<std::uint32_t>(mDirectory.size()), 4);
    put(out, static_cast<std::uint32_t>(mBytes.size()), 4);
    put(out, 0, 2); // no comment
    return out;
  }

private:
  static bool deflated(const std::string &bytes, std::string &out) {
    z_stream stream{};
    // Negative window bits: a ZIP holds the bare deflate stream.
    if (deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
      return false;
    }
    out.resize(deflateBound(&stream, static_cast<uLong>(bytes.size())));
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(bytes.data()));
    stream.avail_in = static_cast<uInt>(bytes.size());
    stream.next_out = reinterpret_cast<Bytef *>(out.data());
    stream.avail_out = static_cast<uInt>(out.size());
    const bool whole = deflate(&stream, Z_FINISH) == Z_STREAM_END;
    out.resize(stream.total_out);
    deflateEnd(&stream);
    return whole;
  }

  std::string mBytes;
  std::string mDirectory;
  std::uint32_t mCount = 0;
};

bool isText(const std::filesystem::path &file) {
  return std::ranges::find(kTextEndings, platform::pathText(file.extension())) != kTextEndings.end();
}

} // namespace

std::optional<std::filesystem::path> archiveReport(const std::filesystem::path &folder, std::string &error) {
  std::error_code failed;
  std::vector<std::pair<std::uintmax_t, std::filesystem::path>> files;
  for (std::filesystem::directory_iterator at(folder, failed), end; !failed && at != end; at.increment(failed)) {
    const std::string name = platform::pathText(at->path().filename());
    std::error_code unread;
    if (name != kMachineStateFile && !name.starts_with(kReportArchiveFile) && at->is_regular_file(unread)) {
      files.emplace_back(at->file_size(unread), at->path());
    }
  }
  if (failed || files.empty()) {
    error = failed ? failed.message() : "the report's folder is empty";
    return std::nullopt;
  }
  // The smallest first, so one that does not fit is the largest: the clip.
  std::ranges::sort(files);

  const std::string top = platform::pathText(folder.filename()) + "/";
  ZipText zip;
  for (const auto &[size, path] : files) {
    const std::string name = platform::pathText(path.filename());
    if (!isText(path) && zip.size() + size > kMostBytes) {
      lucent::warn("bugreport", "{} is too large for the zip and stays in the folder", name);
      continue;
    }
    std::ifstream in(path, std::ios::binary);
    std::string bytes{std::istreambuf_iterator<char>(in), {}};
    if (!in.is_open() || in.bad()) {
      error = "cannot read " + name;
      return std::nullopt;
    }
    if (isText(path)) {
      bytes = lucent::privacy::anonymise(bytes);
    }
    if (!zip.add(top + name, bytes)) {
      error = "cannot pack " + name;
      return std::nullopt;
    }
  }

  // Under another name until it is whole.
  const std::filesystem::path archive = folder / kReportArchiveFile;
  std::filesystem::path partial = archive;
  partial += ".part";
  const std::string bytes = zip.finish();
  bool written = false;
  {
    std::ofstream out(partial, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    written = !out.fail();
  }
  if (written) {
    std::filesystem::rename(partial, archive, failed);
  }
  if (!written || failed) {
    error = failed ? failed.message() : "the zip could not be written";
    std::filesystem::remove(partial, failed);
    return std::nullopt;
  }
  return archive;
}

void archiveNewestCrash(const std::filesystem::path &root) {
  std::error_code failed;
  std::filesystem::path newest; // the names start with the time
  for (std::filesystem::directory_iterator at(root, failed), end; !failed && at != end; at.increment(failed)) {
    std::error_code unread;
    if (platform::pathText(at->path().filename()).ends_with(kCrashSuffix) && at->path() > newest &&
        std::filesystem::exists(at->path() / lucent::bug_report::kReportFileName, unread)) {
      newest = at->path();
    }
  }
  if (newest.empty() || std::filesystem::exists(newest / kReportArchiveFile, failed)) {
    return;
  }
  std::string error;
  if (const auto archive = archiveReport(newest, error)) {
    lucent::info("crashreport", "the last crash's report is packed: {}", platform::pathText(*archive));
  } else {
    lucent::warn("crashreport", "the last crash's report is not packed: {}", error);
  }
}

} // namespace psx::debug
