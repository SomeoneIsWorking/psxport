#pragma once

#include "dispatch_epoch.h"
#include "execution_exit.h"
#include "guest_call_site.h"
#include "guest_host_dispatch_kind.h"
#include "host_dispatch_cache.h"
#include "image_identity.h"
#include "native_function.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class Core;

namespace psx::cpu {

class OverrideDifferential;
class SuppressionScope;

struct NativeRegistration {
  NativeKey key;
  std::string_view name;
  NativeFunction function = nullptr;
  NativeReturn returns = NativeReturn::Value;
};

class NativeDispatcher {
public:
  explicit NativeDispatcher(Core &core);
  ~NativeDispatcher();
  NativeDispatcher(const NativeDispatcher &) = delete;
  NativeDispatcher &operator=(const NativeDispatcher &) = delete;

  bool install(NativeRegistration registration);
  bool remove(NativeKey key);
  std::optional<ExecutionResult> invoke(NativeKey key);
  bool isInstalled(NativeKey key) const;
  bool intercepts(NativeKey key) const;
  // Route every call of the overrides `differential` selects through it (override_differential.h).
  // Owned for the dispatcher's lifetime; its destructor writes the final report.
  void attachDifferential(std::unique_ptr<OverrideDifferential> differential);
  // What `guestAddress` is when execution reaches it, cached until the dispatch epoch moves; an answer that reads
  // live guest memory is re-derived at every crossing.
  GuestHostDispatchKind classify(std::uint32_t guestAddress) {
    if (const auto verdict = verdicts_.find(guestAddress, epoch_.value()); verdict && !verdict->live) {
      return verdict->kind;
    }
    return classifyUncached(guestAddress);
  }
  // The same answer, from `remembered` when it still holds: its epoch is current and no suppression is armed (a
  // suppression moves one address's verdict without moving the epoch). Otherwise classified as above and, when the
  // answer reads no live guest memory and no suppression is armed, remembered.
  [[gnu::always_inline]] GuestHostDispatchKind classify(std::uint32_t guestAddress, RememberedVerdict &remembered) {
    if (!suppressions_.empty()) {
      return classify(guestAddress);
    }
    const std::uint64_t epoch = epoch_.value();
    if (remembered.epoch == epoch) {
      return remembered.kind;
    }
    const GuestHostDispatchKind kind = classify(guestAddress);
    if (const auto verdict = verdicts_.find(guestAddress, epoch); verdict && !verdict->live) {
      remembered = {epoch, kind};
    }
    return kind;
  }

private:
  struct NativeKeyHash {
    std::size_t operator()(NativeKey key) const;
  };
  struct Entry {
    std::string name;
    NativeFunction function = nullptr;
    NativeReturn returns = NativeReturn::Value;
  };

  GuestHostDispatchKind classifyUncached(std::uint32_t guestAddress);
  bool suppressed(NativeKey key) const;
  void pushSuppression(NativeKey key);
  void popSuppression();
  friend class SuppressionScope;

  Core &core_;
  DispatchEpoch &epoch_;
  std::unordered_map<NativeKey, Entry, NativeKeyHash> entries_;
  std::vector<NativeKey> suppressions_;
  HostDispatchVerdictCache verdicts_;
  std::unique_ptr<OverrideDifferential> differential_;
};

// The one way an override is registered: the key's image identity is resolved here. Refuses a null
// handler, an address no active image owns, and a key that already has an owner.
std::optional<NativeKey> tryInstallNativeOverride(Core &core,
                                                  std::uint32_t guestAddress,
                                                  std::string_view name,
                                                  NativeFunction function,
                                                  NativeReturn returns = NativeReturn::Value);
// The same refusal, then an abort, for a boot-time override catalog.
void installNativeOverride(Core &core,
                           std::uint32_t guestAddress,
                           std::string_view name,
                           NativeFunction function,
                           NativeReturn returns = NativeReturn::Value);
// Removes the override the active image identity resolves at `guestAddress`; refuses an unowned address.
bool removeNativeOverride(Core &core, std::uint32_t guestAddress);
ExecutionResult dispatchGuestHostService(Core &core, std::uint32_t guestAddress);
ExecutionResult invokeNativeFunction(Core &core, std::uint32_t guestAddress, NativeFunction function);
// `origin` names the caller in the refusal when `guestAddress` is not executable.
ExecutionResult dispatchGuest(Core &core, std::uint32_t guestAddress, ExecutionBudget budget, std::string_view origin);
ExecutionResult dispatchGuestUntilExit(Core &core, std::uint32_t guestAddress, ExecutionBudget budget);
// A call a native needs finished: `first` is its first turn, and it runs on for the turns it still needs. `original` is
// the key whose override stays suppressed. A call that ends any other way, or runs past kFinishTurns, aborts naming
// `owner`.
inline constexpr std::uint32_t kFinishTurns = 64u;
void finishGuestCall(Core &core,
                     GuestCallSite call,
                     const std::optional<NativeKey> &original,
                     ExecutionResult first,
                     std::string_view owner);
// The three `...ToReturn` calls finish that way; `budget` is their first turn's.
void dispatchGuestToReturn(Core &core, std::uint32_t guestAddress, ExecutionBudget budget, std::string_view owner);
// Resumes a call that outlived one host turn at `resumePc`, ending at `returnPc`; the key's override
// stays suppressed, as it was for the first segment. ResumableGuestCall owns the loop.
ExecutionResult
resumeOriginal(Core &core, NativeKey key, std::uint32_t resumePc, std::uint32_t returnPc, ExecutionBudget budget);
// Call attribution is scoped on `call.entry`; `resumePc` is mid-function.
ExecutionResult resumeGuestToReturn(Core &core, GuestCallSite call, std::uint32_t resumePc, ExecutionBudget budget);
ExecutionResult callOriginal(Core &core, NativeKey key, ExecutionBudget budget);
ExecutionResult callOriginal(Core &core, std::uint32_t guestAddress, ExecutionBudget budget);
void callOriginalToReturn(Core &core, NativeKey key, ExecutionBudget budget, std::string_view owner);
void callOriginalToReturn(Core &core, std::uint32_t guestAddress, ExecutionBudget budget, std::string_view owner);
// The original body under the current-turn budget; a non-return is propagated as the caller's exit.
bool callOriginalOrPropagate(Core &core, std::uint32_t guestAddress);
// `dispatchGuest` under the current-turn budget, propagating a non-return the same way.
bool dispatchGuestOrPropagate(Core &core, std::uint32_t guestAddress, std::string_view origin);
// Between two guest calls a native makes, with no guest state of its own in flight: the interrupts the guest
// has enabled and a device owes are taken as at a guest instruction boundary, which a running native refuses.
void takePendingInterrupts(Core &core);

} // namespace psx::cpu
