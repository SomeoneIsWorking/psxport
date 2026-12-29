#include "first_run_setup.h"

#include "image_writer.h"
#include "saved_disc.h"
#include "title_catalog.h"
#include "title_disc.h"
#include "title_selection.h"
#include "ui_assets.h"
#include "watchdog.h"

#include <SDL3/SDL.h>
#include <lucent/log.h>
#include <lucent/platform.h>
#include <setup_ui/setup_ui.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace psx::host {
namespace {

constexpr const char *kRefusedTitle = "This disc cannot be played";

#if defined(__ANDROID__)
// Android's picker answers with a content:// document, and the disc readers need a path, so the image is
// copied into the title's own storage first; its bytes, not this name, say what kind it is.
std::optional<std::filesystem::path> localCopy(const std::filesystem::path &document, const TitleIdentity &title) {
  const std::optional<std::filesystem::path> directory = lucent::platform::user_data_directory(title.slug);
  std::string error = "no user-data directory";
  if (!directory || !lucent::platform::ensure_user_data_directory(*directory, error)) {
    lucent::error("setup", "nowhere to keep the disc image: {}", error);
    return std::nullopt;
  }
  const std::filesystem::path target = *directory / "disc.chd";
  const std::filesystem::path pending = std::filesystem::path(target) += ".pending";
  SDL_IOStream *source = SDL_IOFromFile(document.c_str(), "rb");
  SDL_IOStream *sink = source != nullptr ? SDL_IOFromFile(pending.c_str(), "wb") : nullptr;
  bool copied = source != nullptr && sink != nullptr;
  std::vector<std::byte> block(std::size_t{4} << 20);
  while (copied) {
    const std::size_t read = SDL_ReadIO(source, block.data(), block.size());
    if (read == 0) {
      copied = SDL_GetIOStatus(source) == SDL_IO_STATUS_EOF;
      break;
    }
    copied = SDL_WriteIO(sink, block.data(), read) == read;
  }
  const std::string why = copied ? std::string() : std::string(SDL_GetError());
  if (source != nullptr) {
    SDL_CloseIO(source);
  }
  copied = sink != nullptr && SDL_CloseIO(sink) && copied;
  std::error_code renamed;
  if (copied) {
    std::filesystem::rename(pending, target, renamed);
  }
  if (!copied || renamed) {
    lucent::error("setup",
                  "the disc image could not be copied from {}: {}",
                  document.string(),
                  renamed ? renamed.message() : why);
    std::filesystem::remove(pending, renamed);
    return std::nullopt;
  }
  return target;
}
#endif

// One question for the disc image, asked over the setup page.
class DiscQuestion {
public:
  void ask(setup_ui::View &view) {
    setup_ui::DialogRequest request;
    request.filters = {{.name = "Disc image (CHD, CUE, BIN)", .endings = "chd;cue;bin"},
                       {.name = "All files", .endings = "*"}};
#if defined(__ANDROID__)
    // The page's own list is no use here: an app may not read the player's folders.
    (void)view;
    if (!picker_) {
      picker_.emplace(request);
    }
#else
    view.choose(std::move(request), "Choose disc image");
#endif
  }

