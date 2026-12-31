#include "quiet_report.h"

#include "config_vars.h"
#include "core.h"
#include "display_presenter.h"
#include "frame_record.h"
#include "game.h"
#include "image_writer.h"
#include "path_text.h"
#include "present_clip.h"
#include "render.h"
#include "render_state.h"
#include "report_archive.h"
#include "report_endpoint.h"

#include <SDL3/SDL_thread.h>
#include <lucent/cvar.hpp>
#include <lucent/log.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <utility>

namespace psx::debug {

namespace {

using lucent::bug_report::AttachmentRole;
using Clock = std::chrono::steady_clock;

constexpr const char *kScreenFile = "screen.png";
constexpr const char *kClipFile = "motion.png";
constexpr const char *kPresentsFile = "presents.jsonl";
constexpr const char *kSettingsFile = "settings.ini";
constexpr const char *kLogFile = "log.txt";
constexpr std::streamoff kLogTailBytes = 2 << 20;

// Fields without the presents asked for before the report goes out with those it has: a movie and the title selector
// announce none.
constexpr int kPresentWaitFields = 120;

double milliseconds(Clock::duration time) {
  return std::chrono::duration<double, std::milli>(time).count();
}

// Adds the time until its end to the report's cost.
class Cost {
public:
  Cost(const char *step, Clock::duration &longest, Clock::duration &spent)
      : step_(step), longest_(longest), spent_(spent) {}
  ~Cost() {
    const Clock::duration time = Clock::now() - began_;
    longest_ = std::max(longest_, time);
    spent_ += time;
    lucent::debug("bugreport", "{}: {:.1f} ms", step_, milliseconds(time));
  }
  Cost(const Cost &) = delete;
  Cost &operator=(const Cost &) = delete;

private:
  const char *step_;
  Clock::duration &longest_;
  Clock::duration &spent_;
  Clock::time_point began_ = Clock::now();
};

std::string presentFile(std::size_t index) {
  return lucent::format("present_{:03}.png", index);
}

std::string logTail() {
  std::ifstream in(psx::config::log_file(), std::ios::binary | std::ios::ate);
  if (!in) {
    return {};
  }
  const std::streamoff size = in.tellg();
  in.seekg(std::max<std::streamoff>(0, size - kLogTailBytes));
  return {std::istreambuf_iterator<char>(in), {}};
}

// Everything of one report, in memory.
struct Taken {
  lucent::bug_report::Draft draft;
  psx::render::Captures pictures;
  std::vector<std::string> presents;
  std::optional<std::size_t> screen;
  bool title = false;
  GuestReport guest;

  void attachPresents() {
    std::string error;
    std::string lines;
    for (std::size_t i = 0; i < pictures.presents.size(); ++i) {
      const std::vector<std::uint8_t> &picture = pictures.presents[i];
      const std::string file = presentFile(i);
      const auto path = draft.path_for(file, error);
      if (picture.empty() || !path) {
        continue;
      }
      const std::string name = path->string();
      psx::render::writePresentShot("bugreport", name.c_str(), picture.data(), pictures.size, pictures.bgra);
      attachOrWarn(draft, file, AttachmentRole::Context, "A present, in order");
      lines += presents[i] + '\n';
      if (i == screen.value_or(0)) {
        std::error_code failed;
        if (const auto shot = draft.path_for(kScreenFile, error);
            shot && std::filesystem::copy_file(*path, *shot, failed)) {
          attachOrWarn(draft, kScreenFile, AttachmentRole::Screenshot, "On screen");
        }
      }
    }
    if (const auto path = draft.path_for(kPresentsFile, error); path && !lines.empty()) {
      std::ofstream(*path, std::ios::binary) << lines;
      attachOrWarn(draft, kPresentsFile, AttachmentRole::Context, "When each present was shown and what it shows");
    }
    std::vector<std::uint8_t> frames;
    for (const std::vector<std::uint8_t> &piece : pictures.clip) {
      frames.insert(frames.end(), piece.begin(), piece.end());
    }
    if (const auto path = draft.path_for(kClipFile, error); path && !frames.empty() &&
                                                            writeAnimationRgba(path->string().c_str(),
                                                                               frames,
                                                                               psx::render::PresentClip::kSize.width,
                                                                               psx::render::PresentClip::kSize.height,
                                                                               pictures.clipDelaysMs)) {
      attachOrWarn(draft, kClipFile, AttachmentRole::Screenshot, "The last second of presents before the report");
    }
  }

