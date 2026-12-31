// mod_maker.h — a mod made from an author's changed disc: what differs from the original, file by file (plan 0329).
#pragma once

#include "title_catalog.h"

#include <filesystem>
#include <span>

namespace psx::mods {

// Compares the disc `changed` with `original`, which must hold one of `titles`, and writes what is new in it to
// `mod`/disc, with a mod.json to fill in when there is none. Nothing of the original goes into it: what a changed file
// still shares with it is named by its place. Reports in the log; false when it could not be done.
bool makeMod(const std::filesystem::path &original,
             const std::filesystem::path &changed,
             const std::filesystem::path &mod,
             std::span<const psx::host::TitleIdentity> titles);

} // namespace psx::mods
