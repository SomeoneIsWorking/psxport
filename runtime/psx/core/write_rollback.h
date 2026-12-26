// write_rollback.h — the guest bytes a run overwrote and what they held, so the run can be undone.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <vector>

namespace psx {

// While armed, every store notes the bytes it is about to overwrite; `rollBack` writes them back, newest first,
// and closes the run. A run armed inside another nests: its rollBack puts back only what it wrote, and the outer
// run's still puts back everything. A run may keep host ranges: a store wholly inside one is not put back by that
// run's rollBack, so it reaches the run outside it (or the machine, when no run is left that does not keep it). A run
// may also restore a range whole: its bytes are copied once and put back at rollBack, kept or not, and a store wholly
// inside it is not logged. The log keeps its capacity from run to run.
class WriteRollback {
public:
  [[nodiscard]] bool armed() const {
    return !runs_.empty();
  }
  // Which run is armed, so an owner keeping a value notes it once per run; each nested run has its own.
  [[nodiscard]] std::uint32_t run() const {
    return run_;
  }
  void arm() {
    if (!runs_.empty()) {
      settle(runs_.back());
    }
    runs_.push_back(Run{.entries = entries_.size(),
                        .held = held_.size(),
                        .keeps = keeps_.size(),
                        .wholes = wholes_.size(),
                        .outer = run_});
    run_ = ++opened_;
  }
  // The innermost run leaves the `bytes` at `at` as its stores wrote them.
  void keep(const void *at, std::size_t bytes) {
    const auto begin = reinterpret_cast<std::uintptr_t>(at);
    keeps_.push_back(Range{.begin = begin, .end = begin + bytes});
    runs_.back().sorted = false;
  }
  // The innermost run puts the `bytes` at `at` back whole at rollBack; its stores inside them are not logged.
  void restoreWhole(std::uint8_t *at, std::size_t bytes) {
    wholes_.push_back(Whole{.at = at, .bytes = bytes, .held = held_.size()});
    held_.insert(held_.end(), at, at + bytes);
  }
  // The innermost run keeps nothing after all: its rollBack puts back every byte it wrote.
  void keepNothing() {
    runs_.back().keeping = false;
  }
  // True when every open run keeps the store, so it outlives them all.
  bool note(std::uint8_t *at, std::uint32_t width) {
    return !insideWhole(at, width, runs_.back().wholes, wholes_.size()) && log(at, width);
  }
  void rollBack() {
    const std::size_t inner = runs_.size() - 1;
    const Run run = runs_.back();
    const auto kept = [&](const Entry &entry) {
      const auto begin = reinterpret_cast<std::uintptr_t>(entry.at);
      return keeps(inner, begin, begin + entry.width);
    };
    // A whole range's copy may postdate stores the log holds, so it goes back first.
    for (std::size_t whole = run.wholes; whole < wholes_.size(); ++whole) {
      std::memcpy(wholes_[whole].at, held_.data() + wholes_[whole].held, wholes_[whole].bytes);
    }
    for (std::size_t i = entries_.size(); i-- > run.entries;) {
      if (!kept(entries_[i])) {
        copyBytes(entries_[i].at, entries_[i].old(held_), entries_[i].width);
      }
    }
    if (inner == 0) {
      runs_.clear();
      entries_.clear();
      held_.clear();
      keeps_.clear();
      wholes_.clear();
      return;
    }
    wholes_.resize(run.wholes);
    // What this run kept is still the outer run's to put back; inside the outer run's whole ranges their copy does
    // that, and it is older than these stores.
    const std::size_t outerWholes = runs_[inner - 1].wholes;
    std::size_t entry = run.entries;
    std::size_t held = run.held;
    for (std::size_t i = run.entries; i < entries_.size(); ++i) {
      const Entry moved = entries_[i];
      if (!kept(moved) || insideWhole(moved.at, moved.width, outerWholes, run.wholes)) {
        continue;
      }
      entries_[entry] = moved;
      if (!moved.holdsInline()) {
        std::memmove(held_.data() + held, held_.data() + moved.held, moved.width);
        entries_[entry].held = held;
        held += moved.width;
      }
      ++entry;
    }
    entries_.resize(entry);
    held_.resize(held);
    keeps_.resize(run.keeps);
    runs_.pop_back();
    run_ = run.outer;
  }

private:
  // The newest whole first: a replay restores its packet pools after the scratchpad and stack.
  [[nodiscard]] bool
  insideWhole(const std::uint8_t *at, std::uint32_t width, std::size_t firstWhole, std::size_t endWhole) const {
    for (std::size_t whole = endWhole; whole-- > firstWhole;) {
      if (at >= wholes_[whole].at && at + width <= wholes_[whole].at + wholes_[whole].bytes) {
        return true;
      }
    }
    return false;
  }

