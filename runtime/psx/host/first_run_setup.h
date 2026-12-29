#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

namespace setup_ui {
struct Config;
class Session;
class View;
} // namespace setup_ui

namespace psx::host {

struct TitleIdentity;

// The screen that asks the player for a disc image (shared setup-ui): when no key or saved choice names one, and when
// the one the program was started with cannot be played. An accepted image is remembered through SavedDisc.
class FirstRunSetup {
public:
  enum class Outcome : std::uint8_t {
    Accepted,    // the player chose this title's disc and it was saved
    Declined,    // the player closed the screen
    Unavailable, // the window is not shown, or the screen could not open
  };

  // A disc image and the title whose boot executable it holds, or no title and why not, in words for the player.
  struct Judgement {
    const TitleIdentity *title = nullptr;
    std::filesystem::path image;
    std::string refusal;
  };

  // A disc of any of `titles` will do; run() asks for the first, so for that it takes one title's revisions. They
  // outlive this.
  explicit FirstRunSetup(std::span<const TitleIdentity> titles);

  Judgement judge(const std::filesystem::path &image) const;
  // Shown: the screen until the player accepts or declines. Hidden: one offscreen frame and a
  // refusal naming the disc key, so a tool run never waits on a player.
  Outcome run(bool shown);
  // The same screen, headed by why `refused` cannot be played.
  Outcome replace(const Judgement &refused, bool shown);
  // The disc the player chose, once Accepted.
  const Judgement &accepted() const {
    return accepted_;
  }

private:
  Outcome show(const setup_ui::Config &config, bool shown);
  // The open screen until the player accepts or declines.
  Outcome choose(setup_ui::Session &session, setup_ui::View &view);

  std::span<const TitleIdentity> titles_;
  Judgement accepted_;
};

} // namespace psx::host