  // Once per answer: the image the player chose. An answer without one tells the session why, if there is a reason.
  std::optional<std::filesystem::path>
  take(setup_ui::View &view, setup_ui::Session &session, const TitleIdentity &title) {
#if defined(__ANDROID__)
    using State = setup_ui::SystemDialog::State;
    (void)view;
    const setup_ui::SystemDialog::Answer answer = picker_ ? picker_->answer() : setup_ui::SystemDialog::Answer{};
    if (answer.state == State::Open) {
      return std::nullopt;
    }
    picker_.reset();
    if (answer.state == State::Failed) {
      lucent::warn("setup", "the file picker failed: {}", answer.error);
      session.refuse("The file picker did not open.");
    }
    if (answer.state != State::Chosen) {
      return std::nullopt;
    }
    std::optional<std::filesystem::path> copy = localCopy(answer.paths.front(), title);
    if (!copy) {
      session.refuse("The disc image could not be copied. Is there enough free space?");
    }
    return copy;
#else
    (void)session;
    (void)title;
    const std::optional<std::vector<std::filesystem::path>> chosen = view.take_choice();
    return chosen && !chosen->empty() ? std::optional(chosen->front()) : std::nullopt;
#endif
  }

private:
#if defined(__ANDROID__)
  std::optional<setup_ui::SystemDialog> picker_;
#endif
};

// The version of the game this port plays, as a player looks for it: "US version (SCUS_942.44)".
std::string versionOf(const TitleIdentity &title) {
  const std::string_view serial = title.serial;
  const std::string_view region = serial.starts_with("SCUS") || serial.starts_with("SLUS")   ? "US version "
                                  : serial.starts_with("SCES") || serial.starts_with("SLES") ? "European version "
                                  : serial.starts_with("SCPS") || serial.starts_with("SLPS") ? "Japanese version "
                                                                                             : "";
  return std::string(region) + "(" + std::string(serial) + ")";
}

std::string nameAndVersion(const TitleIdentity &title) {
  return std::string(title.displayName) + ", " + versionOf(title);
}

// What a hidden run would have shown, for a look at the page without a window.
void savePicture(setup_ui::View &view) {
  std::vector<std::uint32_t> pixels;
  int width = 0;
  int height = 0;
  if (!view.capture(pixels, width, height)) {
    return;
  }
  std::vector<std::uint8_t> rgba;
  rgba.reserve(pixels.size() * 4);
  for (const std::uint32_t argb : pixels) {
    for (const int shift : {16, 8, 0, 24}) {
      rgba.push_back(static_cast<std::uint8_t>(argb >> shift));
    }
  }
  std::filesystem::create_directories("scratch/screenshots");
  psx::debug::writeImageRgba("scratch/screenshots/first_run.png", rgba, width, height);
}

// The product's own look, for setup-ui's built-in layout.
setup_ui::Design designOf(const FirstRunPage &page) {
  const auto file = [](const char *name, std::span<const unsigned char> bytes) {
    return setup_ui::DesignFile{.name = name, .bytes = std::string(bytes.begin(), bytes.end())};
  };
  return {.files = {file("picture.png", page.picture), file("emblem.png", page.emblem)},
          .picture = "picture.png",
          .emblem = "emblem.png",
          .picture_align = std::string(page.pictureAlign),
          .accent = std::string(page.accent)};
}

} // namespace

FirstRunSetup::FirstRunSetup(std::span<const TitleIdentity> titles) : titles_(titles) {}

FirstRunSetup::Judgement FirstRunSetup::judge(const std::filesystem::path &image) const {
  Judgement judged{.image = image};
  const std::string file = image.filename().string();
  TitleDisc disc(image);
  if (!disc.opened()) {
    judged.refusal = file + " cannot be read: " + disc.state().refusal();
    return judged;
  }
  std::string wanted;
  for (const TitleIdentity &title : titles_) {
    const SelectionResult selection = selectDiscExecutable(disc.state(), title);
    if (selection) {
      judged.title = &title;
      judged.refusal.clear();
      return judged;
    }
    lucent::info("setup", "{}: {}: {}", file, title.displayName, selection.detail);
    const std::string name = nameAndVersion(title);
    if (title.revision.empty()) {
      wanted += (wanted.empty() ? "" : ", ") + name;
    }
    if (selection.status == SelectionStatus::IdentityMismatch) {
      judged.refusal = file + " holds a changed copy or another version of the game. This port needs " + name + ".";
    }
  }
  if (judged.refusal.empty()) {
    judged.refusal = file + " is not a disc of " + wanted + ".";
  }
  return judged;
}

FirstRunSetup::Outcome FirstRunSetup::run(bool shown) {
  const TitleIdentity &title = titles_.front();
  setup_ui::Config config;
  config.title = title.displayName;
  config.message = "Choose a disc image of the " + versionOf(title) + ".";
  config.hint = "A .chd, .cue or .bin image of the original disc. It is checked before anything is saved.";
  if (!title.discCrc32.empty()) {
    config.hint += "\nThe original disc's data track (.bin, not .chd) has the CRC32 " + std::string(title.discCrc32);
    for (const TitleIdentity &later : titles_.subspan(1)) {
      config.hint += " or " + std::string(later.discCrc32);
    }
    config.hint += ".";
  }
  return show(config, shown);
}

