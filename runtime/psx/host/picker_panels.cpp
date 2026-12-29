#include "picker_panels.h"

#include "emulated_time.h"
#include "game.h"
#include "game_runtime.h"
#include "image_writer.h"
#include "panel_art.h"
#include "picker_content.h"
#include "render_state.h"
#include "title_catalog.h"
#include "title_session.h"
#include "title_user_file.h"

#include <lucent/log.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <system_error>
#include <utility>

namespace psx::host {
namespace {

using Clock = std::chrono::steady_clock;

// What a selector frame gives to the scenes on their way, so it still ends within its 60 Hz field: with a still
// picture in the selected panel, and beside the scene running there.
constexpr std::chrono::milliseconds kReachTime{10};
constexpr std::chrono::milliseconds kReachTimeBeside{8};
// The first time, with nothing moving on the screen, the scenes get most of every second field.
constexpr std::chrono::milliseconds kReachTimeTogether{30};
// How long the first pictures wait for each other. Past it each is shown as it comes: a slow scene must not leave
// every panel an empty tile, nor a player who picks early one without any picture.
constexpr std::chrono::milliseconds kTogetherWait{3000};
// The first pictures after `Game::reachingScene` are made from frames nothing was drawn for.
constexpr int kStillPresents = 6;
constexpr int kKeptHeight = 1080;

TitleUserFile keptPicture(const TitleIdentity &title) {
  return TitleUserFile(title, "panel-scene.png");
}

void writeKept(const std::filesystem::path &file, const psx::present::ArtImage &picture) {
  const std::filesystem::path pending = std::filesystem::path(file) += ".pending";
  if (!psx::debug::writeImageRgba(pending.string().c_str(), picture.rgba, picture.width, picture.height)) {
    return;
  }
  std::error_code renamed;
  std::filesystem::rename(pending, file, renamed);
  if (renamed) {
    lucent::warn("picker", "cannot replace {}: {}", file.string(), renamed.message());
  }
}

// The still picture a panel starts with: the one its scene left the last time, or its art where there is none.
struct Still {
  std::unique_ptr<PanelArt> kept;
  std::unique_ptr<PanelArt> art;
};

Still readStill(const psx::game::GameRuntime &runtime, const TitleIdentity &title) {
  const std::optional<std::filesystem::path> file = keptPicture(title).path();
  if (runtime.panelScene() && file && std::filesystem::exists(*file)) {
    if (std::optional<psx::debug::RgbaImage> picture = psx::debug::readImageRgba(file->string().c_str())) {
      return {.kept = std::make_unique<PanelArt>(psx::present::ArtImage{
                  .width = picture->width, .height = picture->height, .rgba = std::move(picture->rgba)}),
              .art = nullptr};
    }
  }
  return {.kept = nullptr, .art = PanelArt::read(runtime, title)};
}

} // namespace

PickerPanels::PickerPanels(const TitleCatalog &catalog, const PickerContent &content)
    : catalog_(catalog), content_(content), art_(static_cast<std::size_t>(content.panelCount())),
      shown_(art_.size(), nullptr), kept_(art_.size()), scenes_(art_.size()), live_(art_.size()) {
  const Clock::time_point began = Clock::now();
  // Each from a disc of its own, so they are read side by side.
  std::vector<std::future<Still>> reads;
  for (int panel = 0; panel < content_.panelCount(); ++panel) {
    const TitleAvailability &title = content_.panelTitle(panel);
    reads.push_back(std::async(
        std::launch::async, readStill, std::cref(catalog_.runtime(title.index)), std::cref(*title.identity)));
  }
  for (std::size_t at = 0; at < reads.size(); ++at) {
    Still still = reads[at].get();
    kept_[at] = std::move(still.kept);
    art_[at] = std::move(still.art);
    shown_[at] = art_[at].get();
  }
  lucent::info("picker",
               "every panel's picture read in {} ms",
               std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - began).count());
}

PickerPanels::~PickerPanels() = default;

void PickerPanels::open(SessionServices &services, std::function<void()> shown) {
  services_ = &services;
  onShown_ = std::move(shown);
  together_ = false;
  for (int panel = 0; panel < content_.panelCount(); ++panel) {
    const auto at = static_cast<std::size_t>(panel);
    together_ = together_ || (kept_[at] == nullptr && art_[at] == nullptr &&
                              catalog_.runtime(content_.panelTitle(panel).index).panelScene());
  }
  togetherUntil_ = Clock::now() + kTogetherWait;
  for (int panel = 0; panel < content_.panelCount(); ++panel) {
    show(panel);
  }
}

void PickerPanels::show(int panel) {
  const auto at = static_cast<std::size_t>(panel);
  live_[at].reset();
  if (together_) {
    return;
  }
  if (scenes_[at].picture) {
    live_[at] = scenes_[at].picture;
  } else if (const PanelArt *kept = kept_[at].get()) {
    const psx::game::PanelScene facts = *catalog_.runtime(content_.panelTitle(panel).index).panelScene();
    live_[at] = {.texture = kept->texture(services_->presentation),
                 .size = {kept->width(), kept->height()},
                 .litWidth = facts.litWidth,
                 .litHeight = facts.litHeight};
  }
}

void PickerPanels::keep(int panel) {
  const auto at = static_cast<std::size_t>(panel);
  const std::optional<std::filesystem::path> file = keptPicture(*content_.panelTitle(panel).identity).path();
  std::optional<psx::present::ArtImage> picture = scenes_[at].session->game()->render().presentPicture(kKeptHeight);
  if (!picture) {
    return;
  }
  if (file) {
    writes_.push_back(std::async(std::launch::async, writeKept, *file, *picture));
  }
  kept_[at] = std::make_unique<PanelArt>(std::move(*picture));
}