  // A guest store is a byte, a halfword or a word; those copy inline, without a call into the C library.
  static void copyBytes(void *to, const void *from, std::uint32_t width) {
    switch (width) {
    case 1:
      std::memcpy(to, from, 1);
      break;
    case 2:
      std::memcpy(to, from, 2);
      break;
    case 4:
      std::memcpy(to, from, 4);
      break;
    default:
      std::memcpy(to, from, width);
      break;
    }
  }

  // Logs a store no whole range holds; true when every open run keeps it.
  bool log(std::uint8_t *at, std::uint32_t width) {
    Entry entry{.at = at, .width = width};
    if (width <= sizeof entry.small) {
      copyBytes(&entry.small, at, width);
    } else {
      entry.held = held_.size();
      held_.insert(held_.end(), at, at + width);
    }
    entries_.push_back(entry);
    if (keeps_.empty()) {
      return false;
    }
    const auto begin = reinterpret_cast<std::uintptr_t>(at);
    for (std::size_t run = runs_.size(); run-- > 0;) {
      if (!keeps(run, begin, begin + width)) {
        return false;
      }
    }
    return true;
  }

  struct Entry {
    std::uint8_t *at = nullptr;
    std::uint32_t width = 0;
    std::uint32_t small = 0; // the old bytes of a store no wider than a word
    std::size_t held = 0;    // else their offset in held_

    [[nodiscard]] bool holdsInline() const {
      return width <= sizeof small;
    }
    [[nodiscard]] const void *old(const std::vector<std::uint8_t> &held) const {
      return holdsInline() ? static_cast<const void *>(&small) : held.data() + this->held;
    }
  };
  struct Range {
    std::uintptr_t begin = 0;
    std::uintptr_t end = 0;
  };
  struct Whole {
    std::uint8_t *at = nullptr;
    std::size_t bytes = 0;
    std::size_t held = 0; // their old bytes' offset in held_
  };
  struct Run {
    std::size_t entries = 0; // the log as the run found it
    std::size_t held = 0;
    std::size_t keeps = 0;  // its kept ranges start here in keeps_
    std::size_t wholes = 0; // its whole ranges start here in wholes_
    std::uint32_t outer = 0;
    bool keeping = true;
    bool sorted = true; // its ranges ordered and merged
  };

  // The run's ranges ordered by start and merged; only the innermost run's can still be unsorted.
  void settle(Run &run) {
    if (run.sorted) {
      return;
    }
    const auto first = keeps_.begin() + static_cast<std::ptrdiff_t>(run.keeps);
    std::sort(first, keeps_.end(), [](const Range &a, const Range &b) {
      return a.begin < b.begin;
    });
    auto out = first;
    for (auto range = first; range != keeps_.end(); ++range) {
      if (out != first && range->begin <= std::prev(out)->end) {
        std::prev(out)->end = std::max(std::prev(out)->end, range->end);
      } else {
        *out++ = *range;
      }
    }
    keeps_.erase(out, keeps_.end());
    run.sorted = true;
  }
  [[nodiscard]] bool keeps(std::size_t index, std::uintptr_t begin, std::uintptr_t end) {
    Run &run = runs_[index];
    if (!run.keeping) {
      return false;
    }
    settle(run);
    const auto first = keeps_.begin() + static_cast<std::ptrdiff_t>(run.keeps);
    const auto last =
        index + 1 < runs_.size() ? keeps_.begin() + static_cast<std::ptrdiff_t>(runs_[index + 1].keeps) : keeps_.end();
    auto range = std::upper_bound(first, last, begin, [](std::uintptr_t at, const Range &r) {
      return at < r.begin;
    });
    return range != first && end <= std::prev(range)->end;
  }

  std::vector<Entry> entries_;
  std::vector<std::uint8_t> held_;
  std::vector<Range> keeps_;
  std::vector<Whole> wholes_;
  std::vector<Run> runs_;
  std::uint32_t run_ = 0;
  std::uint32_t opened_ = 0;
};

} // namespace psx
