#ifndef PEDAL_REGISTRY_H
#define PEDAL_REGISTRY_H

#include "pedal.h"

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

struct RegisteredPedalDescriptor {
  std::string name;
  std::string category;
};

// A registry which holds factory functions for creating different types of
// pedals. Pedals should self-register themselves with the register using the
// REGISTER_PEDAL macro. This class is a singleton.
class PedalRegistry {
 public:
  using PedalFactoryFn = std::function<std::unique_ptr<Pedal>()>;

  // Get the singleton PedalRegistry instance.
  static PedalRegistry& GetInstance() {
    static auto* instance = new PedalRegistry();
    return *instance;
  }

  // Add a new pedal to the registry. This should only be accessed via the
  // REGISTER_PEDAL macro.
  //
  // Returns a bool because we need it for the macro to work properly. The C++
  // compiler needs the registration line to be an assignment otherwise the code
  // won't compile because it parses are a declaration.
  bool RegisterPedal(const std::string& pedal_name,
                     PedalFactoryFn factory_fn,
                     std::string category = PedalCategory::kAmpCabAndUtility) {
    if (category.empty()) {
      category = PedalCategory::kAmpCabAndUtility;
    }
    pedal_entries_.emplace(
        pedal_name,
        Entry{std::move(factory_fn), std::move(category)});
    return true;
  }

  // Returns the factory associated with the provided pedal or null if it
  // doesn't exist.
  const PedalFactoryFn* GetPedalFactoryOrNull(
      const std::string& pedal_name) const {
    auto it = pedal_entries_.find(pedal_name);
    return it == pedal_entries_.end() ? nullptr : &it->second.factory;
  }

  // Returns registered pedal names in sorted order without instantiating pedals.
  std::vector<std::string> GetRegisteredPedalNames() const {
    std::vector<std::string> names;
    names.reserve(pedal_entries_.size());
    for (const auto& entry : pedal_entries_) {
      names.push_back(entry.first);
    }
    return names;
  }

  // Returns registered pedal descriptors (name + signal-chain category) ordered
  // by signal-chain category and then alphabetically by name, without
  // instantiating pedals.
  std::vector<RegisteredPedalDescriptor> GetAvailablePedals() const {
    std::vector<RegisteredPedalDescriptor> result;
    result.reserve(pedal_entries_.size());
    for (const auto& entry : pedal_entries_) {
      result.push_back(
          RegisteredPedalDescriptor{entry.first, entry.second.category});
    }
    std::sort(result.begin(), result.end(),
              [](const RegisteredPedalDescriptor& a,
                 const RegisteredPedalDescriptor& b) {
                const int order_a = PedalCategory::OrderIndex(a.category);
                const int order_b = PedalCategory::OrderIndex(b.category);
                if (order_a != order_b) {
                  return order_a < order_b;
                }
                return a.name < b.name;
              });
    return result;
  }

  std::vector<PedalInfo> GetRegisteredPedals() {
    std::call_once(cache_once_, [this]() {
      cached_pedals_.reserve(pedal_entries_.size());
      for (const auto& entry : pedal_entries_) {
        auto pedal = entry.second.factory();
        PedalInfo info = pedal->Describe();
        info.category = pedal->Category();
        cached_pedals_.push_back(std::move(info));
      }
    });
    return cached_pedals_;
  }

 private:
  struct Entry {
    PedalFactoryFn factory;
    std::string category;
  };

  PedalRegistry() = default;
  std::map<std::string, Entry> pedal_entries_;
  std::once_flag cache_once_;
  std::vector<PedalInfo> cached_pedals_;
};

// Generates a random variable name. This is used to prevent collisions between
// different pedals registering themselves.
#define RANDOM_NAME(prefix) JOIN(prefix, __COUNTER__)
#define JOIN(symbol1, symbol2) _DO_JOIN(symbol1, symbol2)
#define _DO_JOIN(symbol1, symbol2) symbol1##symbol2

// Register a pedal with the registry.
#define REGISTER_PEDAL(...)                          \
  auto RANDOM_NAME(qp_pedal_registration_reserved) = \
      PedalRegistry::GetInstance().RegisterPedal(__VA_ARGS__);

#endif /* PEDAL_REGISTRY_H */
