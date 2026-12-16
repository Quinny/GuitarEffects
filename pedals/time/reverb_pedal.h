#ifndef REVERB_PEDAL_H
#define REVERB_PEDAL_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "pedal.h"
#include "pedal_registry.h"
#include "q/fx/biquad.hpp"
#include "signal_type.h"

// Reverb based on Schroeder's algorithm: 4 parallel feedback comb filters with
// mutually non-harmonic delay times + 2 series all-pass filters.
class ReverbPedal : public PedalBase<ReverbPedal> {
public:
  std::string Category() const override {
    return PedalCategory::kTimeAndSpace;
  }

  ReverbPedal(double delay_seconds, double delay_blend)
      : delay_seconds_(std::clamp(delay_seconds, 0.01, 1.0)),
        delay_blend_(std::clamp(delay_blend, 0.0, 1.0)) {
    RebuildCombs();
    ConfigureAllpasses();
  }

  SignalType Transform(SignalType signal) override {
    double comb_sum = 0.0;
    for (auto& comb : combs_) {
      comb_sum += comb.Process(signal, static_cast<SignalType>(decay_),
                               static_cast<SignalType>(damping_));
    }

    SignalType wet = static_cast<SignalType>(comb_sum * 0.25);
    for (auto& allpass : allpasses_) {
      wet = allpass(wet);
    }

    return static_cast<SignalType>(signal * (1.0 - 0.5 * delay_blend_) +
                                   wet * delay_blend_);
  }

  void SetSampleRate(std::uint32_t sample_rate) override {
    if (sample_rate == 0 || sample_rate == sample_rate_) {
      return;
    }
    sample_rate_ = sample_rate;
    allpass_hz_ = std::clamp(allpass_hz_, 20.0, sample_rate_ * 0.45);
    RebuildCombs();
    ConfigureAllpasses();
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = "Reverb";

    info.knobs = {
        PedalKnob{
            .name = "seconds", .value = delay_seconds_, .tweak_amount = 0.01},
        PedalKnob{
            .name = "delay_blend", .value = delay_blend_, .tweak_amount = 0.1},
        PedalKnob{.name = "decay", .value = decay_, .tweak_amount = 0.05},
        PedalKnob{.name = "damping", .value = damping_, .tweak_amount = 0.1},
        PedalKnob{
            .name = "allpass_hz", .value = allpass_hz_, .tweak_amount = 100},
        PedalKnob{.name = "q", .value = q_, .tweak_amount = 0.1},
    };

    return info;
  }

  void AdjustKnob(const PedalKnob& knob) override {
    if (!std::isfinite(knob.value)) {
      return;
    }
    if (knob.name == "seconds") {
      delay_seconds_ = std::clamp(knob.value, 0.01, 1.0);
      RebuildCombs();
    } else if (knob.name == "delay_blend") {
      delay_blend_ = std::clamp(knob.value, 0.0, 1.0);
    } else if (knob.name == "decay") {
      decay_ = std::clamp(knob.value, 0.0, 0.92);
    } else if (knob.name == "damping") {
      damping_ = std::clamp(knob.value, 0.0, 0.9);
    } else if (knob.name == "allpass_hz") {
      allpass_hz_ = std::clamp(knob.value, 20.0, sample_rate_ * 0.45);
      ConfigureAllpasses();
    } else if (knob.name == "q") {
      q_ = std::clamp(knob.value, 0.1, 10.0);
      ConfigureAllpasses();
    }
  }

private:
  struct FeedbackComb {
    void Resize(std::size_t samples) {
      buffer.assign(std::max<std::size_t>(1, samples), 0.0f);
      index = 0;
      filter_store = 0.0f;
    }

    SignalType Process(SignalType input, SignalType feedback, SignalType damp) {
      const SignalType delayed = buffer[index];
      filter_store = delayed * (1.0f - damp) + filter_store * damp;
      buffer[index] = input + filter_store * feedback;
      index = (index + 1) % buffer.size();
      return delayed;
    }

    std::vector<SignalType> buffer;
    std::size_t index = 0;
    SignalType filter_store = 0.0f;
  };

  void RebuildCombs() {
    static constexpr std::array<double, 4> kRatios = {0.742, 0.853, 0.931, 1.0};
    for (std::size_t i = 0; i < combs_.size(); ++i) {
      const std::size_t samples = std::max<std::size_t>(
          1, static_cast<std::size_t>(delay_seconds_ * kRatios[i] * sample_rate_));
      combs_[i].Resize(samples);
    }
  }

  void ConfigureAllpasses() {
    for (auto& allpass : allpasses_) {
      allpass.config(allpass_hz_, sample_rate_, q_);
    }
  }

  double delay_seconds_;
  double delay_blend_;
  double decay_ = 0.8;
  double damping_ = 0.35;
  double allpass_hz_ = 1200;
  double q_ = 0.7;
  std::array<FeedbackComb, 4> combs_;
  std::array<cycfi::q::allpass, 2> allpasses_{
      cycfi::q::allpass{1200, 44100, 0.7},
      cycfi::q::allpass{1200, 44100, 0.7},
  };
};

REGISTER_PEDAL(
    "Reverb",
    []() {
      return std::unique_ptr<Pedal>(
          new ReverbPedal(/* delay_seconds =*/0.045, /* delay_blend= */ 0.35));
    },
    PedalCategory::kTimeAndSpace);

#endif /* REVERB_PEDAL_H */
