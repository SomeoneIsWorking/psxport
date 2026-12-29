#include "packet_chains.h"

#include "draw_list_cycle.h"
#include "guest_memory_map.h"
#include "ordering_table.h"

#include <lucent/log.h>

#include <cstdlib>
#include <span>

namespace psx::present {

template <class Visit> void PacketChainWalker::follow(std::uint32_t link, OtSlot slot, Visit &&visit) {
  gpu::LinkCycleCheck cycle;
  // The chain as the walk from `link` draws it: with the host packets inserted around its nodes, replaced and moved.
  gpu::HostPackets &hostPackets = memory_.core().hostPackets;
  hostPackets.select(link);
  for (gpu::OtNode tag(0, gpu::OtHeaderWord{link}); !tag.endsChain();) {
    const std::uint32_t packet = gpu::guestAddressOf(tag.nextRamOffset());
    if (!cycle.enter(gpu::mainRamOffsetOf(packet))) {
      gpu::refuseDrawListCycle(
          memory_.core(),
          packet,
          "present/packet_chains.cpp:PacketChainWalker::follow",
          lucent::format("the chain from link 0x{:08X} into slot {}:{} returns to it after {} packets",
                         link,
                         slot.table,
                         slot.index,
                         walked_));
      return;
    }
    tag = gpu::OtNode(gpu::mainRamOffsetOf(packet), gpu::OtHeaderWord{memory_.mem_r32(packet)});
    hostPackets.forEach(packet, false, [&](gpu::PacketView view, std::uint32_t site, std::uint32_t name) {
      visit(name, view, site);
    });
    const std::uint32_t count = tag.gp0WordCount();
    const std::uint32_t arenaOffset = packet - kseg0Address(bound_.arena.address);
    const bool outside = bound_.arena.bytes != 0 &&
                         (arenaOffset >= bound_.arena.bytes || arenaOffset + 4u * (count + 1u) > bound_.arena.bytes);
    if (++walked_ > bound_.packetLimit || outside) {
      lucent::error("packet-chain",
                    "a {}-word packet at 0x{:08X} past {} packets or outside [0x{:08X},+0x{:X}): the chain ends there",
                    count,
                    packet,
                    bound_.packetLimit,
                    bound_.arena.address,
                    bound_.arena.bytes);
      return;
    }
    if (tag.carriesPrimitive()) {
      const std::span<std::uint32_t> command(words_.data(), count);
      const std::span<gte::WordPlace> commandPlaces(places_.data(), count);
      memory_.readWords(packet + 4u, command);
      std::array<std::uint32_t, kMaxPacketWords> stored; // as its draw site left them, before the walk draws them
      std::copy(command.begin(), command.end(), stored.begin());
      gpu::drawnPacket(memory_.core(), hostPackets, tag, command);
      const std::uint32_t site =
          memory_.placeWords(packet + 4u, std::span(stored).first(count), command, commandPlaces);
      visit(packet, gpu::PacketView{command, commandPlaces}, site);
    }
    hostPackets.forEach(packet, true, [&](gpu::PacketView view, std::uint32_t site, std::uint32_t name) {
      visit(name, view, site);
    });
  }
}

void PacketChainWalker::capture(std::uint32_t link,
                                std::vector<gpu::CapturedPacket> &packets,
                                std::vector<std::uint32_t> &words,
                                std::vector<gte::WordPlace> &places) {
  follow(link, OtSlot{}, [&](std::uint32_t packet, gpu::PacketView view, std::uint32_t site) {
    packets.push_back({.address = packet,
                       .offset = static_cast<std::uint32_t>(words.size()),
                       .count = static_cast<std::uint32_t>(view.words.size()),
                       .site = site,
                       .marginsOnly = view.marginsOnly});
    words.insert(words.end(), view.words.begin(), view.words.end());
    places.insert(places.end(), view.places.begin(), view.places.end());
  });
}

} // namespace psx::present
