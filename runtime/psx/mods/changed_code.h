// changed_code.h — ChangedCode: which guest functions of a loaded file a mod changes (plan 0329).
//
// A title's native stands in for one guest function. Where a mod changes that function, the native would play the
// unchanged one, so the title leaves it out and the guest's own code runs.
#pragma once

#include "disc_edits.h"

#include <cstdint>
#include <string>
#include <vector>

namespace psx::mods {

class ChangedCode {
public:
  ChangedCode() = default;
  // The file `path` whose bytes from `fileAt` lie at guest address `base`; `original` is the whole file as the
  // player's disc has it. `edits` outlives this.
  ChangedCode(const DiscEdits &edits,
              std::string path,
              std::vector<std::uint8_t> original,
              std::uint32_t fileAt,
              std::uint32_t base)
      : edits_(&edits), path_(std::move(path)), original_(std::move(original)), fileAt_(fileAt),
        base_(base & 0x1FFFFFFFu) {}

  // Whether a changed byte lies in the function at `entry`, from its first instruction to its return's delay slot.
  [[nodiscard]] bool function(std::uint32_t entry) const;

private:
  const DiscEdits *edits_ = nullptr; // null: nothing is changed
  std::string path_;
  std::vector<std::uint8_t> original_;
  std::uint32_t fileAt_ = 0;
  std::uint32_t base_ = 0;
};

} // namespace psx::mods
