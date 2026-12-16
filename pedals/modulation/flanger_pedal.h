#ifndef FLANGER_PEDAL_H
#define FLANGER_PEDAL_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "pedal.h"
#include "pedal_registry.h"
#include "signal_type.h"

// A pedal which modulates the delay amount using an LFO.
class FlangerPedal : public PedalBase<FlangerPedal> {
public:
  std::string Category() const override {
    return PedalCategory::kModulation;
  }

  FlangerPedal(double delay_seconds, double delay_blend)
      : delay_seconds_(std::clamp(delay_seconds, 0.01, 2.0)),
        delay_blend_(std::clamp(delay_blend, 0.0, 1.0)) {
    ClampParameters();
    RebuildBuffer();
  }

  SignalType Transform(SignalType signal) override {
    const std::size_t buf_size = delay_buffer_.size();

    const double max_offset = static_cast<double>(buf_size) - 1.0001;
    const double read_offset =
        std::clamp(MapPhaseToOffset() * sample_rate_, 0.0, max_offset);

    double delayed_pos = static_cast<double>(delay_index_) - read_offset;
    if (delayed_pos < 0.0) {
      delayed_pos += static_cast<double>(buf_size);
    }

    const std::size_t idx1 =
        static_cast<std::size_t>(delayed_pos) % buf_size;
    const std::size_t idx2 = (idx1 + 1) % buf_size;
    const double frac = delayed_pos - std::floor(delayed_pos);
    const double delayed_sample =
        delay_buffer_[idx1] * (1.0 - frac) + delay_buffer_[idx2] * frac;

    delay_buffer_[delay_index_] =
        static_cast<SignalType>(signal + delayed_sample * feedback_);
    delay_index_ = (delay_index_ + 1) % buf_size;

    return static_cast<SignalType>(signal + (delayed_sample * delay_blend_));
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
    info.name = "Flanger";

    info.knobs = {
        PedalKnob{
            .name = "seconds", .value = delay_seconds_, .tweak_amount = 0.1},
        PedalKnob{
            .name = "delay_blend", .value = delay_blend_, .tweak_amount = 0.1},
        PedalKnob{.name = "feedback", .value = feedback_, .tweak_amount = 0.1},
        PedalKnob{.name = "rate", .value = rate_, .tweak_amount = 0.1},
        PedalKnob{.name = "delay_start_seconds",
                  .value = delay_start_seconds_,
                  .tweak_amount = 0.0005},
        PedalKnob{.name = "delay_end_seconds",
                  .value = delay_end_seconds_,
                  .tweak_amount = 0.0005},
    };

    return info;
  }

  // Map the phase to the amount of delay offset in seconds.
  double MapPhaseToOffset() {
    return delay_start_seconds_ + slope_ * (GetNextPhase() + 1.0);
  }

  // Advance through the LFO curve and return the Y value.
  double GetNextPhase() {
    static constexpr double kTwoPi = 6.28318530717958647692;
    const double lfo = std::sin(kTwoPi * phase_);
    phase_ += rate_ / static_cast<double>(sample_rate_);
    if (phase_ >= 1.0) {
      phase_ -= std::floor(phase_);
    }
    return lfo;
  }

  void AdjustKnob(const PedalKnob& knob) override {
    if (!std::isfinite(knob.value)) {
      return;
    }
    bool rebuild_buffer = false;
    if (knob.name == "seconds") {
      delay_seconds_ = knob.value;
      rebuild_buffer = true;
    } else if (knob.name == "delay_blend") {
      delay_blend_ = knob.value;
    } else if (knob.name == "feedback") {
      feedback_ = knob.value;
    } else if (knob.name == "rate") {
      rate_ = knob.value;
    } else if (knob.name == "delay_start_seconds") {
      delay_start_seconds_ = knob.value;
    } else if (knob.name == "delay_end_seconds") {
      delay_end_seconds_ = knob.value;
    }

    ClampParameters();
    if (rebuild_buffer) {
      RebuildBuffer();
    }
  }

private:
  void ClampParameters() {
    delay_seconds_ = std::clamp(delay_seconds_, 0.01, 2.0);
    delay_blend_ = std::clamp(delay_blend_, 0.0, 1.0);
    feedback_ = std::clamp(feedback_, -0.85, 0.85);
    rate_ = std::clamp(rate_, 0.0, 20.0);
    delay_start_seconds_ =
        std::clamp(delay_start_seconds_, 0.0, delay_seconds_ - 0.001);
    delay_end_seconds_ = std::clamp(delay_end_seconds_, delay_start_seconds_,
                                    delay_seconds_ - 0.0005);
    slope_ = (delay_end_seconds_ - delay_start_seconds_) / 2.0;
  }

  void RebuildBuffer() {
    const std::size_t size = std::max<std::size_t>(
        2, static_cast<std::size_t>(delay_seconds_ * sample_rate_));
    delay_index_ = 0;
    delay_buffer_.assign(size, 0.0f);
  }

  double delay_seconds_;
  double delay_blend_;
  double feedback_ = 0.4;
  std::size_t delay_index_ = 0;
  // Controls the speed at which we move through the LFO curve.
  double rate_ = 0.5;
  // Current x value in the LFO curve.
  double phase_ = 0.0;
  std::vector<SignalType> delay_buffer_;
  // Range of the delay modulation in seconds.
  double delay_start_seconds_ = 0.0005;
  double delay_end_seconds_ = 0.005;
  // Precomputed the slope for mapping between the LFO output to the delay
  // range.
  double slope_ = 0.0;
};

REGISTER_PEDAL(
    "Flanger",
    []() {
      return std::unique_ptr<Pedal>(
          new FlangerPedal(/* delay_seconds =*/1, /* delay_blend= */ 0.7));
    },
    PedalCategory::kModulation);

#endif /* FLANGER_PEDAL_H */
