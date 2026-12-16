#ifndef DELAY_PEDAL_H
#define DELAY_PEDAL_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "pedal.h"
#include "pedal_registry.h"
#include "signal_type.h"

// A pedal which produces a "delay" effect. This creates a ring buffer
// which holds `delay_seconds` frames and adds the input from `delay_seconds`
// frames ago to the current input. The "delayed" signal is decayed slightly to
// prevent it from overpowering the actual input.
class DelayPedal : public PedalBase<DelayPedal> {
 public:
  std::string Category() const override {
    return PedalCategory::kTimeAndSpace;
  }

  DelayPedal(double delay_seconds, double delay_blend)
      : delay_seconds_(std::clamp(delay_seconds, 0.001, 5.0)),
        delay_blend_(std::clamp(delay_blend, 0.0, 1.0)) {
    RebuildBuffer();
  }

  SignalType Transform(SignalType signal) override {
    const SignalType delayed = delay_buffer_[delay_index_];
    delay_buffer_[delay_index_] = signal;
    delay_index_ = (delay_index_ + 1) % delay_buffer_.size();
    return static_cast<SignalType>(signal + (delayed * delay_blend_));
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
    info.name = "Delay";

    info.knobs = {
        PedalKnob{
            .name = "seconds", .value = delay_seconds_, .tweak_amount = 0.1},
        PedalKnob{
            .name = "delay_blend", .value = delay_blend_, .tweak_amount = 0.1}};

    return info;
  }

  void AdjustKnob(const PedalKnob& knob) override {
    if (!std::isfinite(knob.value)) {
      return;
    }
    if (knob.name == "seconds") {
      delay_seconds_ = std::clamp(knob.value, 0.001, 5.0);
      RebuildBuffer();
    } else if (knob.name == "delay_blend") {
      delay_blend_ = std::clamp(knob.value, 0.0, 1.0);
    }
  }

 private:
  void RebuildBuffer() {
    const std::size_t size = std::max<std::size_t>(
        1, static_cast<std::size_t>(delay_seconds_ * sample_rate_));
    delay_index_ = 0;
    delay_buffer_.assign(size, 0.0f);
  }

  double delay_seconds_;
  double delay_blend_;
  std::size_t delay_index_ = 0;
  std::vector<SignalType> delay_buffer_;
};

REGISTER_PEDAL(
    "Delay",
    []() {
      return std::unique_ptr<Pedal>(
          new DelayPedal(/* delay_seconds =*/0.5, /* delay_blend= */ 0.2));
    },
    PedalCategory::kTimeAndSpace);

#endif /* DELAY_PEDAL_H */
