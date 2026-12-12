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

  SignalType Transform(SignalType signal) override {
    const float env = envelope_tracker_(std::abs(signal));

    // Decimate filter coefficient recalculation to every 16 samples (~0.36ms
    // at 44.1kHz) to avoid per-sample sin/cos overhead while remaining smooth.
    if ((sample_counter_++ & 15) == 0) {
      const double max_nyquist = sample_rate_ * 0.45;
      const double cut_off = std::clamp(
          min_frequency_ +
              (max_frequency_ - min_frequency_) * (env * responsiveness_),
          20.0, max_nyquist);
      lowpass_.config(cut_off, sample_rate_, q_);
      bandpass_.config(cut_off, sample_rate_, q_);
    }

    // Mix the output of the filters with the dry signal.
    const auto filter_signal = bandpass_(lowpass_(signal));
    return static_cast<SignalType>((filter_mix_ * filter_signal) +
                                   (1.0 - filter_mix_) * signal);
  }

  void SetSampleRate(std::uint32_t sample_rate) override {
    if (sample_rate == 0) {
      return;
    }
    sample_rate_ = sample_rate;
    envelope_tracker_.config(0.015, 0.015, sample_rate_);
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
            .tweak_amount = 100,
        },
        PedalKnob{
            .name = "responsiveness",
            .value = responsiveness_,
            .tweak_amount = 0.1,
        },
        PedalKnob{
            .name = "q",
            .value = q_,
            .tweak_amount = 0.1,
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
    responsiveness_ = std::clamp(responsiveness_, 0.0, 20.0);
    q_ = std::clamp(q_, 0.1, 20.0);
    filter_mix_ = std::clamp(filter_mix_, 0.0, 1.0);
  }

  void ReconfigureFilters(double freq) {
    lowpass_.config(freq, sample_rate_, q_);
    bandpass_.config(freq, sample_rate_, q_);
  }

  cycfi::q::lowpass lowpass_{2000, 44100, 2.5};
  cycfi::q::bandpass_csg bandpass_{2000, 44100, 2.5};

  // Set attack and release very low so they respond quickly to playing
  // dynamics.
  cycfi::q::envelope_follower envelope_tracker_{/* attack_seconds= */ 0.015,
                                                /* release_seconds= */ 0.015,
                                                /* sample_rate= */ 44100};

  double max_frequency_ = 2000;
  double min_frequency_ = 20;
  double responsiveness_ = 2.5;
  double q_ = 2.5;
  double filter_mix_ = 1.0;
  unsigned int sample_counter_ = 0;
};

REGISTER_PEDAL("AutoWah",
               []() { return std::unique_ptr<Pedal>(new AutoWahPedal()); });

#endif /* AUTO_WAH_PEDAL_H */
