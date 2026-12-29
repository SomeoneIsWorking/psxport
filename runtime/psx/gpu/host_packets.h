// host_packets.h — GP0 packets a title draws inside a guest DrawOTag walk without storing them in guest RAM.
#pragma once

#include "gp0_primitive_decode.h"
#include "projected_vertex.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

class Core;

namespace psx::platform {
class BlobReader;
class BlobWriter;
} // namespace psx::platform

namespace psx::gpu {

class GpuDevice;

// Each packet is drawn just before or just after a named node of the walk from a named root, as if the guest had
// linked it there; a named node's own packet can be drawn as other words and moved. Storage is fixed: what does not fit
// it, and a packet before a node the walk never enters, is left out, with one error line a run. What a walk drew stays
// readable until the next walk begins.
// A textured, Gouraud-shaded triangle a title placed in screen space (GP0 GT3's fields): corners with their places,
// each one's colour (0xBBGGRR) and texel (v << 8 | u), the CLUT word and the texture page word.
struct HostTriangle {
  std::array<gte::ProjectedVertex, 3> corner;
  std::array<std::uint32_t, 3> colour{};
  std::array<std::uint16_t, 3> texel{};
  std::uint16_t clut = 0;
  std::uint16_t texPage = 0;
};

// A title's packet pool while it builds a table: packets from `begin` up to `end`, the next free byte in the guest word
// at `cursor`, and the root the table is walked from.
struct GuestPool {
  std::uint32_t root = 0;
  std::uint32_t begin = 0;
  std::uint32_t end = 0;
  std::uint32_t cursor = 0;
};

class HostPackets {
public:
  static constexpr std::size_t kPacketCapacity = 131072;
  static constexpr std::size_t kWordCapacity = kPacketCapacity * 9;
  static constexpr std::size_t kMoveCapacity = 32768;

  // What the store held when a guest redraw began (GuestRedraw): its inserts are the redraw's own, visible only to
  // its capture, and dropped when it ends.
  struct Floor {
    std::size_t packets = 0;
    std::size_t replacements = 0;
    std::size_t moves = 0;
  };
  struct Scope {
    Floor held;
    std::size_t words = 0;
    Floor enclosing;
  };

  HostPackets();

  // A redraw begins: lookups see only what is inserted from now on.
  [[nodiscard]] Scope open();
  // The redraw `scope` opened ends: what it inserted is gone and lookups see what they saw before.
  void close(const Scope &scope);

