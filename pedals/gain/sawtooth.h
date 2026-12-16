#ifndef SAWTOOTH_PEDAL_H
#define SAWTOOTH_PEDAL_H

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
#include "signal_type.h"

// A pedal which shapes the guitar waveform into a bright sawtooth-like synth
// wave while tracking the player's envelope dynamics.
class SawtoothPedal : public PedalBase<SawtoothPedal> {
public:
  std::string Category() const override {
    return PedalCategory::kGainAndDirt;
  }

  SignalType Transform(SignalType signal) override {
    const float env = envelope_(std::abs(signal));
    // Normalize by current envelope so sawtooth shaping works consistently
    // across quiet and loud picking without amplifying idle noise.
    const float denom = std::max(env, 0.02f);
    const float norm = std::clamp(signal / denom, -1.0f, 1.0f);
    const float saw =
        norm >= 0.0f ? (2.0f * norm - 1.0f) : (2.0f * norm + 1.0f);
    const float shaped = tone_lowpass_(saw * env);
    return static_cast<SignalType>(mix_ * shaped + (1.0 - mix_) * signal);
  }

  void SetSampleRate(std::uint32_t sample_rate) override {
    if (sample_rate == 0) {
      return;
    }
    sample_rate_ = sample_rate;
    envelope_.config(0.002, 0.15, sample_rate_);
    tone_lowpass_.config(std::min(5500.0, sample_rate_ * 0.45), sample_rate_,
                         0.707);
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = "Sawtooth";
    info.knobs = {
        PedalKnob{.name = "mix", .value = mix_, .tweak_amount = 0.1},
    };
    return info;
  }

  void AdjustKnob(const PedalKnob& knob) override {
    if (knob.name == "mix" && std::isfinite(knob.value)) {
      mix_ = std::clamp(knob.value, 0.0, 1.0);
    }
  }

private:
  cycfi::q::envelope_follower envelope_{0.002, 0.15, 44100};
  cycfi::q::lowpass tone_lowpass_{5500.0, 44100, 0.707};
  double mix_ = 1.0;
};

REGISTER_PEDAL(
    "Sawtooth",
    []() { return std::unique_ptr<Pedal>(new SawtoothPedal()); },
    PedalCategory::kGainAndDirt);

#endif /* SAWTOOTH_PEDAL_H */
