#ifndef COMPRESSOR_PEDAL_H
#define COMPRESSOR_PEDAL_H

#include <algorithm>
#include <cmath>
#include <cstdint>

// dynamic.hpp needs these to be included.
#include "q/support/base.hpp"
#include "q/support/frequency.hpp"
#include "q/support/literals.hpp"

#include "pedal.h"
#include "pedal_registry.h"
#include "q/fx/dynamic.hpp"
#include "q/fx/envelope.hpp"
#include "signal_type.h"

// Compresses the input signal.
class CompressorPedal : public PedalBase<CompressorPedal> {
 public:
  std::string Category() const override {
    return PedalCategory::kDynamicsAndPitch;
  }

  CompressorPedal(double attack_seconds, double release_seconds)
      : attack_seconds_(std::clamp(attack_seconds, 0.001, 5.0)),
        release_seconds_(std::clamp(release_seconds, 0.001, 5.0)),
        envelope_tracker_(attack_seconds_, release_seconds_,
                          /* sample_rate= */ 44100) {}

  SignalType Transform(SignalType signal) override {
    // Take the absolute value of the signal here because we only care about its
    // amplitude, not its sign, when performing compression.
    const SignalType compression_gain =
        SignalType(compressor_(envelope_tracker_(std::abs(signal))));

    return static_cast<SignalType>(signal * compression_gain * makeup_gain_);
  }

  void SetSampleRate(std::uint32_t sample_rate) override {
    if (sample_rate == 0) {
      return;
    }
    sample_rate_ = sample_rate;
    envelope_tracker_.config(attack_seconds_, release_seconds_, sample_rate_);
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = "Compressor";

    info.knobs = {
        PedalKnob{
            .name = "attack", .value = attack_seconds_, .tweak_amount = 0.005},
        PedalKnob{
            .name = "release", .value = release_seconds_, .tweak_amount = 0.02},
        PedalKnob{
            .name = "threshold", .value = threshold_, .tweak_amount = 0.02},
        PedalKnob{.name = "ratio", .value = ratio_, .tweak_amount = 0.05},
        PedalKnob{
            .name = "makeup_gain", .value = makeup_gain_, .tweak_amount = 0.1},
    };
    return info;
  }

  void AdjustKnob(const PedalKnob& pedal_knob) override {
    if (!std::isfinite(pedal_knob.value)) {
      return;
    }
    if (pedal_knob.name == "attack") {
      attack_seconds_ = std::clamp(pedal_knob.value, 0.001, 5.0);
      envelope_tracker_.config(attack_seconds_, release_seconds_, sample_rate_);
    } else if (pedal_knob.name == "release") {
      release_seconds_ = std::clamp(pedal_knob.value, 0.001, 5.0);
      envelope_tracker_.config(attack_seconds_, release_seconds_, sample_rate_);
    } else if (pedal_knob.name == "threshold") {
      threshold_ = static_cast<float>(std::clamp(pedal_knob.value, 0.001, 1.0));
      compressor_.threshold(threshold_);
    } else if (pedal_knob.name == "ratio") {
      ratio_ = static_cast<float>(std::clamp(pedal_knob.value, 0.01, 1.0));
      compressor_.ratio(ratio_);
    } else if (pedal_knob.name == "makeup_gain") {
      makeup_gain_ = std::clamp(pedal_knob.value, 0.0, 10.0);
    }
  }

 private:
  double attack_seconds_;
  double release_seconds_;
  float threshold_ = 0.08f;
  float ratio_ = 0.25f;
  double makeup_gain_ = 1.5;

  cycfi::q::compressor compressor_{threshold_, ratio_};
  cycfi::q::envelope_follower envelope_tracker_;
};

REGISTER_PEDAL(
    "Compressor",
    []() {
      return std::unique_ptr<Pedal>(new CompressorPedal(
          /* attack_seconds= */ 0.01, /* release_seconds= */ 0.15));
    },
    PedalCategory::kDynamicsAndPitch);

#endif /* COMPRESSOR_PEDAL_H */
