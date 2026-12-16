#ifndef WAVE_SHAPER_PEDAL_H
#define WAVE_SHAPER_PEDAL_H

#include <algorithm>
#include <cmath>

#include "fx/wave_shaper.h"
#include "pedal.h"
#include "signal_type.h"

// A base class for pedals which apply a wave shaping operation.
class WaveShaperPedal : public Pedal {
 public:
  std::string Category() const override {
    return PedalCategory::kGainAndDirt;
  }

  virtual std::string GetName() = 0;

  // The curve function which will be used for the basis of shaping.
  virtual SignalType Curve(SignalType x) = 0;

  SignalType Transform(SignalType input) override {
    return wave_shaper_(input);
  }

  void TransformBlock(SignalType* buffer, unsigned int num_frames) override {
    for (unsigned int i = 0; i < num_frames; ++i) {
      buffer[i] = wave_shaper_(buffer[i]);
    }
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = GetName();

    info.knobs = {
        PedalKnob{.name = "curve_points",
                  .value = static_cast<double>(curve_points_),
                  .tweak_amount = 100},
        PedalKnob{.name = "amplitude_multiplier",
                  .value = amplitude_multiplier_,
                  .tweak_amount = 0.1},
        PedalKnob{.name = "period_multiplier",
                  .value = period_multiplier_,
                  .tweak_amount = 1.0},
    };
    return info;
  }

  void AdjustKnob(const PedalKnob& pedal_knob) override {
    if (!std::isfinite(pedal_knob.value)) {
      return;
    }
    if (pedal_knob.name == "curve_points") {
      curve_points_ = std::clamp(static_cast<int>(pedal_knob.value), 16, 65536);
    } else if (pedal_knob.name == "amplitude_multiplier") {
      amplitude_multiplier_ = std::clamp(pedal_knob.value, 0.0, 2.0);
    } else if (pedal_knob.name == "period_multiplier") {
      period_multiplier_ = std::clamp(pedal_knob.value, 0.1, 100.0);
    }

    Update();
  }

 protected:
  void Update() {
    wave_shaper_ = {[this](SignalType x) {
                      return static_cast<SignalType>(
                          Curve(static_cast<SignalType>(x * period_multiplier_)) *
                          amplitude_multiplier_);
                    },
                    curve_points_};
  }

 private:
  int curve_points_ = 4096;
  double amplitude_multiplier_ = 0.7;
  double period_multiplier_ = 12.0;
  WaveShaper wave_shaper_{[](SignalType x) { return x; }, curve_points_};
};

#endif /* WAVE_SHAPER_PEDAL_H */