FirstRunSetup::Outcome FirstRunSetup::replace(const Judgement &refused, bool shown) {
  setup_ui::Config config;
  config.title = kRefusedTitle;
  config.message = refused.refusal;
  config.hint = "Choose a .chd, .cue or .bin image of the original disc.";
  for (const TitleIdentity &title : titles_) {
    config.hint += "\n" + nameAndVersion(title);
    if (!title.discCrc32.empty()) {
      config.hint += ", the data track (.bin) has the CRC32 " + std::string(title.discCrc32);
    }
  }
  return show(config, shown);
}

FirstRunSetup::Outcome FirstRunSetup::show(const setup_ui::Config &asked, bool shown) {
  const TitleIdentity &title = titles_.front();
  const std::string name(title.displayName);
  setup_ui::Config config = asked;
  config.footer = "The original game is not included.";
  config.files = {setup_ui::FileSpec{.key = "disc", .name = "", .label = "Game disc"}};
  config.placement = setup_ui::Placement::Adopt;
  config.browse_label = "Choose disc image";
  config.refused_title = kRefusedTitle;
  config.accepted_title = "Disc accepted";
  config.accepted_message = "Getting the game ready.";
  config.details_label = "Show disc details";
  config.details_hide_label = "Hide disc details";

  setup_ui::Session session(config, setup_ui::SessionOptions{}, [this](const std::vector<setup_ui::StagedFile> &files) {
    if (files.size() != 1) {
      return std::string("choose one disc image");
    }
    accepted_ = judge(files.front().path);
    return accepted_.refusal;
  });
  setup_ui::ViewOptions options;
  options.window_title = name + " setup";
  options.offscreen = !shown;
  options.log = [](const std::string &line) {
    lucent::debug("setup", "choosing: {}", line);
  };
  // The shipped face, so every platform draws the same one; setup-ui falls back to a system font.
  psx::ui::AssetSet assets;
  assets.open();
  std::string font;
  if (assets.require("FiraSans-Regular.ttf", font)) {
    options.font_path = font;
  }
  if (assets.require("FiraSans-Bold.ttf", font)) {
    options.bold_font_path = font;
  }
  if (title.firstRunPage != nullptr) {
    options.design = designOf(*title.firstRunPage);
  }
  setup_ui::View view(session, options);
  if (!view.open()) {
    lucent::error("setup", "the {} setup screen could not open: {}", name, view.last_error());
    return Outcome::Unavailable;
  }
  if (!shown) {
    view.frame();
    if (const lucent::Channel channel("setup"); channel) {
      savePicture(view);
    }
    view.close();
    lucent::error("setup",
                  "{} has no disc: set {}PSXPORT_DISC, or leave PSXPORT_SHOW_WINDOW unset to choose one",
                  name,
                  title.discEnvVar != nullptr ? std::string(title.discEnvVar) + " or " : std::string());
    return Outcome::Unavailable;
  }
  // The player may take as long as they like to find the disc.
  psx::platform::Watchdog::suspend();
  const Outcome outcome = choose(session, view);
  psx::platform::Watchdog::resume();
  return outcome;
}

FirstRunSetup::Outcome FirstRunSetup::choose(setup_ui::Session &session, setup_ui::View &view) {
  DiscQuestion question;
  while (view.running()) {
    for (const setup_ui::Request &request : view.poll()) {
      if (request.kind == setup_ui::RequestKind::Browse) {
        question.ask(view);
      } else if (request.kind == setup_ui::RequestKind::Cancel) {
        view.finish();
      }
    }
    if (const std::optional<std::filesystem::path> chosen = question.take(view, session, titles_.front())) {
      // A refusal is shown on the screen by the session.
      std::string refusal;
      session.add_selected({*chosen}, refusal);
    }
    // Judged on arrival, so a refusal is a line on the screen.
    session.validate_if_ready();
    if (session.status() == setup_ui::Status::Accepted) {
      view.frame();
      view.close();
      return SavedDisc(*accepted_.title).save(accepted_.image) ? Outcome::Accepted : Outcome::Unavailable;
    }
    view.frame();
  }
  view.close();
  lucent::info("setup", "{} setup was closed without a disc", titles_.front().displayName);
  return Outcome::Declined;
}

} // namespace psx::host
