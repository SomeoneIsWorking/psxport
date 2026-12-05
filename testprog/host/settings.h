// settings.h — the test program's launch knobs, read once through the CVar registry.
#pragma once

#include <cstdint>
#include <optional>

namespace psx::testprog {

class Settings {
public:
  // Snapshot of the title's CVars; aborts on a scene name kSceneNames does not hold.
  static Settings fromCVars();

  std::optional<std::uint32_t> scene; // PSXPORT_TESTPROG_SCENE: the scene from the first frame
};

} // namespace psx::testprog
