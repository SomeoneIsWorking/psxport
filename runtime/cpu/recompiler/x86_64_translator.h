// x86_64_translator.h — the x86-64 backend (System V ABI): one scanned guest block to host code.
#pragma once

#include "block_cache.h"
#include "block_scan.h"
#include "code_memory.h"

namespace psx::cpu::recompiler {

// Translates `block` (scanned with no refusal) into `memory`; a null `code` when the mapping has no room for it.
// Every direct exit with no load in flight is a link site (block_cache.h LinkSite).
LinkedCode translateX86_64(const ScannedBlock &block, CodeMemory &memory);
// Points `site` at a block's linked entry, or back at its own unlinked exit.
void patchLinkX86_64(CodeMemory &memory, void *site, const void *linkedEntry);
void unpatchLinkX86_64(CodeMemory &memory, void *site);

} // namespace psx::cpu::recompiler
