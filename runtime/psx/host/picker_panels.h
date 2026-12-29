// The selector's panels: each title's picture, and the title screens that run in those that are scenes, behind the
// picture each left the last time.
#pragma once

#include "picker_panes.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace psx::host {

class PanelArt;
class PickerContent;
class TitleCatalog;
class TitleSession;
struct SessionServices;

class PickerPanels {
public:
  // `catalog` and `content` outlive this. Reads every panel's picture: the one its scene left, or its art.
  PickerPanels(const TitleCatalog &catalog, const PickerContent &content);
  ~PickerPanels();
  PickerPanels(const PickerPanels &) = delete;
  PickerPanels &operator=(const PickerPanels &) = delete;

  // One entry per panel: its art, null for a panel with none; its scene's picture, or the one kept from the last time.
  // The first time there is none: a panel with art shows that until its scene's picture is there, and scenes without
  // art come together, or one by one when that takes seconds.
  std::span<const PanelArt *const> art() const {
    return shown_;
  }
  std::span<const std::optional<PickerPanes::Live>> live() const {
    return live_;
  }
  // The selector is up: scenes may run. `shown` is called at each of the running scene's presents.
  void open(SessionServices &services, std::function<void()> shown);
  // Ends every scene.
  void close();
  // Works for a few milliseconds on the scenes not up yet, the selected one first, when it `mayReach`; then runs
  // `selected`'s scene for one step if it is up. False when no scene paced this step.
  bool step(int selected, bool mayReach);

private:
  struct Scene {
    std::unique_ptr<TitleSession> session;
    bool up = false;                          // its title screen is there and it runs as the player would see it
    std::optional<std::uint64_t> since;       // the guest tick its title screen came at
    int shown = 0;                            // its presents
    std::optional<PickerPanes::Live> picture; // the latest, once they are whole
    bool ended = false;                       // it has none, it could not start or it stopped
  };
  void start(int panel);
  // One step of a scene; false when it ended with it.
  bool advance(int panel);
  // One step on the way to the title screen, and on to where it stands as the kept picture shows it.
  void reach(int panel);
  // What the panel shows of its scene.
  void show(int panel);
  // Keeps the panel's picture for the next time.
  void keep(int panel);
  void hear(int panel);
  void end(int panel);

  const TitleCatalog &catalog_;
  const PickerContent &content_;
  std::vector<std::unique_ptr<PanelArt>> art_;
  std::vector<const PanelArt *> shown_;
  std::vector<std::unique_ptr<PanelArt>> kept_; // each scene's picture from the last time, null for none
  std::vector<Scene> scenes_;
  std::vector<std::optional<PickerPanes::Live>> live_;
  SessionServices *services_ = nullptr; // while open
  std::function<void()> onShown_;
  bool together_ = false;                               // the scenes' pictures wait for each other
  std::chrono::steady_clock::time_point togetherUntil_; // no longer than this
  std::vector<std::future<void>> writes_;               // kept pictures on their way to the disk
  int heard_ = -1;                                      // the panel whose scene has the speakers
};

} // namespace psx::host
