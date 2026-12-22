// disc_open.cpp — openDiscImage: which reader a chosen file needs, told from its bytes.
#include "cd_position.h"
#include "chd_image.h"
#include "cue_image.h"
#include "disc.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <string_view>
#include <system_error>
#include <vector>

namespace psx::cd {
namespace {

constexpr std::string_view kChdMagic = "MComprHD";
constexpr std::array<std::uint8_t, 12> kSectorSync{
    0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
constexpr std::size_t kSheetScanBytes = 4096;
// An ISO9660 volume descriptor's name, where a 2048-byte-sector image holds it.
constexpr std::streamoff kIsoNameOffset = 16 * static_cast<std::streamoff>(kDataSectorBytes) + 1;
constexpr std::string_view kIsoName = "CD001";

bool looksLikeSheet(std::string_view text) {
  const auto holds = [text](std::string_view upper) {
    return std::search(text.begin(), text.end(), upper.begin(), upper.end(), [](char have, char want) {
             return (have >= 'a' && have <= 'z' ? static_cast<char>(have - ('a' - 'A')) : have) == want;
           }) != text.end();
  };
  return text.find('\0') == std::string_view::npos && holds("FILE") && holds("TRACK");
}

} // namespace

std::unique_ptr<DiscImage> openDiscImage(const std::filesystem::path &path, std::string &error) {
  std::ifstream in(path, std::ios::binary);
  std::vector<char> head(kSheetScanBytes);
  in.read(head.data(), static_cast<std::streamsize>(head.size()));
  head.resize(static_cast<std::size_t>(std::max<std::streamsize>(in.gcount(), 0)));
  if (head.empty()) {
    error = "the file cannot be read";
    return nullptr;
  }
  const std::string_view text(head.data(), head.size());
  if (text.starts_with(kChdMagic)) {
    return ChdImage::open(path, error);
  }
  if (head.size() >= kSectorSync.size() &&
      std::equal(kSectorSync.begin(), kSectorSync.end(), head.begin(), [](std::uint8_t want, char have) {
        return static_cast<std::uint8_t>(have) == want;
      })) {
    // The sheet beside it knows the disc's other tracks. One that does not open leaves the .bin's own data track.
    std::error_code ec;
    for (const char *extension : {".cue", ".CUE"}) {
      std::filesystem::path sheet = path;
      sheet.replace_extension(extension);
      std::string ignored;
      if (std::filesystem::is_regular_file(sheet, ec)) {
        if (std::unique_ptr<DiscImage> image = CueImage::openSheet(sheet, ignored)) {
          return image;
        }
      }
    }
    return CueImage::openBin(path, error);
  }
  if (looksLikeSheet(text)) {
    return CueImage::openSheet(path, error);
  }
  std::array<char, kIsoName.size()> name{};
  in.clear();
  in.seekg(kIsoNameOffset);
  in.read(name.data(), static_cast<std::streamsize>(name.size()));
  error = in && std::string_view(name.data(), name.size()) == kIsoName
              ? "an .iso leaves out the disc's music and movie data; use a .bin/.cue or .chd image"
              : "it is not a CHD, a cue sheet or a raw .bin disc image";
  return nullptr;
}

} // namespace psx::cd
