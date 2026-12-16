#ifndef FUZZ_PEDAL_H
#define FUZZ_PEDAL_H

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "q/support/base.hpp"
#include "q/support/frequency.hpp"
#include "q/support/literals.hpp"

#include "pedal.h"
#include "pedal_registry.h"
#include "q/fx/biquad.hpp"
#include "signal_type.h"

// Classic guitar fuzz topology:
//   input -> pre-highpass (sub-bass cleanup)
//         -> high-gain asymmetric hard/soft clipping
//         -> post-clipping tone lowpass (tames harsh aliasing/fizz)
//         -> output level trim
class FuzzPedal : public PedalBase<FuzzPedal> {
 public:
  FuzzPedal() { ConfigureFilters(); }

  std::string Category() const override {
    return PedalCategory::kGainAndDirt;
  }

  SignalType Transform(SignalType signal) override {
    // 1. Tighten sub-bass before fuzz so low strings don't turn muddy.
    const double cleaned = pre_highpass_(signal);

    // 2. High-gain asymmetric clipping for thick, harmonically rich fuzz.
    const double driven = cleaned * boost_ + asymmetry_;
    double fuzzed = std::tanh(driven);
    // Push harder toward square-wave sustain at high boost settings.
    fuzzed = std::clamp(fuzzed * 1.35, -1.0, 1.0);
    // Remove DC offset introduced by asymmetric bias.
    fuzzed -= dc_offset_;

    // 3. Tone lowpass shapes the fizz and keeps fat low-end intact.
    const float toned = tone_lowpass_(static_cast<SignalType>(fuzzed));
    return static_cast<SignalType>(toned * output_gain_);
  }

  void SetSampleRate(std::uint32_t sample_rate) override {
    if (sample_rate == 0) {
      return;
    }
    sample_rate_ = sample_rate;
    tone_hz_ = std::clamp(tone_hz_, 300.0, sample_rate_ * 0.45);
    ConfigureFilters();
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = "Fuzz";
    info.knobs = {
        PedalKnob{.name = "boost", .value = boost_, .tweak_amount = 5.0},
        PedalKnob{.name = "tone_hz", .value = tone_hz_, .tweak_amount = 200.0},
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
      boost_ = std::clamp(pedal_knob.value, 1.0, 200.0);
    } else if (pedal_knob.name == "tone_hz") {
      tone_hz_ = std::clamp(pedal_knob.value, 300.0, sample_rate_ * 0.45);
      tone_lowpass_.config(tone_hz_, sample_rate_, 0.707);
    } else if (pedal_knob.name == "output_gain" ||
               pedal_knob.name == "frequency_multipler") {
      output_gain_ = std::clamp(pedal_knob.value, 0.0, 2.0);
    }
  }

 private:
  void ConfigureFilters() {
    pre_highpass_.config(90.0, sample_rate_, 0.707);
    tone_lowpass_.config(tone_hz_, sample_rate_, 0.707);
    dc_offset_ = std::clamp(std::tanh(asymmetry_) * 1.35, -1.0, 1.0);
  }

  double boost_ = 45.0;
  double tone_hz_ = 3800.0;
  double output_gain_ = 0.5;
  double asymmetry_ = 0.15;
  double dc_offset_ = 0.0;

  cycfi::q::highpass pre_highpass_{90.0, 44100, 0.707};
  cycfi::q::lowpass tone_lowpass_{3800.0, 44100, 0.707};
};

REGISTER_PEDAL(
    "Fuzz",
    []() { return std::unique_ptr<Pedal>(new FuzzPedal()); },
    PedalCategory::kGainAndDirt);

#endif /* FUZZ_PEDAL_H */
