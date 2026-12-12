#ifndef FUZZ_PEDAL_H
#define FUZZ_PEDAL_H

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "q/support/base.hpp"
#include "q/support/frequency.hpp"
#include "q/support/literals.hpp"

#include "fx/wave_shaper.h"
#include "pedal.h"
#include "pedal_registry.h"
#include "q/fx/biquad.hpp"
#include "signal_type.h"

// A pedal which creates a fuzz effect by applying soft/hard saturation to the
// input signal.
class FuzzPedal : public PedalBase<FuzzPedal> {
 public:
  SignalType Transform(SignalType signal) override {
    signal = shaper_(signal);
    signal = bandpass_(static_cast<SignalType>(signal * output_gain_));
    return signal;
  }

  void SetSampleRate(std::uint32_t sample_rate) override {
    if (sample_rate == 0) {
      return;
    }
    sample_rate_ = sample_rate;
    bandpass_.config(std::min(1200.0, sample_rate_ * 0.45), sample_rate_);
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = "Fuzz";
    info.knobs = {
        PedalKnob{.name = "boost", .value = boost_, .tweak_amount = 0.5},
        PedalKnob{.name = "output_gain",
                  .value = output_gain_,
                  .tweak_amount = 0.1},
    };
    return info;
  }

  void AdjustKnob(const PedalKnob& pedal_knob) override {
    if (!std::isfinite(pedal_knob.value)) {
      return;
    }
    if (pedal_knob.name == "boost") {
      boost_ = std::clamp(pedal_knob.value, 0.1, 100.0);
      shaper_ = {[this](SignalType x) { return Curve(x); }, 4096};
    } else if (pedal_knob.name == "output_gain" ||
               pedal_knob.name == "frequency_multipler") {
      output_gain_ = std::clamp(pedal_knob.value, 0.0, 2.0);
    }
  }

 private:
  SignalType Curve(SignalType x) const {
    const double y = std::tanh(static_cast<double>(x) * boost_);
    return static_cast<SignalType>(std::clamp(y, -1.0, 1.0));
  }

  double boost_ = 10.0;
  double output_gain_ = 1.0;

  cycfi::q::bandpass_csg bandpass_{1200, 44100};
  WaveShaper shaper_{[this](SignalType x) { return Curve(x); }, 4096};
};

REGISTER_PEDAL("Fuzz",
               []() { return std::unique_ptr<Pedal>(new FuzzPedal()); });

#endif /* FUZZ_PEDAL_H */
