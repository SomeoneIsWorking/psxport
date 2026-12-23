#pragma once

namespace psx::host {

// What a release package checks its updates by, written by cmake/product_updates.cmake.
struct UpdateIdentity {
  const char *version;    // MAJOR.MINOR.PATCH
  const char *product;    // the name a signed list gives this title, and its program's name in a .zip
  const char *repository; // OWNER/REPOSITORY on GitHub
  const char *asset;      // this platform's package name, the same in every release
  const char *keys;       // the public keys a release may be signed with, separated by spaces
  const char *marker;     // all of these in one string, which tools/port/product_updates.py reads in a package
};

extern const UpdateIdentity kUpdateIdentity;

} // namespace psx::host
