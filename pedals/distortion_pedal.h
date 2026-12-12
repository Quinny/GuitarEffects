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

class DistortionPedal : public PedalBase<DistortionPedal> {
 public:
  SignalType Transform(SignalType signal) override {
    return lowpass_(wave_shaper_(bandpass_(signal)));
  }

  void SetSampleRate(std::uint32_t sample_rate) override {
    if (sample_rate == 0) {
      return;
    }
    sample_rate_ = sample_rate;
    frequency_hz_ = std::clamp(frequency_hz_, 20.0, sample_rate_ * 0.45);
    bandpass_.config(frequency_hz_, sample_rate_);
    lowpass_.config(frequency_hz_, sample_rate_);
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = "Distortion";

    info.knobs = {
        PedalKnob{.name = "drive", .value = drive_, .tweak_amount = 0.5},
        PedalKnob{
            .name = "frequency_hz", .value = frequency_hz_, .tweak_amount = 50},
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
    bool update_filters = false;
    if (pedal_knob.name == "drive") {
      drive_ = std::clamp(pedal_knob.value, 0.1, 100.0);
      rebuild_curve = true;
    } else if (pedal_knob.name == "frequency_hz") {
      frequency_hz_ = std::clamp(pedal_knob.value, 20.0, sample_rate_ * 0.45);
      update_filters = true;
    } else if (pedal_knob.name == "curve_sample") {
      curve_sample_ = std::clamp(pedal_knob.value, 16.0, 65536.0);
      rebuild_curve = true;
    }

    if (update_filters) {
      bandpass_.config(frequency_hz_, sample_rate_);
      lowpass_.config(frequency_hz_, sample_rate_);
    }
    if (rebuild_curve) {
      wave_shaper_ = {[this](SignalType x) { return NonLinearity(x); },
                      static_cast<int>(curve_sample_)};
    }
  }

 private:
  SignalType NonLinearity(SignalType x) const {
    const double driven = static_cast<double>(x) * drive_;
    return static_cast<SignalType>(driven / (1.0 + std::abs(driven)));
  }

  double frequency_hz_ = 1000;
  double drive_ = 5.0;
  double curve_sample_ = 4096;

  cycfi::q::bandpass_csg bandpass_{frequency_hz_, 44100};
  cycfi::q::lowpass lowpass_{frequency_hz_, 44100};
  WaveShaper wave_shaper_{[this](SignalType x) { return NonLinearity(x); },
                          static_cast<int>(curve_sample_)};
};

REGISTER_PEDAL("Distortion",
               []() { return std::unique_ptr<Pedal>(new DistortionPedal()); });

#endif /* DISTORTION_PEDAL_H */
