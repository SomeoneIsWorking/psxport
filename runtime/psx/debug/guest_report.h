// psx::debug::GuestReport — what a bug report carries of the running title: the reference picture, the draw list, the
// owner journal, the pad recording, its card and the machine state. The guest thread takes them into memory; any
// thread writes them into the draft, so a report can be saved while the game runs on.
#pragma once

#include "draw_list_report.h"
#include "rgb24_picture.h"

#include <lucent/bug_report.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class Core;

namespace psx::present {
class FrameRecord;
} // namespace psx::present

namespace psx::debug {

// Fields a capture waits for a sealed frame and its present before it reports without them.
inline constexpr int kReferenceWaitFields = 4;

// `file`, already written into the draft, into its report; a refusal is logged.
void attachOrWarn(lucent::bug_report::Draft &draft,
                  std::string_view file,
                  lucent::bug_report::AttachmentRole role,
                  std::string_view label);

struct GuestReport {
  std::optional<psx::gpu::Rgb24Picture> reference; // the device's drawing of the reported frame
  std::uint64_t sealed = 0;                        // that frame's record
  bool referenceShown = false;                     // the screenshot shows the same frame
  DrawListReport draws;                            // its record
  std::string owners;
  std::vector<std::uint8_t> recording;
  std::uint32_t padFrame = 0;
  std::vector<std::uint8_t> card;
  std::vector<std::uint8_t> state;
  std::string stateError;
  std::string renderPath;

  // Logic frame `record` was sealed: the device has drawn it into its draw area.
  void takeFrame(Core &core, const psx::present::FrameRecord &record);
  // The machine as it stands at a field boundary, and what replays the way to it.
  void takeMachine(Core &core);
  void attach(lucent::bug_report::Draft &draft) const;
};

} // namespace psx::debug
