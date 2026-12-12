#ifndef SAWTOOTH_PEDAL_H
#define SAWTOOTH_PEDAL_H

#include <algorithm>
#include <cmath>

#include "pedal.h"
#include "pedal_registry.h"
#include "signal_type.h"

// A pedal which produces a saw tooth like wave form.
//
// https://en.wikipedia.org/wiki/Sawtooth_wave
class SawtoothPedal : public PedalBase<SawtoothPedal> {
public:
  SignalType Transform(SignalType signal) override {
    // If the signal is moving away from zero let it continue, otherwise drop
    // it to create a sawtooth edge, blended with the dry signal.
    const SignalType shaped =
        std::abs(signal) > std::abs(last_frame_) ? signal : 0.0f;
    last_frame_ = signal;
    return static_cast<SignalType>(mix_ * shaped + (1.0 - mix_) * signal);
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
  SignalType last_frame_ = 0.0f;
  double mix_ = 1.0;
};

REGISTER_PEDAL("Sawtooth",
               []() { return std::unique_ptr<Pedal>(new SawtoothPedal()); });

#endif /* SAWTOOTH_PEDAL_H */
