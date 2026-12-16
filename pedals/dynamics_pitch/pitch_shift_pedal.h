#ifndef PITCH_SHIFT_PEDAL_H
#define PITCH_SHIFT_PEDAL_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "pedal.h"
#include "pedal_registry.h"
#include "signal_type.h"

// A pedal which shifts the pitch of the input signal by a given factor.
// Uses a dual-tap circular buffer with Hann crossfading to avoid wrap clicks.
class PitchShiftPedal : public PedalBase<PitchShiftPedal> {
public:
  std::string Category() const override {
    return PedalCategory::kDynamicsAndPitch;
  }

  PitchShiftPedal(double shift_factor, double buffer_size_seconds)
      : shift_factor_(std::clamp(shift_factor, 0.25, 4.0)),
        buffer_size_seconds_(std::clamp(buffer_size_seconds, 0.01, 2.0)) {
    RebuildBuffer();
  }

  SignalType Transform(SignalType signal) override {
    const std::size_t buf_size = buffer_.size();
    const double buf_size_d = static_cast<double>(buf_size);

    // Write to buffer
    buffer_[write_index_] = signal;
    write_index_ = (write_index_ + 1) % buf_size;

    // Advance primary read tap; secondary tap is always half a buffer away.
    read_index_ += shift_factor_;
    if (read_index_ >= buf_size_d) {
      read_index_ -= buf_size_d * std::floor(read_index_ / buf_size_d);
    }
    double read_index_b = read_index_ + 0.5 * buf_size_d;
    if (read_index_b >= buf_size_d) {
      read_index_b -= buf_size_d;
    }

    // Distance from write head normalizes to [0, 1); Hann window goes to 0
    // whenever a tap crosses the write head and sums to 1.0 across both taps.
    double dist_a = static_cast<double>(write_index_) - read_index_;
    if (dist_a < 0.0) {
      dist_a += buf_size_d;
    }
    static constexpr double kTwoPi = 6.28318530717958647692;
    const double weight_a =
        0.5 * (1.0 - std::cos(kTwoPi * dist_a / buf_size_d));
    const double weight_b = 1.0 - weight_a;

    const double sample_a = ReadInterpolated(read_index_);
    const double sample_b = ReadInterpolated(read_index_b);
    const double shifted = sample_a * weight_a + sample_b * weight_b;

    return static_cast<SignalType>((1.0 - mix_) * signal + mix_ * shifted);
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
    info.name = "PitchShift";
    info.knobs = {
        PedalKnob{.name = "shift_factor",
                  .value = shift_factor_,
                  .tweak_amount = 0.1},
        PedalKnob{.name = "buffer_size_seconds",
                  .value = buffer_size_seconds_,
                  .tweak_amount = 0.02},
        PedalKnob{.name = "mix", .value = mix_, .tweak_amount = 0.1},
    };
    return info;
  }

  void AdjustKnob(const PedalKnob& knob) override {
    if (!std::isfinite(knob.value)) {
      return;
    }
    if (knob.name == "shift_factor") {
      shift_factor_ = std::clamp(knob.value, 0.25, 4.0);
    } else if (knob.name == "buffer_size_seconds") {
      buffer_size_seconds_ = std::clamp(knob.value, 0.01, 2.0);
      RebuildBuffer();
    } else if (knob.name == "mix") {
      mix_ = std::clamp(knob.value, 0.0, 1.0);
    }
  }

private:
  double ReadInterpolated(double pos) const {
    const std::size_t buf_size = buffer_.size();
    const std::size_t index1 = static_cast<std::size_t>(pos) % buf_size;
    const std::size_t index2 = (index1 + 1) % buf_size;
    const double frac = pos - std::floor(pos);
    return buffer_[index1] * (1.0 - frac) + buffer_[index2] * frac;
  }

  void RebuildBuffer() {
    const std::size_t size = std::max<std::size_t>(
        4, static_cast<std::size_t>(buffer_size_seconds_ * sample_rate_));
    buffer_.assign(size, 0.0f);
    write_index_ = 0;
    read_index_ = 0.0;
  }

  double shift_factor_;
  double buffer_size_seconds_;
  double mix_ = 1.0;
  std::vector<SignalType> buffer_;
  std::size_t write_index_ = 0;
  double read_index_ = 0.0;
};

REGISTER_PEDAL(
    "PitchShift",
    []() {
      return std::unique_ptr<Pedal>(
          new PitchShiftPedal(/* shift_factor =*/1.5,
                              /* buffer_size_seconds= */ 0.06));
    },
    PedalCategory::kDynamicsAndPitch);

#endif /* PITCH_SHIFT_PEDAL_H */