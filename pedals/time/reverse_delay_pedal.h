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

// Dual-overlapping Hann-windowed reverse delay for click-free reverse echoes.
class ReverseDelayPedal : public PedalBase<ReverseDelayPedal> {
public:
  std::string Category() const override {
    return PedalCategory::kTimeAndSpace;
  }

  ReverseDelayPedal(double delay_seconds, double delay_blend)
      : delay_seconds_(std::clamp(delay_seconds, 0.02, 5.0)),
        delay_blend_(std::clamp(delay_blend, 0.0, 1.0)) {
    RebuildBuffer();
  }

  SignalType Transform(SignalType signal) override {
    const std::size_t buf_size = delay_buffer_.size();
    delay_buffer_[write_index_] = signal;
    write_index_ = (write_index_ + 1) % buf_size;

    // Reset each reverse grain at its zero-weight boundary so it always reads
    // strictly behind the write head without crossing it.
    if (pos_a_ == 0) {
      read_a_ = (write_index_ + buf_size - 1) % buf_size;
    }
    const std::size_t pos_b = (pos_a_ + grain_samples_ / 2) % grain_samples_;
    if (pos_b == 0) {
      read_b_ = (write_index_ + buf_size - 1) % buf_size;
    }

    static constexpr double kTwoPi = 6.28318530717958647692;
    const double weight_a =
        0.5 * (1.0 - std::cos(kTwoPi * static_cast<double>(pos_a_) /
                              static_cast<double>(grain_samples_)));
    const double weight_b = 1.0 - weight_a;

    const double reverse_sample =
        delay_buffer_[read_a_] * weight_a + delay_buffer_[read_b_] * weight_b;

    read_a_ = (read_a_ + buf_size - 1) % buf_size;
    read_b_ = (read_b_ + buf_size - 1) % buf_size;
    pos_a_ = (pos_a_ + 1) % grain_samples_;

    return static_cast<SignalType>(((1.0 - delay_blend_) * signal) +
                                   (reverse_sample * delay_blend_));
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
      delay_seconds_ = std::clamp(knob.value, 0.02, 5.0);
      RebuildBuffer();
    } else if (knob.name == "delay_blend") {
      delay_blend_ = std::clamp(knob.value, 0.0, 1.0);
    }
  }

private:
  void RebuildBuffer() {
    grain_samples_ = std::max<std::size_t>(
        4, static_cast<std::size_t>(delay_seconds_ * sample_rate_));
    // Ensure even grain length so half-grain offset is exact.
    if (grain_samples_ % 2 != 0) {
      ++grain_samples_;
    }
    delay_buffer_.assign(grain_samples_ * 2, 0.0f);
    write_index_ = 0;
    read_a_ = delay_buffer_.size() - 1;
    read_b_ = delay_buffer_.size() - 1;
    pos_a_ = 0;
  }

  double delay_seconds_;
  double delay_blend_;
  std::size_t grain_samples_ = 0;
  std::size_t write_index_ = 0;
  std::size_t read_a_ = 0;
  std::size_t read_b_ = 0;
  std::size_t pos_a_ = 0;
  std::vector<SignalType> delay_buffer_;
};

REGISTER_PEDAL(
    "ReverseDelay",
    []() {
      return std::unique_ptr<Pedal>(
          new ReverseDelayPedal(/* delay_seconds =*/0.5,
                                /* delay_blend= */ 0.7));
    },
    PedalCategory::kTimeAndSpace);

#endif /* REVERSE_DELAY_PEDAL_H */
