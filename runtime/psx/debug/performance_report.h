// psx::debug::PerformanceReport — a bug report's performance: the last two minutes of pictures, the machine, the
// picture settings that decide the cost, and the settings file. Taken on the guest thread, attached from any.
#pragma once

#include "picture_history.h"

#include <lucent/bug_report.h>

#include <string>
#include <vector>

class Core;

namespace psx::debug {

struct PerformanceReport {
  std::vector<PictureTime> pictures;
  std::string machine;
  std::string picture;

  void take(Core &core);
  void attach(lucent::bug_report::Draft &draft) const;
};

// The settings the run has, as a settings file. On the guest thread, which owns them.
void attachSettings(lucent::bug_report::Draft &draft);

} // namespace psx::debug