  // The answer for the endpoint.
  std::string save() {
    attachPresents();
    if (title) {
      guest.attach(draft);
    }
    std::string error;
    if (const std::string log = logTail(); !log.empty()) {
      draft.attach_text(kLogFile, AttachmentRole::Context, "The end of the run's log", log, error);
    }
    const auto folder = draft.commit(
        {.summary = "asked for from outside the game",
         .description = "Saved while the game ran on, for a program of the same user. present_*.png are the presents "
                        "from the request on; presents.jsonl says when each was shown."},
        error);
    if (!folder) {
      return "refused the report was not saved: " + error;
    }
    if (!archiveReport(*folder, error)) {
      lucent::warn("bugreport", "the report has no zip: {}", error);
    }
    return lucent::format(
        "saved {} {}", pictures.presents.size(), psx::platform::pathText(std::filesystem::absolute(*folder)));
  }
};

} // namespace

QuietReport::~QuietReport() {
  if (mDraft) {
    ReportEndpoint::process().reply("refused the game ended first");
  }
}

void QuietReport::begin(Core &core, lucent::bug_report::Draft draft, int presents) {
  mLongest = mSpent = {};
  const Cost cost("begin", mLongest, mSpent);
  Game &game = *core.game;
  mDraft = std::move(draft);
  const psx::render::PixelSize size = game.render().presentImageSize();
  const std::size_t bytes = static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height) * 4;
  mWanted = static_cast<int>(std::clamp<std::size_t>(kMostPictureBytes / std::max<std::size_t>(bytes, 1), 1, presents));
  mPresents.clear();
  mScreen.reset();
  mBegan = Clock::now();
  mFields = 0;
  mMachineTaken = false;
  mGuest = {};
  mDraft->add_fact("present frame", std::to_string(game.display.frame()));
  mDraft->add_fact("build", game.buildIdentity);
  std::string error;
  if (const auto path = mDraft->path_for(kSettingsFile, error);
      path && lucent::cvar::save_file(path->string().c_str())) {
    attachOrWarn(*mDraft, kSettingsFile, AttachmentRole::Reproduction, "Settings at the report");
  }
  mClipLeft = game.render().beginClipCapture();
}

void QuietReport::frameSealed(Core &core, const psx::present::FrameRecord &record) {
  if (mDraft && !mGuest.reference) {
    const Cost cost("frame", mLongest, mSpent);
    mGuest.takeFrame(core, record);
  }
}

void QuietReport::presented(Core &core, const psx::present::PresentNote &note) {
  if (!mDraft || (std::cmp_greater_equal(mPresents.size(), mWanted) && (mScreen || mMachineTaken))) {
    return;
  }
  const Cost cost("present", mLongest, mSpent);
  const double at = milliseconds(Clock::now() - mBegan);
  if (!core.game->render().capturePresent()) {
    return;
  }
  if (!mScreen && mGuest.reference && note.shown == mGuest.sealed && !note.from) {
    mScreen = mPresents.size();
    mGuest.referenceShown = true;
    mGuest.draws.place(core.game->render().placement());
  }
  // `shown` and `from` count logic frames (the records of draws.jsonl); an in-between lies `t` of the way.
  mPresents.push_back(
      lucent::format("{{\"file\":\"{}\",\"at_ms\":{:.3f},\"shown\":{},\"from\":{},\"t\":{},\"cut\":{},\"logic\":{}}}",
                     presentFile(mPresents.size()),
                     at,
                     note.shown ? std::to_string(*note.shown) : "null",
                     note.from ? std::to_string(*note.from) : "null",
                     note.t,
                     note.cut,
                     note.logic));
}

void QuietReport::atFieldBoundary(Core &core) {
  if (!mDraft) {
    if (mWriting.valid() && mWriting.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
      mWriting.get();
    }
    return;
  }
  ++mFields;
  if (mClipLeft) {
    const Cost cost("clip", mLongest, mSpent);
    mClipLeft = core.game->render().captureClipPiece();
  }
  if (!mMachineTaken) {
    if (mScreen || mFields >= kReferenceWaitFields) {
      takeMachine(core);
    }
    return;
  }
  if (std::cmp_less(mPresents.size(), mWanted) && mFields < mWanted + kPresentWaitFields) {
    return;
  }
  if (mPresents.empty() && core.game->render().capturePresent()) {
    mPresents.push_back(lucent::format("{{\"file\":\"{}\"}}", presentFile(0)));
    return;
  }
  if (!mClipLeft && core.game->render().capturesReady()) {
    write(core);
  }
}

void QuietReport::takeMachine(Core &core) {
  const Cost cost("machine", mLongest, mSpent);
  mMachineTaken = true;
  // The selector runs no guest.
  if (core.game->title != nullptr) {
    mGuest.takeMachine(core);
  }
}

void QuietReport::write(Core &core) {
  auto taken = std::make_shared<Taken>(Taken{.draft = std::move(*mDraft),
                                             .pictures = core.game->render().takeCaptures(),
                                             .presents = std::move(mPresents),
                                             .screen = mScreen,
                                             .title = core.game->title != nullptr,
                                             .guest = std::move(mGuest)});
  mDraft.reset();
  lucent::info(
      "bugreport",
      "a report was asked for from outside: {} presents; the game's thread gave it {:.1f} ms in all, {:.1f} ms "
      "at most at once",
      taken->pictures.presents.size(),
      milliseconds(mSpent),
      milliseconds(mLongest));
  mWriting = std::async(std::launch::async, [taken = std::move(taken)] {
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    std::string answer = taken->save();
    lucent::info("bugreport", "{}", answer);
    ReportEndpoint::process().reply(std::move(answer));
  });
}

} // namespace psx::debug
