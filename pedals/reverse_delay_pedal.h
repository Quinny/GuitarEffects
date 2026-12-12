#ifndef REVERSE_DELAY_PEDAL_H
#define REVERSE_DELAY_PEDAL_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "pedal.h"
#include "pedal_registry.h"
#include "signal_type.h"

class ReverseDelayPedal : public PedalBase<ReverseDelayPedal> {
public:
  ReverseDelayPedal(double delay_seconds, double delay_blend)
      : delay_seconds_(std::clamp(delay_seconds, 0.01, 5.0)),
        delay_blend_(std::clamp(delay_blend, 0.0, 1.0)) {
    RebuildBuffer();
  }

  SignalType Transform(SignalType signal) override {
    const std::size_t buf_size = delay_buffer_.size();
    delay_buffer_[delay_write_index_] = signal;
    const std::size_t delay_read_index = buf_size - delay_write_index_ - 1;
    delay_write_index_ = (delay_write_index_ + 1) % buf_size;

    return static_cast<SignalType>(
        ((1.0 - delay_blend_) * signal) +
        (delay_buffer_[delay_read_index] * delay_blend_));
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
    info.name = "ReverseDelay";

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
      delay_seconds_ = std::clamp(knob.value, 0.01, 5.0);
      RebuildBuffer();
    } else if (knob.name == "delay_blend") {
      delay_blend_ = std::clamp(knob.value, 0.0, 1.0);
    }
  }

private:
  void RebuildBuffer() {
    const std::size_t size = std::max<std::size_t>(
        2, static_cast<std::size_t>(delay_seconds_ * 2.0 * sample_rate_));
    delay_buffer_.assign(size, 0.0f);
    delay_write_index_ = 0;
  }

  double delay_seconds_;
  double delay_blend_;
  std::size_t delay_write_index_ = 0;
  std::vector<SignalType> delay_buffer_;
};

REGISTER_PEDAL("ReverseDelay", []() {
  return std::unique_ptr<Pedal>(
      new ReverseDelayPedal(/* delay_seconds =*/0.8, /* delay_blend= */ 1.0));
});

#endif /* REVERSE_DELAY_PEDAL_H */
