#ifndef ECHO_PEDAL_H
#define ECHO_PEDAL_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "pedal.h"
#include "pedal_registry.h"
#include "signal_type.h"

// Echos the input signal delayed back onto itself, decaying the echo at each
// step.
//
// The difference between echo and delay is that echo propagates the previous
// signal back into the buffer instead of overwriting with the input.
class EchoPedal : public PedalBase<EchoPedal> {
 public:
  std::string Category() const override {
    return PedalCategory::kTimeAndSpace;
  }

  EchoPedal(double echo_seconds, double decay_factor)
      : echo_seconds_(std::clamp(echo_seconds, 0.001, 5.0)),
        decay_factor_(std::clamp(decay_factor, 1.05, 20.0)) {
    RebuildBuffer();
  }

  SignalType Transform(SignalType signal) override {
    const SignalType delayed = echo_buffer_[echo_index_];
    // Gentle 1-pole lowpass damping in the feedback path for warm tape-like
    // repeats.
    feedback_lp_ =
        static_cast<SignalType>(feedback_lp_ + 0.4 * (delayed - feedback_lp_));
    echo_buffer_[echo_index_] =
        static_cast<SignalType>((feedback_lp_ + signal) / decay_factor_);
    echo_index_ = (echo_index_ + 1) % echo_buffer_.size();
    return static_cast<SignalType>(signal + delayed);
  }

  void SetSampleRate(std::uint32_t sample_rate) override {
    if (sample_rate == 0 || sample_rate == sample_rate_) {
      return;
    }
    sample_rate_ = sample_rate;
    RebuildBuffer();
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = "Echo";
    info.knobs = {
        PedalKnob{.name = "echo_seconds",
                  .value = echo_seconds_,
                  .tweak_amount = 0.1},
        PedalKnob{.name = "decay_factor",
                  .value = decay_factor_,
                  .tweak_amount = 0.2},
    };
    return info;
  }

  void AdjustKnob(const PedalKnob& pedal_knob) override {
    if (!std::isfinite(pedal_knob.value)) {
      return;
    }
    if (pedal_knob.name == "echo_seconds") {
      echo_seconds_ = std::clamp(pedal_knob.value, 0.001, 5.0);
      RebuildBuffer();
    } else if (pedal_knob.name == "decay_factor") {
      decay_factor_ = std::clamp(pedal_knob.value, 1.05, 20.0);
    }
  }

 private:
  void RebuildBuffer() {
    const std::size_t size = std::max<std::size_t>(
        1, static_cast<std::size_t>(echo_seconds_ * sample_rate_));
    echo_index_ = 0;
    feedback_lp_ = 0.0f;
    echo_buffer_.assign(size, 0.0f);
  }

  double echo_seconds_;
  double decay_factor_;
  std::size_t echo_index_ = 0;
  SignalType feedback_lp_ = 0.0f;
  std::vector<SignalType> echo_buffer_;
};

REGISTER_PEDAL(
    "Echo",
    []() {
      return std::unique_ptr<Pedal>(
          new EchoPedal(/* echo_seconds= */ 0.4, /* decay_factor= */ 2.0));
    },
    PedalCategory::kTimeAndSpace);

#endif /* ECHO_PEDAL_H */
