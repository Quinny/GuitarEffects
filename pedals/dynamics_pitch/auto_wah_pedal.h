#ifndef AUTO_WAH_PEDAL_H
#define AUTO_WAH_PEDAL_H

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "q/support/base.hpp"
#include "q/support/frequency.hpp"
#include "q/support/literals.hpp"

#include "pedal.h"
#include "pedal_registry.h"
#include "q/fx/biquad.hpp"
#include "q/fx/envelope.hpp"

class AutoWahPedal : public PedalBase<AutoWahPedal> {
public:
  AutoWahPedal() { ReconfigureFilters(min_frequency_); }

  std::string Category() const override {
    return PedalCategory::kDynamicsAndPitch;
  }

  SignalType Transform(SignalType signal) override {
    const float abs_s = std::abs(signal);
    const float fast_env = fast_envelope_(abs_s);
    // Slow peak reference automatically adapts sensitivity between quiet
    // passive guitar pickups (~0.03-0.10 peak) and hotter line/demo signals
    // (~0.35 peak), while keeping a floor so idle noise never triggers sweeps.
    const float ref_peak = std::max(slow_peak_(abs_s), 0.025f);

    // Decimate filter coefficient recalculation to every 16 samples (~0.36ms
    // at 44.1kHz) to avoid per-sample sin/cos overhead while remaining smooth.
    if ((sample_counter_++ & 15) == 0) {
      const double max_nyquist = sample_rate_ * 0.45;
      const double norm_env = (fast_env / ref_peak) * responsiveness_;
      const double sweep = 1.0 - std::exp(-norm_env);
      // Exponential (octave-linear) sweep gives equal travel across low/mid/high
      // vocal vowel formants.
      const double ratio = max_frequency_ / std::max(min_frequency_, 20.0);
      const double cut_off = std::clamp(
          min_frequency_ * std::pow(ratio, sweep), 20.0, max_nyquist);
      bandpass_.config(cut_off, sample_rate_, q_);
    }

    // Compensate for narrow-band energy loss so the resonant wah formant jumps
    // out at unity perceived loudness like an analog inductor wah.
    const double makeup_gain = std::sqrt(q_) * 1.6;
    const double wet_signal = bandpass_(signal) * makeup_gain;
    return static_cast<SignalType>((filter_mix_ * wet_signal) +
                                   (1.0 - filter_mix_) * signal);
  }

  void SetSampleRate(std::uint32_t sample_rate) override {
    if (sample_rate == 0) {
      return;
    }
    sample_rate_ = sample_rate;
    fast_envelope_.config(0.002, 0.14, sample_rate_);
    slow_peak_.release(2.5f, sample_rate_);
    ClampParameters();
    ReconfigureFilters(min_frequency_);
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = "AutoWah";

    info.knobs = {
        PedalKnob{
            .name = "max_frequency_hz",
            .value = max_frequency_,
            .tweak_amount = 100,
        },
        PedalKnob{
            .name = "min_frequency_hz",
            .value = min_frequency_,
            .tweak_amount = 50,
        },
        PedalKnob{
            .name = "responsiveness",
            .value = responsiveness_,
            .tweak_amount = 0.2,
        },
        PedalKnob{
            .name = "q",
            .value = q_,
            .tweak_amount = 0.25,
        },
        PedalKnob{
            .name = "filter_mix",
            .value = filter_mix_,
            .tweak_amount = 0.1,
        },
    };
    return info;
  }

  void AdjustKnob(const PedalKnob& knob) override {
    if (!std::isfinite(knob.value)) {
      return;
    }
    if (knob.name == "max_frequency_hz") {
      max_frequency_ = knob.value;
    } else if (knob.name == "min_frequency_hz") {
      min_frequency_ = knob.value;
    } else if (knob.name == "responsiveness") {
      responsiveness_ = knob.value;
    } else if (knob.name == "q") {
      q_ = knob.value;
    } else if (knob.name == "filter_mix") {
      filter_mix_ = knob.value;
    }

    ClampParameters();
    ReconfigureFilters(min_frequency_);
  }

private:
  void ClampParameters() {
    const double max_nyquist = sample_rate_ * 0.45;
    min_frequency_ = std::clamp(min_frequency_, 20.0, max_nyquist);
    max_frequency_ = std::clamp(max_frequency_, min_frequency_, max_nyquist);
    responsiveness_ = std::clamp(responsiveness_, 0.1, 20.0);
    q_ = std::clamp(q_, 0.5, 15.0);
    filter_mix_ = std::clamp(filter_mix_, 0.0, 1.0);
  }

  void ReconfigureFilters(double freq) {
    bandpass_.config(freq, sample_rate_, q_);
  }

  cycfi::q::bandpass_cpg bandpass_{320, 44100, 3.5};

  // Fast 2ms attack catches pick transients immediately; 140ms release yields
  // a vocal wah sweep decay.
  cycfi::q::envelope_follower fast_envelope_{/* attack_seconds= */ 0.002,
                                             /* release_seconds= */ 0.14,
                                             /* sample_rate= */ 44100};
  // Slow peak tracker (~2.5s decay) adapts to instrument output level.
  cycfi::q::peak_envelope_follower slow_peak_{/* release_seconds= */ 2.5,
                                              /* sample_rate= */ 44100};

  double max_frequency_ = 2400;
  double min_frequency_ = 320;
  double responsiveness_ = 1.8;
  double q_ = 3.5;
  double filter_mix_ = 1.0;
  unsigned int sample_counter_ = 0;
};

REGISTER_PEDAL(
    "AutoWah",
    []() { return std::unique_ptr<Pedal>(new AutoWahPedal()); },
    PedalCategory::kDynamicsAndPitch);

#endif /* AUTO_WAH_PEDAL_H */
