
#ifndef HARD_CLIP_PEDAL_H 
#define HARD_CLIP_PEDAL_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "pedal.h"
#include "pedal_registry.h"
#include "signal_type.h"

// A pedal which produces a "hard clip" effect. This limits the amplitude of the input signal to a maximum value.
class HardClipPedal : public PedalBase<HardClipPedal> {
 public:
  std::string Category() const override {
    return PedalCategory::kGainAndDirt;
  }

  HardClipPedal(double clip_level)
      : clip_level_(std::clamp(clip_level, 0.0, 1.0)) {}

  SignalType Transform(SignalType signal) override {
    return std::clamp(signal, -clip_level_, clip_level_);
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = "Hard Clip";
    info.knobs = {
        PedalKnob{.name = "clip_level", .value = clip_level_, .tweak_amount = 0.1}};
    return info;
  }

  void AdjustKnob(const PedalKnob& knob) override {
    if (!std::isfinite(knob.value)) {
      return;
    }
    if (knob.name == "clip_level") {
      clip_level_ = std::clamp(knob.value, 0.0, 1.0);
    }
  }

 private:
  SignalType clip_level_;
};

REGISTER_PEDAL(
    "HardClip",
    []() {
      return std::unique_ptr<Pedal>(new HardClipPedal(/* clip_level = */ 0.5));
    },
    PedalCategory::kGainAndDirt);

#endif /* HARD_CLIP_PEDAL_H */