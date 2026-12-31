#include "machine_state.h"

#include "beetle_device_state.h"
#include "core.h"
#include "device_sections.h"
#include "executable_write_source.h"
#include "fs_util.h"
#include "game.h"
#include "game_runtime.h"
#include "guest_memory_map.h"
#include "invalidation.h"
#include "render_state.h"
#include "replay_frame.h"
#include "timing.h"

#include <lucent/log.h>

#include <algorithm>
#include <span>
#include <string>

namespace psx::state {
namespace {

using psx::platform::BlobReader;
using psx::platform::BlobWriter;

// The envelope ahead of a title's payload: this byte, then the title's own u32 version.
constexpr std::uint8_t kTitleEnvelopeVersion = 1;

struct SectionCodec {
  std::string_view name;
  bool (*write)(Game &, BlobWriter &, std::string &);
  bool (*read)(Game &, BlobReader &, std::string &);
  // A file written before the section existed restores it this way; null when every file carries it.
  void (*absent)(Game &) = nullptr;
};

bool writeBeetle(Game &game, BeetleDevice device, BlobWriter &out, std::string &error) {
  BeetleDeviceState state;
  if (!state.save(game.core, device, error)) {
    return false;
  }
  out.bytes(state.bytesOut());
  return true;
}

constexpr std::uint8_t kSpuLayoutVersion = 1;

// Beetle's SPU stream and the host's run through the current field, which together are the SPU's clock.
bool writeSpu(Game &game, BlobWriter &out, std::string &error) {
  BeetleDeviceState state;
  if (!state.save(game.core, BeetleDevice::Spu, error)) {
    return false;
  }
  out.u8(kSpuLayoutVersion);
  out.blob(state.bytesOut());
  game.spu.saveField(out);
  return true;
}

bool readSpu(Game &game, BlobReader &in, std::string &error) {
  if (!in.expectLayout("beetle.spu", kSpuLayoutVersion, error)) {
    return false;
  }
  std::vector<std::uint8_t> payload;
  if (!in.blob(payload)) {
    return in.decoded("beetle.spu", error);
  }
  BeetleDeviceState state;
  return state.load(game.core, BeetleDevice::Spu, payload, error) && game.spu.loadField(in, error);
}

bool readBeetle(Game &game, BeetleDevice device, BlobReader &in, std::string &error) {
  std::vector<std::uint8_t> payload(in.size());
  in.bytes(payload);
  BeetleDeviceState state;
  return state.load(game.core, device, payload, error);
}

// Captured in this order and restored in reverse, so control and timing are restored last.
constexpr SectionCodec kSections[] = {
    {section::kCpu,
     [](Game &g, BlobWriter &out, std::string &) {
       writeCpuSection(g.core, out);
       return true;
     },
     [](Game &g, BlobReader &in, std::string &error) {
       return readCpuSection(g.core, in, error);
     }},
    {section::kRam,
     [](Game &g, BlobWriter &out, std::string &) {
       writeRamSection(g.core, out);
       return true;
     },
     [](Game &g, BlobReader &in, std::string &error) {
       if (!readRamSection(g.core, in, error)) {
         return false;
       }
       // The scratchpad is already restored; both spans are executable writes once visible.
       g.core.owners.clear();
       notifyExecutableWrite(g.core, {0x00000000u, psx::kMainRamBytes}, psx::cpu::ExecutableWriteSource::Savestate);
       notifyExecutableWrite(g.core,
                             {psx::kScratchpadPhysicalBase, psx::kScratchpadPhysicalBase + psx::kScratchpadBytes},
                             psx::cpu::ExecutableWriteSource::Savestate);
       return true;
     }},
    {section::kImages,
     [](Game &g, BlobWriter &out, std::string &) {
       writeImagesSection(g.core, out);
       return true;
     },
     [](Game &g, BlobReader &in, std::string &error) {
       return readImagesSection(g.core, in, error);
     }},
    {section::kScratchpad,
     [](Game &g, BlobWriter &out, std::string &) {
       writeScratchpadSection(g.core, out);
       return true;
     },
     [](Game &g, BlobReader &in, std::string &error) {
       return readScratchpadSection(g.core, in, error);
     }},
    {section::kGte,
     [](Game &g, BlobWriter &out, std::string &) {
       writeGteSection(g, out);
       return true;
     },
     readGteSection},
    {section::kGpu, writeGpuSection, readGpuSection},
    {section::kBeetleSpu, writeSpu, readSpu},
    {section::kBeetleMdec,
     [](Game &g, BlobWriter &out, std::string &error) {
       return writeBeetle(g, BeetleDevice::Mdec, out, error);
     },
     [](Game &g, BlobReader &in, std::string &error) {
       return readBeetle(g, BeetleDevice::Mdec, in, error);
     }},
    {section::kCdc,
     [](Game &g, BlobWriter &out, std::string &) {
       writeCdcSection(g, out);
       return true;
     },
     readCdcSection},
    {section::kTiming,
     [](Game &g, BlobWriter &out, std::string &) {
       writeTimingSection(g, out);
       return true;
     },
     readTimingSection},
    {section::kDma,
     [](Game &g, BlobWriter &out, std::string &) {
       writeDmaSection(g.core, out);
       return true;
     },
     [](Game &g, BlobReader &in, std::string &error) {
       return readDmaSection(g.core, in, error);
     }},
    {section::kHle,
     [](Game &g, BlobWriter &out, std::string &) {
       writeHleSection(g, out);
       return true;
     },
     readHleSection},
    {section::kSio,
     [](Game &g, BlobWriter &out, std::string &) {
       writeSioSection(g, out);
       return true;
     },
     readSioSection},
    // Restoring the card writes the host card file, so it follows everything else that can refuse.
    {section::kCard,
     [](Game &g, BlobWriter &out, std::string &error) {
       writeCardSection(g, out, error);
       return error.empty();
     },
     [](Game &g, BlobReader &in, std::string &error) {
       return readCardSection(g, in, error, true);
     }},
    {section::kCd,
     [](Game &g, BlobWriter &out, std::string &) {
       writeCdSection(g, out);
       return true;
     },
     readCdSection},
    {section::kTextures,
     [](Game &g, BlobWriter &out, std::string &) {
       g.textureReplacements.save(out);
       return true;
     },
     [](Game &g, BlobReader &in, std::string &error) {
       return g.textureReplacements.load(in, error);
     },
     // States before it hold no live uploads; art applies again from the next upload.
     [](Game &g) {
       g.textureReplacements.forgetUploads();
     }},
};

constexpr bool sectionsMatchRequired() {
  if (std::size(kSections) != section::kRequired.size()) {
    return false;
  }
  for (std::size_t i = 0; i < section::kRequired.size(); i++) {
    if (kSections[i].name != section::kRequired[i]) {
      return false;
    }
  }
  return true;
}
static_assert(sectionsMatchRequired(), "kSections is section::kRequired in order");

// Why a state made with other changes to the disc's files than this machine's cannot be loaded; null when they agree.
std::optional<std::string> otherMods(const StateFile &file, Game &game) {
  const auto section = file.section(section::kMods);
  const std::string made =
      section ? std::string(reinterpret_cast<const char *>(section->data()), section->size()) : std::string();
  if (made == game.playerMods.inMachine()) {
    return std::nullopt;
  }
  std::string names;
  for (std::size_t at = 0; at < made.size();) {
    const std::size_t end = std::min(made.find('\n', at), made.size());
    const std::string line = made.substr(at, end - at);
    names += (names.empty() ? "" : ", ") + line.substr(0, line.rfind(" ["));
    at = end + 1;
  }
  return names.empty() ? std::string("It was made without the mods that are on now")
                       : "It was made with the mods " + names;
}

} // namespace

bool MachineState::fitsMods(std::span<const std::uint8_t> image, std::string &error) {
  StateFile::OpenError openError;
  const auto file = StateFile::open(std::vector<std::uint8_t>(image.begin(), image.end()), openError);
  std::optional<std::string> other = file ? otherMods(*file, mGame) : std::nullopt;
  error = other.value_or(std::string());
  return !other;
}

NativeStatePort *MachineState::titlePort(Game &game) {
  return game.runtime.nativeState(game.core);
}

std::optional<std::vector<std::uint8_t>> MachineState::capture(std::string &error) {
  mGame.render().settle();
  error.clear();
  StateImage image;
  for (const SectionCodec &codec : kSections) {
    BlobWriter blob;
    if (!codec.write(mGame, blob, error)) {
      return std::nullopt;
    }
    if (!image.add(codec.name, blob.bytesOut())) {
      error = "section '" + std::string(codec.name) + "' could not be appended";
      return std::nullopt;
    }
  }
  if (const std::span<const std::uint8_t> window = mGame.core.savedTitleData(); !window.empty()) {
    if (!image.add(section::kTitleData, window)) {
      error = "the title data section could not be appended";
      return std::nullopt;
    }
  }
  if (const std::string mods = mGame.playerMods.inMachine(); !mods.empty()) {
    if (!image.add(section::kMods, std::span(reinterpret_cast<const std::uint8_t *>(mods.data()), mods.size()))) {
      error = "the mods section could not be appended";
      return std::nullopt;
    }
  }
  if (const NativeStatePort *port = titlePort(mGame)) {
    BlobWriter blob;
    blob.u8(kTitleEnvelopeVersion);
    blob.u32(port->version());
    if (!port->save(blob, error)) {
      error = "the title's native state refused to save: " + error;
      return std::nullopt;
    }
    if (!image.add(section::kTitle, blob.bytesOut())) {
      error = "the title section could not be appended";
      return std::nullopt;
    }
  }
  return image.bytes();
}

std::optional<StateOutcome> MachineState::restore(std::span<const std::uint8_t> image, std::string &error, Card card) {
  mGame.render().settle();
  error.clear();
  StateOutcome outcome;
  StateFile::OpenError openError;
  std::vector<std::uint8_t> owned(image.begin(), image.end());
  auto file = StateFile::open(std::move(owned), openError);
  if (!file) {
    error = openError.reason;
    return std::nullopt;
  }
  outcome.sections = file->names();
  outcome.bytes = image.size();

  if (std::optional<std::string> other = otherMods(*file, mGame)) {
    error = std::move(*other);
    return std::nullopt;
  }

  // ---- the title check FIRST, while nothing has been mutated -----------------------------------
  NativeStatePort *port = titlePort(mGame);
  const auto titlePayload = file->titlePayload();
  if (port == nullptr && titlePayload.has_value()) {
    error = "this file carries a title state section and this title declares none "
            "(GameRuntime::nativeState(Core &) returns null); loading it would resume a guest whose "
            "native owners are at their power-on values";
    return std::nullopt;
  }
  if (port != nullptr && !titlePayload.has_value()) {
    error = std::string("this title owns native state (section '") + port->sectionName() + "' version " +
            std::to_string(port->version()) +
            ") and this file carries no title section; loading it "
            "would desync on the first field";
    return std::nullopt;
  }

  // Every required section present, and the title envelope accepted, before anything mutates.
  std::array<std::optional<std::span<const std::uint8_t>>, std::size(kSections)> payloads{};
  for (std::size_t i = 0; i < std::size(kSections); i++) {
    const std::optional<std::span<const std::uint8_t>> found = file->section(kSections[i].name);
    if (!found.has_value() && kSections[i].absent == nullptr) {
      error = "the file carries " + std::to_string(outcome.sections.size()) + " sections and none of them is '" +
              std::string(kSections[i].name) + "', which this machine needs";
      return std::nullopt;
    }
    payloads[i] = found;
  }
  // The checks above leave a title payload exactly when the title has a port.
  if (titlePayload.has_value()) {
    BlobReader title(*titlePayload);
    const std::uint8_t envelope = title.u8();
    const std::uint32_t version = title.u32();
    if (!title.ok() || envelope != kTitleEnvelopeVersion) {
      error = "the title section envelope is " + std::to_string(envelope) + ", this build writes " +
              std::to_string(kTitleEnvelopeVersion);
      return std::nullopt;
    }
    if (version < port->oldestVersion() || version > port->version()) {
      error = std::string("the file's title state is section '") + port->sectionName() + "' version " +
              std::to_string(version) + "; this title reads versions " + std::to_string(port->oldestVersion()) +
              " to " + std::to_string(port->version());
      return std::nullopt;
    }
    if (!port->loadVersion(title, version, error)) {
      error = "the title's native state refused to load: " + error;
      return std::nullopt;
    }
  }
  for (std::size_t i = std::size(kSections); i-- > 0;) {
    if (!payloads[i].has_value()) {
      kSections[i].absent(mGame);
      continue;
    }
    BlobReader in(*payloads[i]);
    const bool read = card == Card::Keep && kSections[i].name == section::kCard
                          ? readCardSection(mGame, in, error, false)
                          : kSections[i].read(mGame, in, error);
    if (!read) {
      return std::nullopt;
    }
  }
  // A file from before the section leaves the window as it stands, and its title makes do with that.
  if (const auto window = file->section(section::kTitleData)) {
    const std::span<std::uint8_t> mapped = mGame.core.savedTitleData();
    std::copy_n(window->begin(), std::min(window->size(), mapped.size()), mapped.begin());
  }
  outcome.fields = mGame.timing.displayField();
  outcome.invalidationRanges = 2;
  Core &core = mGame.core;
  // Every section is in place and nothing below can refuse, so the title adopts what it staged.
  if (port != nullptr) {
    port->restored(core);
  }
  // The guest call that was playing the host's movie is gone, and the fields the movie owes are not the loaded guest's.
  mGame.fmv.abandon();
  // The replay's samples are of the guest the restore replaced.
  if (present::ReplayFrame *replay = mGame.runtime.replayFrame(core)) {
    replay->forget();
  }
  // The latched projection plan is the replaced guest's; frames sealed before the next present stamp their windows
  // from it.
  mGame.render().latchRestoredDisplay();
  outcome.loaded = true;
  return outcome;
}

bool saveToFile(Core &core, const std::string &path, std::string &error) {
  error.clear();
  if (path.empty()) {
    error = "no path given";
    return false;
  }
  MachineState state(*core.game);
  const auto image = state.capture(error);
  if (!image || !Fs::writeFile(path, image->data(), image->size(), error)) {
    return false;
  }
  lucent::info("state",
               "saved {}: {} bytes, {} sections, field {}",
               path,
               image->size(),
               std::size(kSections) + (MachineState::titlePort(*core.game) != nullptr ? 1 : 0),
               core.game->timing.displayField());
  return true;
}

std::optional<StateOutcome> loadFromFile(Core &core, const std::string &path, std::string &error) {
  error.clear();
  if (path.empty()) {
    error = "no path given";
    return std::nullopt;
  }
  const auto bytes = Fs::readFile(path, error);
  if (!bytes) {
    return std::nullopt;
  }
  MachineState state(*core.game);
  auto outcome = state.restore(*bytes, error);
  if (outcome) {
    lucent::info("state",
                 "loaded {}: {} bytes, {} sections, field {}, {} invalidation ranges",
                 path,
                 outcome->bytes,
                 outcome->sections.size(),
                 outcome->fields,
                 outcome->invalidationRanges);
  }
  return outcome;
}

} // namespace psx::state