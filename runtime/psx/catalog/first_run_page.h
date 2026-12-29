// first_run_page.h — psx::host::FirstRunPage: the look of a product's first-run screen (setup-ui's docs/design.md),
// drawn for the port and compiled in by psxport_add_first_run_page() (cmake/first_run_page.cmake).
#pragma once

#include <span>
#include <string_view>

namespace psx::host {

struct FirstRunPage {
  std::span<const unsigned char> picture; // PNG, fills the screen
  std::span<const unsigned char> emblem;  // PNG, beside the words
  std::string_view accent;                // "#rrggbb": the filled button and the progress bar
  std::string_view pictureAlign;          // which part of the picture stays in sight, as RCSS has it
};

// The product's one page, which every title of a collection names in its TitleIdentity.
extern const FirstRunPage productFirstRunPage;

} // namespace psx::host
