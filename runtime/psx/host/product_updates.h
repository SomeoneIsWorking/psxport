// The product's updates as the menu and the sessions see them (plan 0273). Only a release package of a title that
// declares updates has any; every other build passes null.
#pragma once

#include <string>

namespace psx::host {

struct UpdateNotice {
  std::string headline; // one quiet line for the open menu; empty while there is nothing to say
  std::string action;   // what the menu's update row does now, or how far it is
  std::string details;  // what is new, or why something failed; several lines
};

class ProductUpdates {
public:
  virtual ~ProductUpdates() = default;
  // Once per step of a session or the selector: the program works, and the automatic check starts.
  virtual void follow() = 0;
  virtual UpdateNotice notice() const = 0;
  // The player pressed the update row. True when the program has to close now, to come back as the new version.
  virtual bool press() = 0;
};

} // namespace psx::host
