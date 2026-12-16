#ifndef BOOST_PEDAL_H
#define BOOST_PEDAL_H

#include <algorithm>
#include <cmath>

#include "pedal.h"
#include "pedal_registry.h"
#include "signal_type.h"

// A pedal which "boosts" the input signal by a given factor.
class BoostPedal : public PedalBase<BoostPedal> {
public:
  std::string Category() const override {
    return PedalCategory::kAmpCabAndUtility;
  }

  SignalType Transform(SignalType signal) override {
    return static_cast<SignalType>(signal * boost_);
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = "Boost";
    info.knobs = {
        PedalKnob{.name = "boost", .value = boost_, .tweak_amount = 0.1},
    };
    return info;
  }

  void AdjustKnob(const PedalKnob& pedal_knob) override {
    if (pedal_knob.name == "boost" && std::isfinite(pedal_knob.value)) {
      boost_ = std::clamp(pedal_knob.value, 0.0, 20.0);
    }
  }

private:
  double boost_ = 1.0;
};

REGISTER_PEDAL(
    "Boost",
    []() { return std::unique_ptr<Pedal>(new BoostPedal()); },
    PedalCategory::kAmpCabAndUtility);

#endif /* BOOST_PEDAL_H */
