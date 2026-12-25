// visible_lines.h — the lines of the television's scanout window a title's picture fills.
#pragma once

namespace psx::present {

// Lines of one field, counted from the window's first; the title leaves the others black, where a television's edge hid
// them. A count of 0 is the whole window.
struct VisibleLines {
  int top = 0;
  int count = 0;
};

} // namespace psx::present