  // `words` are drawn right before `nodeGuestAddress` when the walk from `rootGuestAddress` enters it, after any
  // packet inserted there earlier.
  void insertBefore(Core &core,
                    std::uint32_t rootGuestAddress,
                    std::uint32_t nodeGuestAddress,
                    std::span<const std::uint32_t> words);
  // `triangles` are drawn right after the packet of `nodeGuestAddress` in the walk from `rootGuestAddress`, in order,
  // after any packet inserted there earlier, as `site`'s draws: each lies where its title placed it for good
  // (GtePlace::placed), so no other vertex of the record moves it. The one entry for a title's own placed triangles.
  void insertTrianglesAfter(Core &core,
                            std::uint32_t rootGuestAddress,
                            std::uint32_t nodeGuestAddress,
                            std::span<const HostTriangle> triangles,
                            std::uint32_t site);
  // The same with each placed word keeping its place, as `site`'s draw (as insertAfter).
  void insertBefore(Core &core,
                    std::uint32_t rootGuestAddress,
                    std::uint32_t nodeGuestAddress,
                    PacketView packet,
                    std::uint32_t site);
  // `packet` is drawn right after the packet of `nodeGuestAddress` in the walk from `rootGuestAddress`, in its slot,
  // after any packet inserted there earlier; each placed word keeps its place, and the packet is `site`'s draw
  // (cpu::NotedPlace::site), so it is depth-tested as that draw site's are.
  void insertAfter(Core &core,
                   std::uint32_t rootGuestAddress,
                   std::uint32_t nodeGuestAddress,
                   PacketView packet,
                   std::uint32_t site);
  // The walk from `rootGuestAddress` draws the packet of `nodeGuestAddress` with every vertex `dx` columns right;
  // guest RAM keeps what the guest wrote. Moves of one node add up. A drawing area in the packet goes to the drawn
  // picture's edge on that side (RecordDrawState::areaEdge), so an element's move by that margin takes its clip along.
  void moveX(Core &core, std::uint32_t rootGuestAddress, std::uint32_t nodeGuestAddress, int dx);
  // The walk from `rootGuestAddress` draws `words`, as many as the node's packet holds, in place of the packet of
  // `nodeGuestAddress`; its moves apply to them and guest RAM keeps what the guest wrote. A later replacement of
  // the node replaces the earlier.
  void replace(Core &core,
               std::uint32_t rootGuestAddress,
               std::uint32_t nodeGuestAddress,
               std::span<const std::uint32_t> words);
  // The packets the walk from `rootGuestAddress` would draw from the guest's packet memory [begin, end) become inserts
  // at the same point of the draw order, each as it would have been drawn, and the chain skips their nodes: the title
  // may build new packets over that memory within the same table. For a packet pool about to run out. Later packets of
  // the table get the same addresses, so a taken one is recorded as takenName(address, take) with the returned take,
  // 1 on, for a title that names its packets by address.
  std::uint32_t takeOver(Core &core, std::uint32_t rootGuestAddress, std::uint32_t begin, std::uint32_t end);
  [[nodiscard]] static constexpr std::uint32_t takenName(std::uint32_t packet, std::uint32_t take) {
    return 0x80000000u | (take << kTakeShift) | (packet & ((1u << kTakeShift) - 1u));
  }
  static constexpr std::uint32_t kTakeShift = 21; // above every main-RAM offset
  // Called between two objects: once fewer than `room` bytes of `pool` are free its packets are taken over and the next
  // object builds from the pool's start, so no view fills it. No owner may still hold the address of a packet built in
  // this table. Whether it did.
  bool makeRoom(Core &core, const GuestPool &pool, std::uint32_t room);
  // True while `packets` more inserts of `words` words in all fit the fixed storage, which refuses an insert past it.
  [[nodiscard]] bool fits(std::size_t packets, std::size_t words) const {
    return packets_.size() + packets <= kPacketCapacity && words_.size() + words <= kWordCapacity;
  }
  // The table at `rootGuestAddress` is being rebuilt; what was inserted into or moved in it is gone.
  void discard(std::uint32_t rootGuestAddress);
  // Changes whenever inserts made before stop being seen: a redraw opens or closes, a table is rebuilt or a state is
  // loaded. A title that inserts once per walk inserts again when it moved.
  [[nodiscard]] std::uint64_t revision() const {
    return revision_;
  }

  // What tables built but not yet walked hold, for the machine state: the guest draw that made it has run and no
  // guest byte records it.
  void save(platform::BlobWriter &out) const;
  // False with `error` set and nothing changed when the stream does not fit the fixed storage.
  bool load(platform::BlobReader &in, bool marginsOnly, std::string &error);

  // The table later lookups answer for (OrderingTableWalk).
  void select(std::uint32_t rootGuestAddress);
  // `visit(words)` for each packet drawn right before `nodeGuestAddress` in the selected table, in order.
  template <typename Visit> void forEachBefore(std::uint32_t nodeGuestAddress, Visit visit) const {
    forEach(nodeGuestAddress, false, [&visit](PacketView packet, std::uint32_t /*site*/, std::uint32_t /*name*/) {
      visit(packet.words);
    });
  }
  // `visit(packet, site, name)` for each packet drawn right before (`after` false) or after `nodeGuestAddress` in the
  // selected table, in order; `name` is the address the record calls it by.
  template <typename Visit> void forEach(std::uint32_t nodeGuestAddress, bool after, Visit visit) const {
    const std::uint32_t node = ramOffset(nodeGuestAddress);
    if (!holds(node)) {
      return;
    }
    for (auto at = first(node, after); at != order_.end() && packets_[*at].node == node && packets_[*at].after == after;
         ++at) {
      const Packet &packet = packets_[*at];
      visit(PacketView{std::span<const std::uint32_t>(words_.data() + packet.firstWord, packet.wordCount),
                       std::span<const gte::WordPlace>(places_.data() + packet.firstWord, packet.wordCount),
                       packet.marginsOnly},
            packet.site,
            packet.name != 0 ? packet.name : nodeGuestAddress);
    }
  }
  // The columns the selected table's walk moves `nodeGuestAddress`'s own packet, 0 when none.
  [[nodiscard]] int movedX(std::uint32_t nodeGuestAddress) const;
  // The words the selected table's walk draws for `nodeGuestAddress`'s own packet, empty when the guest's.
  [[nodiscard]] std::span<const std::uint32_t> replaced(std::uint32_t nodeGuestAddress) const;
  [[nodiscard]] bool selectedEmpty() const {
    return order_.empty() && orderMoves_.empty() && orderReplaced_.empty();
  }

