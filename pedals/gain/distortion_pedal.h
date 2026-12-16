#ifndef DISTORTION_PEDAL_H
#define DISTORTION_PEDAL_H

#include <algorithm>
#include <cmath>
#include <cstdint>

// biquad.h actually needs these to be imported and I'm too lazy to fork
// cycfi's repo and actually submit these changes.
#include "q/support/base.hpp"
#include "q/support/frequency.hpp"
#include "q/support/literals.hpp"

#include "fx/wave_shaper.h"
#include "pedal.h"
#include "pedal_registry.h"
#include "q/fx/biquad.hpp"
#include "signal_type.h"

// Standard guitar distortion topology:
//   input -> pre-highpass (~100 Hz to prevent low-end mud)
//         -> asymmetric soft-clipping waveshaper
//         -> post-clipping tone lowpass
//         -> output level
class DistortionPedal : public PedalBase<DistortionPedal> {
 public:
  std::string Category() const override {
    return PedalCategory::kGainAndDirt;
  }

  SignalType Transform(SignalType signal) override {
    const SignalType tightened = pre_highpass_(signal);
    const SignalType clipped = wave_shaper_(tightened);
    return static_cast<SignalType>(lowpass_(clipped) * level_);
  }

  void SetSampleRate(std::uint32_t sample_rate) override {
    if (sample_rate == 0) {
      return;
    }
    sample_rate_ = sample_rate;
    frequency_hz_ = std::clamp(frequency_hz_, 200.0, sample_rate_ * 0.45);
    pre_highpass_.config(100.0, sample_rate_, 0.707);
    lowpass_.config(frequency_hz_, sample_rate_, 0.707);
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = "Distortion";

    info.knobs = {
        PedalKnob{.name = "drive", .value = drive_, .tweak_amount = 2.0},
        PedalKnob{
            .name = "frequency_hz", .value = frequency_hz_, .tweak_amount = 200},
        PedalKnob{.name = "level", .value = level_, .tweak_amount = 0.1},
        PedalKnob{.name = "curve_sample",
                  .value = curve_sample_,
                  .tweak_amount = 100},
    };
    return info;
  }

  void AdjustKnob(const PedalKnob& pedal_knob) override {
    if (!std::isfinite(pedal_knob.value)) {
      return;
    }
    bool rebuild_curve = false;
    if (pedal_knob.name == "drive") {
      drive_ = std::clamp(pedal_knob.value, 1.0, 100.0);
      rebuild_curve = true;
    } else if (pedal_knob.name == "frequency_hz") {
      frequency_hz_ = std::clamp(pedal_knob.value, 200.0, sample_rate_ * 0.45);
      lowpass_.config(frequency_hz_, sample_rate_, 0.707);
    } else if (pedal_knob.name == "level") {
      level_ = std::clamp(pedal_knob.value, 0.0, 2.0);
    } else if (pedal_knob.name == "curve_sample") {
      curve_sample_ = std::clamp(pedal_knob.value, 16.0, 65536.0);
      rebuild_curve = true;
    }

    if (rebuild_curve) {
      wave_shaper_ = {[this](SignalType x) { return NonLinearity(x); },
                      static_cast<int>(curve_sample_)};
    }
  }

 private:
  SignalType NonLinearity(SignalType x) const {
    // Mild asymmetric soft-clipping produces richer tube-like even harmonics.
    const double driven = static_cast<double>(x) * drive_;
    const double shaped =
        driven >= 0.0 ? (driven / (1.0 + driven))
                      : (driven / (1.0 - 0.7 * driven));
    return static_cast<SignalType>(std::clamp(shaped, -1.0, 1.0));
  }

  double frequency_hz_ = 3500;
  double drive_ = 20.0;
  double level_ = 0.7;
  double curve_sample_ = 4096;

  cycfi::q::highpass pre_highpass_{100.0, 44100, 0.707};
  cycfi::q::lowpass lowpass_{frequency_hz_, 44100, 0.707};
  WaveShaper wave_shaper_{[this](SignalType x) { return NonLinearity(x); },
                          static_cast<int>(curve_sample_)};
};

REGISTER_PEDAL(
    "Distortion",
    []() { return std::unique_ptr<Pedal>(new DistortionPedal()); },
    PedalCategory::kGainAndDirt);

#endif /* DISTORTION_PEDAL_H */
