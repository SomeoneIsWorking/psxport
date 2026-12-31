#include "guest_report.h"

#include "core.h"
#include "frame_record.h"
#include "fs_util.h"
#include "game.h"
#include "gpu_device.h"
#include "image_writer.h"
#include "machine_state.h"
#include "render_mode.h"
#include "report_archive.h"

#include <lucent/log.h>

#include <filesystem>
#include <span>

namespace psx::debug {

namespace {

using lucent::bug_report::AttachmentRole;

// The report folder's file names. The reproduction command below names them, so they are spelled once.
constexpr const char *kReferenceFile = "psx.png";
constexpr const char *kOwnersFile = "owners.jsonl";
constexpr const char *kDrawsFile = "draws.jsonl";
constexpr const char *kRecordingFile = "repro.pad";
constexpr const char *kCardFile = "memcard.mcr";
constexpr const char *kStateFile = kMachineStateFile.data();

template <class Bytes>
void attachBytes(
    lucent::bug_report::Draft &draft, const char *file, AttachmentRole role, const char *label, const Bytes &bytes) {
  if (bytes.empty()) {
    return;
  }
  std::string error;
  const std::optional<std::filesystem::path> path = draft.path_for(file, error);
  if (!path || !Fs::writeFile(path->string(), bytes.data(), bytes.size(), error)) {
    lucent::warn("bugreport", "{} is not in the report: {}", file, error);
    return;
  }
  attachOrWarn(draft, file, role, label);
}

} // namespace

void attachOrWarn(lucent::bug_report::Draft &draft,
                  std::string_view file,
                  AttachmentRole role,
                  std::string_view label) {
  std::string error;
  if (!draft.attach(file, role, label, error)) {
    lucent::warn("bugreport", "{} is not in the report: {}", file, error);
  }
}

void GuestReport::takeFrame(Core &core, const psx::present::FrameRecord &record) {
  psx::gpu::GpuDevice &device = core.gpuDevice();
  // The table draws into the draw area; the display still shows the previous frame.
  const psx::gpu::DisplayArea display = device.displayArea();
  const psx::gpu::VramPoint origin = device.drawAreaOrigin();
  reference = device.picture({origin.x, origin.y, display.width, display.height}, false);
  sealed = record.sequence();
  draws.capture(core, record);
}

void GuestReport::takeMachine(Core &core) {
  Game &game = *core.game;
  owners = game.ownerJournal.jsonl(core);
  const std::size_t padFrames = game.pad.recordedFrames();
  padFrame = padFrames > 0 ? static_cast<std::uint32_t>(padFrames - 1) : 0u;
  if (padFrames > 0) {
    recording = game.pad.encodedRecording();
  }
  card = game.pad.recordingStartCard();
  if (auto image = psx::state::MachineState(game).capture(stateError)) {
    state = std::move(*image);
  }
  renderPath = psx::present::renderPathName(core.rsub.mode.path());
}

void GuestReport::attach(lucent::bug_report::Draft &draft) const {
  std::string error;
  if (reference && !reference->pixels.empty() && referenceShown) {
    if (const auto path = draft.path_for(kReferenceFile, error);
        path &&
        writeImageRgb24(path->string().c_str(), reference->pixels.data(), reference->width, reference->height)) {
      attachOrWarn(draft, kReferenceFile, AttachmentRole::Reference, "GPU device render of the same frame");
    }
  } else {
    draft.add_fact(
        "Device render",
        lucent::format("not captured (no frame was sealed and shown whole in {} fields)", kReferenceWaitFields));
  }
  attachBytes(
      draft, kOwnersFile, AttachmentRole::Context, "Owner journal: draws with no owner, held intervals", owners);
  if (const auto path = draft.path_for(kDrawsFile, error); path && draws.captured() && draws.write(*path)) {
    attachOrWarn(draft,
                 kDrawsFile,
                 AttachmentRole::Context,
                 "Draw list of the reported frame: every primitive, where it lands in screen.png, who wrote it");
  }
  attachBytes(draft, kRecordingFile, AttachmentRole::Reproduction, "Pad recording from boot", recording);
  attachBytes(draft, kCardFile, AttachmentRole::Reproduction, "Memory card the recording started from", card);
  // A pad replay from boot follows only the build that recorded it; the state reproduces on any build that loads it.
  attachBytes(draft, kStateFile, AttachmentRole::Reproduction, "Machine state at the reported frame", state);
  draft.add_fact("Machine state",
                 state.empty() ? "not captured: " + stateError : "stays in the report's folder; it is not in the zip");
  draft.add_fact("pad frame", std::to_string(padFrame));
  draft.add_fact("render path", renderPath);

  if (!state.empty()) {
    draft.set_reproduction(lucent::bug_report::Reproduction{
        .summary = "Load the machine state saved at the reported frame and run on from it without input; later "
                   "builds keep loading it. The pad recording replays the same session from boot (pad frame " +
                   std::to_string(padFrame) + ") while the boot path is unchanged.",
        .steps =
            {
                "Copy memcard.mcr to a writable place outside the report: the state restores the card it "
                "held at the reported frame into that copy.",
                "Run the title with the variables below. It screenshots the reported scene 30 pad frames after "
                "the load to scratch/screenshots/padshot_30.ppm.",
            },
        .command = std::string("PSXPORT_CARD=<copy of memcard.mcr> PSXPORT_LOAD_STATE=<report>/") + kStateFile +
                   " PSXPORT_PAD_SHOT_AT=30",
    });
  } else if (!recording.empty()) {
    draft.set_reproduction(lucent::bug_report::Reproduction{
        .summary = "Replay the pad recording from boot on the memory card it started from; pad frame " +
                   std::to_string(padFrame) + " is the reported frame.",
        .steps =
            {
                "Copy memcard.mcr to a writable place outside the report: the game writes to its card.",
                "Run the title with the variables below. The replay runs at real speed and screenshots the "
                "reported frame to scratch/screenshots/padshot_" +
                    std::to_string(padFrame) + ".ppm.",
            },
        .command = std::string("PSXPORT_CARD=<copy of memcard.mcr> PSXPORT_PAD_REPLAY=<report>/") + kRecordingFile +
                   " PSXPORT_PAD_SHOT_AT=" + std::to_string(padFrame),
    });
  }
}

} // namespace psx::debug