  // The DrawOTag walk from `rootGuestAddress` begins: what the last walk drew is dropped and this table selected.
  void beginWalk(std::uint32_t rootGuestAddress);
  // The walk is about to enter (`after` false) or has left `nodeGuestAddress`: the packets there into `device`.
  void draw(GpuDevice &device, std::uint32_t nodeGuestAddress, bool after);
  // The walk ended. A packet whose node it never entered is a named fault: its title linked it to a node off
  // the chain.
  void endWalk(Core &core);

private:
  struct Packet {
    std::uint32_t root = 0; // main-RAM offsets
    std::uint32_t node = 0;
    std::uint32_t firstWord = 0;
    std::uint32_t wordCount = 0;
    std::uint32_t site = 0;
    std::uint32_t name = 0; // the address it is recorded as, 0 its node's (takeOver); not kept by a saved state
    bool after = false;
    bool walked = false;
    bool marginsOnly = false;
  };
  struct Move {
    std::uint32_t root = 0; // main-RAM offsets
    std::uint32_t node = 0;
    int dx = 0;
    bool walked = false;
  };
  static std::uint32_t ramOffset(std::uint32_t guestAddress);
  static void writePackets(platform::BlobWriter &out, std::span<const Packet> packets);
  // False when the stream holds more than kPacketCapacity.
  // `marginsOnly`: the stream carries each packet's margins-only flag (gpu layout 16 and later).
  static bool readPackets(platform::BlobReader &in, std::vector<Packet> &packets, bool marginsOnly);
  // Whether the selected table has a packet, move or replacement at `node` (a main-RAM offset).
  [[nodiscard]] bool holds(std::uint32_t node) const {
    const std::uint32_t word = node >> 2;
    return ((nodes_[word >> 6] >> (word & 63u)) & 1u) != 0;
  }
  void mark(std::uint32_t node);
  // The first of the selected table's packets at `node` (a main-RAM offset) on its `after` side.
  std::vector<std::uint32_t>::const_iterator first(std::uint32_t node, bool after) const;
  void insert(Core &core,
              std::uint32_t root,
              std::uint32_t node,
              PacketView packet,
              std::uint32_t site,
              bool after,
              std::uint32_t name = 0);
  // The entry is left out of the frame; the first one of a run is logged.
  void refuse(Core &core, std::string_view what, std::uint32_t root, std::uint32_t node);
  bool refused_ = false;
  // Drops the packets, replacements and moves `drop` names, keeping the stored words of the rest in order.
  template <typename Drop> void erase(Drop drop);

  std::vector<Packet> packets_;
  std::vector<Packet> replacements_; // a packet drawn in place of its node's own
  std::vector<std::uint32_t> words_;
  std::vector<gte::WordPlace> places_; // one per word of words_
  std::vector<Move> moves_;
  // The selected table's packets by node, then insertion order, its moves by node, and its replacements by node,
  // the last of a node first.
  std::vector<std::uint32_t> order_;
  std::vector<Move> orderMoves_;
  std::vector<std::uint32_t> orderReplaced_;
  // One bit per main-RAM word: the selected table's nodes that hold anything, so the walk skips the rest at once.
  std::vector<std::uint64_t> nodes_;
  std::vector<std::uint32_t> markedWords_;
  std::uint32_t selectedRoot_ = 0;
  // Packets, replacements and moves below these indices belong to an enclosing scope and are not looked up.
  Floor floor_{};
  std::uint64_t revision_ = 0;
  bool selected_ = false;
  std::size_t walkPending_ = 0;
  bool walking_ = false;
  bool lostReported_ = false; // one line a run for packets no walk entered
};

} // namespace psx::gpu
