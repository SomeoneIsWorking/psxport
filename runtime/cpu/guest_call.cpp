#include "guest_call.h"

#include "core.h"

#include <algorithm>
#include <cstdlib>
#include <lucent/log.h>

namespace psx::cpu {
namespace {

constexpr std::uint32_t kStackArguments = 0x20; // below a scope's scratch bytes

} // namespace

ExecutionResult dispatchGuestWithArguments(Core &core,
                                           std::uint32_t address,
                                           std::span<const std::uint32_t> arguments,
                                           ExecutionBudget budget) {
  if (arguments.size() > 4) {
    lucent::error("guest-call", "refused {} guest arguments; R3000 call ABI supports at most four", arguments.size());
    return {ExecutionExitReason::Fault, address, 0, "too many guest arguments"};
  }
  for (std::size_t index = 0; index < arguments.size(); ++index) {
    core.r[kA0 + index] = arguments[index];
  }
  return dispatchGuest(core, address, budget, "dispatchGuestWithArguments");
}

std::uint32_t guestReturnValue(const Core &core) {
  return core.r[kV0];
}

void dispatchGuestWithArgumentsToReturn(Core &core,
                                        std::uint32_t address,
                                        std::span<const std::uint32_t> arguments,
                                        ExecutionBudget budget,
                                        std::string_view owner) {
  const GuestCallSite call{address, core.r[kRa]};
  finishGuestCall(core, call, std::nullopt, dispatchGuestWithArguments(core, address, arguments, budget), owner);
}

GuestCalls::GuestCalls(Core &core, std::uint32_t scratch) : core_(core) {
  std::copy_n(core.r, saved_.size(), saved_.begin());
  core.r[kSp] -= kStackArguments + ((scratch + 7u) & ~7u);
}

GuestCalls::~GuestCalls() {
  std::ranges::copy(saved_, core_.r);
}

std::uint32_t GuestCalls::scratch() const {
  return core_.r[kSp] + kStackArguments;
}

void GuestCalls::stackArgument(std::uint32_t index, std::uint32_t value) {
  core_.mem_w32(core_.r[kSp] + 4u * index, value);
}

} // namespace psx::cpu