void PickerPanels::close() {
  if (services_ == nullptr) { // closed when the player picked; the selector's end closes again
    return;
  }
  for (int panel = 0; panel < content_.panelCount(); ++panel) {
    end(panel);
    scenes_[static_cast<std::size_t>(panel)] = {};
    live_[static_cast<std::size_t>(panel)].reset();
  }
  services_ = nullptr;
  onShown_ = {};
}

void PickerPanels::end(int panel) {
  const auto at = static_cast<std::size_t>(panel);
  scenes_[at] = {.ended = true};
  show(panel);
  if (heard_ == panel) {
    heard_ = -1;
  }
}

void PickerPanels::hear(int panel) {
  if (heard_ == panel) {
    return;
  }
  const auto claim = [this](int of, bool claimed) {
    scenes_[static_cast<std::size_t>(of)].session->game()->spu_audio.output().setClaimed(claimed);
  };
  if (heard_ >= 0) {
    claim(heard_, false);
  }
  heard_ = panel;
  if (heard_ >= 0) {
    claim(heard_, true);
  }
}

void PickerPanels::start(int panel) {
  const TitleAvailability &title = content_.panelTitle(panel);
  Scene &scene = scenes_[static_cast<std::size_t>(panel)];
  const std::optional<psx::game::PanelScene> facts = catalog_.runtime(title.index).panelScene();
  const TitleUserFile card(*title.identity, "panel-card.mcr");
  scene.ended = true; // until it runs
  if (!facts || !card.path()) {
    return;
  }
  auto session = std::make_unique<TitleSession>(
      catalog_, title, false, *services_, PanelRun{card.path()->string(), [this, panel, facts = *facts] {
                                                     const auto at = static_cast<std::size_t>(panel);
                                                     psx::render::RenderState &render =
                                                         scenes_[at].session->game()->render();
                                                     if (++scenes_[at].shown >= kStillPresents) {
                                                       scenes_[at].picture = {.texture = render.presentedImage(),
                                                                              .size = render.presentImageSize(),
                                                                              .litWidth = facts.litWidth,
                                                                              .litHeight = facts.litHeight};
                                                       show(panel);
                                                     }
                                                     if (scenes_[at].up) {
                                                       onShown_();
                                                     }
                                                   }});
  if (!session->boot()) {
    return;
  }
  scene.session = std::move(session);
  scene.ended = false;
}

bool PickerPanels::advance(int panel) {
  TitleSession &session = *scenes_[static_cast<std::size_t>(panel)].session;
  session.step();
  if (session.end() == TitleSession::End::Running) {
    return true;
  }
  lucent::info("picker", "{}'s scene ended", content_.panelTitle(panel).identity->displayName);
  end(panel);
  return false;
}

void PickerPanels::reach(int panel) {
  Scene &scene = scenes_[static_cast<std::size_t>(panel)];
  Game &game = *scene.session->game();
  const TitleAvailability &title = content_.panelTitle(panel);
  const psx::game::GameRuntime &runtime = catalog_.runtime(title.index);
  if (!scene.since && runtime.panelSceneShowing(game.core)) {
    scene.since = game.timing.emulatedCpuTicks();
    lucent::info(
        "picker", "{}'s title screen is up after {} field(s)", title.identity->displayName, game.timing.displayField());
  }
  if (scene.since) {
    constexpr std::uint64_t kTicksPerMs = psx::frame::kNominalPsxCpuHz / 1000;
    const bool settled =
        (game.timing.emulatedCpuTicks() - *scene.since) / kTicksPerMs >= runtime.panelScene()->settleMs;
    if (settled) {
      game.reachingScene = false;
      scene.up = scene.shown >= kStillPresents;
      game.posing = !scene.up;
      if (scene.up) {
        keep(panel);
        return;
      }
    }
  }
  advance(panel);
}

bool PickerPanels::step(int selected, bool mayReach) {
  if (selected < 0 || static_cast<std::size_t>(selected) >= scenes_.size()) {
    return false;
  }
  const auto unreached = [this](const Scene &scene) {
    return !scene.up && !scene.ended;
  };
  // The next scene to work on: the selected one, then the others from the left.
  const auto next = [&]() -> std::optional<int> {
    if (unreached(scenes_[static_cast<std::size_t>(selected)])) {
      return selected;
    }
    const auto other = std::ranges::find_if(scenes_, unreached);
    return other == scenes_.end() ? std::nullopt : std::optional(static_cast<int>(other - scenes_.begin()));
  };
  const bool still = std::ranges::none_of(live_, [](const auto &live) {
    return live.has_value();
  });
  const Clock::time_point until = Clock::now() + (still                                            ? kReachTimeTogether
                                                  : scenes_[static_cast<std::size_t>(selected)].up ? kReachTimeBeside
                                                                                                   : kReachTime);
  while (mayReach) {
    const std::optional<int> panel = next();
    if (!panel) {
      break;
    }
    if (scenes_[static_cast<std::size_t>(*panel)].session == nullptr) {
      start(*panel);
    } else {
      reach(*panel);
    }
    if (Clock::now() >= until) {
      break;
    }
  }
  if (together_) {
    const bool all = !next();
    if (!all && Clock::now() < togetherUntil_) {
      return false;
    }
    together_ = false;
    for (int panel = 0; panel < content_.panelCount(); ++panel) {
      show(panel);
    }
    lucent::info("picker", "{}", all ? "every title screen is there" : "the title screens are shown as they come");
  }
  const Scene &scene = scenes_[static_cast<std::size_t>(selected)];
  hear(scene.up ? selected : -1);
  if (!scene.up) {
    return false;
  }
  scene.session->game()->mods.reload(); // the selector's menu writes the settings the scene shows
  return advance(selected);
}

} // namespace psx::host
