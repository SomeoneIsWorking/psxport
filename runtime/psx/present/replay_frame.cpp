#include "replay_frame.h"

#include "core.h"
#include "emit_memory.h"
#include "game.h"
#include "gpu_device.h"
#include "guest_redraw.h"
#include "guest_widescreen_projection.h"
#include "outline_text.h"
#include "packet_chains.h"
#include "side_effect_journal.h"

#include <lucent/log.h>

#include <algorithm>
#include <utility>
#include <variant>

namespace psx::present {

ReplayFrame::ReplayFrame(const ReplaySection &section,
                         std::span<const MotionTrack> tracks,
                         std::span<MotionSource *const> sources,
                         const PaletteCycles *cycles,
                         ShadowAim *shadows)
    : section_(section), motion_(tracks, sources), cycles_(cycles), shadows_(shadows) {}

void ReplayFrame::castShadows(Core &core, float t) {
  core.shadowScenes.setCurrent(std::nullopt);
  if (shadows_ == nullptr) {
    return;
  }
  if (std::optional<ShadowScene> placed = shadows_->scene(core)) {
    core.shadowScenes.setCurrent(core.shadowScenes.add(std::move(*placed)));
    return;
  }
  std::optional<ShadowLight> aimed;
  bool drawn = false;
  {
    GuestRedraw light(core);
    aimed = shadows_->aim(core, light);
    if (aimed) {
      const ShadowScenes::Lighting lighting(core.shadowScenes);
      drawn = drawSection(core, light, t, light_);
    }
  }
  if (!aimed) {
    return;
  }
  ShadowScene scene{.light = *aimed};
  lightDecoded_.clear();
  if (drawn && gpu::decodePackets(light_.words, light_.places, light_.packets, RecordDrawState{}, lightDecoded_)) {
    scene.casters = shadowCasters(lightDecoded_);
  } else {
    lucent::warn("shadow", "the draw section from the light at t={} drew nothing readable; it casts no shadows", t);
  }
  const std::size_t casters = scene.casters.size();
  const SceneCamera camera = scene.light.camera;
  const std::uint32_t id = core.shadowScenes.add(std::move(scene));
  lucent::debug("shadow",
                "scene {} at t={}: {} casters, light T ({:.0f},{:.0f},{:.0f}) focal {} centre ({},{})",
                id,
                t,
                casters,
                camera.translation[0],
                camera.translation[1],
                camera.translation[2],
                camera.focal,
                camera.centreX,
                camera.centreY);
  core.shadowScenes.setCurrent(id);
}

void ReplayFrame::beforeDraw(Core &core) {
  if (shadows_ != nullptr) {
    const GpuPerf::PhaseScope phase(core.game->perf, GpuPerf::Phase::Replay);
    castShadows(core, 1.0F);
  }
  const std::optional<std::uint32_t> drawnScene = core.shadowScenes.current();
  // The real draw follows and shades against the scene drawn for it.
  const auto restore_scene = [&core, drawnScene] {
    core.shadowScenes.setCurrent(drawnScene);
  };
  // Without fps60, or while the game runs faster, no in-between is presented.
  if (core.game->mods.fps60 == 0 || core.game->speed.faster()) {
    forget();
    return;
  }
  const GpuPerf::PhaseScope phase(core.game->perf, GpuPerf::Phase::Replay);
  pending_.set.ran = true;
  const auto field = static_cast<std::uint32_t>(core.game->timing.displayField());
  if (section_.submitsAfterWait()) {
    pending_.entryField = field;
  } else {
    core.gpuDevice().noteSectionEntry(field);
  }
  const std::optional<std::uint32_t> previous = std::exchange(sampledField_, field);
  motion_.sample(core);
  pending_.ready = false;
  // The interval this sample ends, in fields from the last sample: the spacing of the two records' draw entries.
  const std::uint32_t spacing = previous && field > *previous ? field - *previous : 0u;
  if (!motion_.paired() || spacing < 2u || spacing - 1u > static_cast<std::uint32_t>(kMaxInBetweens)) {
    return;
  }
  const auto fields = static_cast<int>(spacing);
  pending_.set.fields = fields;
  pending_.set.cycles.sample(core, cycles_);
  pending_.set.captures.resize(static_cast<std::size_t>(fields - 1));
  for (int k = 1; k < fields; ++k) {
    const float t = static_cast<float>(k) / static_cast<float>(fields);
    if (!replay(core, t, pending_.set.captures[static_cast<std::size_t>(k - 1)])) {
      restore_scene();
      ++refused_;
      motion_.settle(false);
      lucent::warn("replay", "the draw section's replay at {}/{} refused; the interval is shown as drawn", k, fields);
      return;
    }
  }
  restore_scene();
  ++replayed_;
  replayedInBetweens_ += static_cast<std::uint64_t>(fields - 1);
  motion_.settle(true);
  pending_.ready = true;
}

void ReplayFrame::forget() {
  motion_.forget();
  pending_.ready = false;
}

void ReplayFrame::relink(std::uint32_t head) {
  if (!replaying_) {
    lucent::error("replay", "chain 0x{:08X} relinked outside a replay", head);
    std::abort();
  }
  relinking_.push_back(head);
}

bool ReplayFrame::replay(Core &core, float t, Capture &capture) {
  GuestRedraw redraw(core);
  try {
    motion_.write(redraw, t);
    castShadows(core, t);
  } catch (const cpu::DiscardedRunTouchedDevice &) {
    // A title's motion followed a stray pointer to a device, in data its game was replacing.
    lucent::warn("replay", "the moved inputs reached a device; no in-between");
    return false;
  }
  if (!drawSection(core, redraw, t, capture)) {
    return false;
  }
  layer(core, capture);
  return true;
}

void ReplayFrame::layer(Core &core, Capture &capture) {
  capture.windows = frameWindows(core);
  capture.uiPackets.clear();
  capture.glyphPackets.clear();
  const OutlineGlyphs *glyphs = !core.runtime.outlineFonts(core).empty() ? core.runtime.outlineGlyphs(core) : nullptr;
  for (const gpu::CapturedPacket &packet : capture.packets) {
    if (cropShowsUi(core, packet.address)) {
      capture.uiPackets.push_back(packet.address);
    }
    if (const std::optional<std::uint8_t> font = glyphs != nullptr ? glyphs->glyphFont(packet.address) : std::nullopt) {
      capture.glyphPackets.emplace_back(packet.address, *font);
    }
  }
  std::ranges::sort(capture.uiPackets);
  std::ranges::sort(capture.glyphPackets);
}

bool ReplayFrame::drawSection(Core &core, GuestRedraw &redraw, float t, Capture &capture) {
  replaying_ = t;
  relinking_.clear();
  for (const GuestSpan &range : section_.packetRanges()) {
    redraw.restoreWhole(range);
  }
  const std::optional<std::uint32_t> head = section_.draw(core, redraw);
  replaying_.reset();
  // The section's flatten assigned its packets buckets for a walk that never comes.
  core.otTables.endWalk();
  if (!head) {
    return false;
  }
  capture.packets.clear();
  capture.words.clear();
  capture.places.clear();
  capture.relinked.clear();
  PacketChainWalker walker(EmitMemory(core), PacketBound::anywhere());
  walker.capture(*head, capture.packets, capture.words, capture.places);
  capture.sectionPackets = capture.packets.size();
  for (const std::uint32_t relinked : relinking_) {
    const std::size_t first = capture.packets.size();
    walker.capture(relinked, capture.packets, capture.words, capture.places);
    capture.relinked.push_back({.head = relinked, .first = first, .end = capture.packets.size()});
  }
  return true;
}

void ReplayFrame::sealed(Core &core, std::uint64_t sequence, bool draws) {
  if (!draws) {
    return;
  }
  const bool waits = section_.submitsAfterWait();
  Run &taken = waits ? waiting_ : pending_;
  Set &set = sets_[nextSet_];
  nextSet_ = (nextSet_ + 1) % sets_.size();
  set.shown = sequence;
  set.from = taken.ready ? lastDrawing_ : std::nullopt;
  set.fields = taken.ready ? taken.set.fields : 0;
  set.ran = taken.set.ran;
  std::swap(set.captures, taken.set.captures);
  std::swap(set.cycles, taken.set.cycles);
  taken.ready = false;
  taken.set.ran = false;
  taken.entryField.reset();
  if (waits) {
    // The latest run's chain is submitted into the record this seal opened.
    std::swap(waiting_, pending_);
    if (waiting_.entryField) {
      core.gpuDevice().noteSectionEntry(*waiting_.entryField);
    }
  }
  lastDrawing_ = sequence;
  assembledFor_ = {};
}

const ReplayFrame::Set *ReplayFrame::setFor(std::uint64_t shown) const {
  const auto set = std::find_if(sets_.begin(), sets_.end(), [shown](const Set &candidate) {
    return candidate.shown == shown;
  });
  return set != sets_.end() ? &*set : nullptr;
}

bool ReplayFrame::replays(std::uint64_t shown) const {
  const Set *set = setFor(shown);
  return set != nullptr && set->ran;
}

bool ReplayFrame::covers(const Interval &interval) const {
  const Set *set = setFor(interval.shown);
  return set != nullptr && set->from == interval.from && set->fields == interval.fields;
}

const FrameRecord *
ReplayFrame::at(const FrameRecord &shown, const FrameRecord &from, int k, const gpu::DeviceVram &vram) {
  const Set *set = setFor(shown.sequence());
  if (set == nullptr || k < 1 || k >= set->fields) {
    return nullptr;
  }
  // The presenter asks for each in-between more than once; it is assembled and counted the first time.
  const auto index = static_cast<std::size_t>(k - 1);
  if (assembledFor_[index] == shown.sequence()) {
    return assembledHeld_[index] ? nullptr : &assembled_[index];
  }
  const FrameRecord *assembled =
      assemble(shown,
               {.earlier = from, .t = static_cast<float>(k) / static_cast<float>(set->fields), .cycles = set->cycles},
               set->captures[index],
               k,
               vram);
  assembledFor_[index] = shown.sequence();
  assembledHeld_[index] = assembled == nullptr;
  ++(assembled == nullptr ? held_ : shownInBetweens_);
  if (assembled != nullptr && assembled->windows() == shown.windows() &&
      std::ranges::equal(assembled->entries(), shown.entries())) {
    ++sameAsShown_;
  }
  return assembled;
}

const FrameRecord *ReplayFrame::assemble(const FrameRecord &shown,
                                         const RecordCluts::Between &between,
                                         const Capture &capture,
                                         int k,
                                         const gpu::DeviceVram &vram) {
  const std::span<const ChainRun> runs = shown.chainRuns();
  const auto drawn_by_section = [this](const ChainRun &run) {
    return section_.linked(run.head);
  };
  const auto replayed = std::find_if(runs.begin(), runs.end(), drawn_by_section);
  if (replayed == runs.end() || std::count_if(runs.begin(), runs.end(), drawn_by_section) != 1) {
    lucent::warn(
        "replay", "record {} walked {} chains, not exactly one of them the section's", shown.sequence(), runs.size());
    return nullptr;
  }
  // Every chain is decoded into decoded_ before the splices take spans of it.
  splices_.clear();
  decodedFirst_.clear();
  decoded_.clear();
  const auto decode = [&](const ChainRun &run, std::span<const gpu::CapturedPacket> packets) {
    const std::span<const RecordEntry> drawn = shown.entries().subspan(run.firstEntry, run.endEntry - run.firstEntry);
    if (std::any_of(drawn.begin(), drawn.end(), [](const RecordEntry &entry) {
          return std::holds_alternative<VramUpload>(entry);
        })) {
      lucent::warn(
          "replay", "record {}'s chain 0x{:08X} bakes an upload the replay cannot redraw", shown.sequence(), run.head);
      return false;
    }
    splices_.push_back({.run = run});
    decodedFirst_.push_back(decoded_.size());
    if (!gpu::decodePackets(capture.words, capture.places, packets, run.atStart, decoded_)) {
      lucent::warn("replay", "record {}'s in-between {} links a packet that does not draw", shown.sequence(), k);
      return false;
    }
    return true;
  };
  if (!decode(*replayed, std::span(capture.packets).first(capture.sectionPackets))) {
    return nullptr;
  }
  for (const Relinked &relinked : capture.relinked) {
    const auto from_head = [&relinked](const ChainRun &run) {
      return run.head == relinked.head;
    };
    const auto run = std::find_if(runs.begin(), runs.end(), from_head);
    if (run == runs.end() || std::count_if(runs.begin(), runs.end(), from_head) != 1 || drawn_by_section(*run)) {
      lucent::warn("replay",
                   "record {} walked no single chain from the relinked head 0x{:08X}",
                   shown.sequence(),
                   relinked.head);
      return nullptr;
    }
    if (!decode(*run, std::span(capture.packets).subspan(relinked.first, relinked.end - relinked.first))) {
      return nullptr;
    }
  }
  for (std::size_t chain = 0; chain < splices_.size(); ++chain) {
    const std::size_t end = chain + 1 < splices_.size() ? decodedFirst_[chain + 1] : decoded_.size();
    splices_[chain].walked =
        std::span<const RecordEntry>(decoded_).subspan(decodedFirst_[chain], end - decodedFirst_[chain]);
  }
  std::ranges::sort(splices_, {}, [](const ChainSplice &splice) {
    return splice.run.firstEntry;
  });
  FrameRecord &assembled = assembled_[static_cast<std::size_t>(k - 1)];
  assembled.splice(shown, splices_);
  weld_.weld(assembled);
  assembled.setWindows(capture.windows);
  assembled.setMoment(between.t);
  cluts_.index(shown, between);
  std::size_t followed = 0;
  const auto follow = [&](std::size_t end) {
    for (; followed < end; ++followed) {
      if (const auto *copy = std::get_if<VramCopy>(&assembled.entries()[followed])) {
        cluts_.follow(*copy);
      }
    }
  };
  for (const ChainSplice &splice : splices_) {
    for (std::size_t at = splice.at; at < splice.at + splice.walked.size(); ++at) {
      follow(at);
      auto *primitive = std::get_if<DrawPrimitive>(&assembled.entries()[at]);
      if (primitive != nullptr && !cluts_.resolve(assembled, *primitive, vram)) {
        lucent::warn("replay", "record {}'s in-between {} filled the CLUT pool", shown.sequence(), k);
        return nullptr;
      }
    }
  }
  // The replay drew these as its own frame, so they take the layers it gave their packets.
  for (const ChainSplice &splice : splices_) {
    for (RecordEntry &entry : assembled.entries().subspan(splice.at, splice.walked.size())) {
      auto *primitive = std::get_if<DrawPrimitive>(&entry);
      if (primitive == nullptr) {
        continue;
      }
      primitive->ui = std::ranges::binary_search(capture.uiPackets, primitive->packet);
      const auto glyph = std::ranges::lower_bound(capture.glyphPackets, primitive->packet, {}, [](const auto &named) {
        return named.first;
      });
      const bool named = glyph != capture.glyphPackets.end() && glyph->first == primitive->packet;
      primitive->outlineFont = primitive->textured && named ? std::optional(glyph->second) : std::nullopt;
    }
  }
  return &assembled;
}

void ReplayFrame::report() const {
  lucent::info("replay",
               "run-end: {} interval(s) replayed ({} in-between(s)), {} refused by the section; {} in-between(s) "
               "shown ({} drawing as their record), {} held at assembly",
               replayed_,
               replayedInBetweens_,
               refused_,
               shownInBetweens_,
               sameAsShown_,
               held_);
  motion_.report();
}

} // namespace psx::present
