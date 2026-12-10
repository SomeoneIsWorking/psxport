// draw_list_cycle.h — a linked draw list that revisits a node: refused before the GPU sees it when the console would
// never leave it, and the cycle check every linked draw-list walk uses.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class Core;

namespace psx::gpu {

// Latches the presentation device off with the cycle as its fault, so nothing more reaches the GPU and the session
// ends at its next step with the player told. `node` is the revisited node, `refuser` the walk as file:function. The
// caller ends its walk.
void refuseDrawListCycle(Core &core, std::uint32_t node, std::string_view refuser, std::string_view detail);

// The guest code that last stored the word at `address`, as a refusal's detail names it.
std::string guestWriterOf(const Core &core, std::uint32_t address);

// Where a DrawOTag walk met a node it had entered: `from` links back to `node` after `nodesEntered` nodes.
struct DrawListCycle {
  std::uint32_t from = 0;
  std::uint32_t node = 0;
  int nodesEntered = 0;
};

// The console's DMA2 loops on a cycle while the CPU runs on, and leaves it when the guest rewrites a link of the loop
// (Tekken 3 draws a fighter's prelinked shadow template twice on its round-reset frame and rewrites the template's
// first link two frames later). A cycle the guest never repairs hangs the console: the table's next walk meets one
// again.
class DrawListCycles {
public:
  // The walk of the table at `root` ended, at `cycle` when it ended at a revisit. True when that table's previous
  // walk ended at a revisit too.
  bool walked(std::uint32_t root, const std::optional<DrawListCycle> &cycle);

private:
  std::vector<std::uint32_t> cycledRoots_;
};

// Brent's check over one linked walk: a revisited node is reported within two laps of the cycle, with no memory.
class LinkCycleCheck {
public:
  // False when `node` closes a cycle.
  bool enter(std::uint32_t node) {
    if (node == anchor_) {
      return false;
    }
    if (++steps_ == lap_) {
      anchor_ = node;
      lap_ <<= 1u;
      steps_ = 0;
    }
    return true;
  }

private:
  // Never a node: nodes are word-aligned.
  static constexpr std::uint32_t kNoAnchor = 0xFFFFFFFFu;
  std::uint32_t anchor_ = kNoAnchor;
  std::uint64_t lap_ = 1;
  std::uint64_t steps_ = 0;
};

} // namespace psx::gpu
