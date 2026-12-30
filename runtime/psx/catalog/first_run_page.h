// first_run_page.h — psx::host::FirstRunPage: the look of a product's first-run screen (setup-ui's docs/design.md),
// drawn for the port and compiled in by psxport_add_first_run_page() (cmake/first_run_page.cmake).
#pragma once

#include <span>

namespace psx::host {

struct FirstRunPage {
  std::span<const unsigned char> picture; // PNG, faint, behind the words
};

// The product's one page, which every title of a collection names in its TitleIdentity.
extern const FirstRunPage productFirstRunPage;

} // namespace psx::host
