#ifndef LOOPER_PEDAL_H
#define LOOPER_PEDAL_H

#include "pedal_registry.h"
#include "signal_type.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Records input signal and then re-loops it back continually.
//
// The loop blend controls the volume at which the loop is combined with the
// input signal. 1.0 means replay the loop at full volume at which it was
// recorded, 0.8 means 80%, etc.
class LooperPedal : public PedalBase<LooperPedal> {
public:
  enum class Mode {
    BYPASS,
    RECORD,
    REPLAY,
  };

  LooperPedal() { ReserveBuffer(); }

  std::string Category() const override {
    return PedalCategory::kAmpCabAndUtility;
  }

  SignalType Transform(SignalType signal) override {
    switch (mode_) {
    case Mode::BYPASS:
      return signal;
    case Mode::RECORD:
      if (loop_buffer_.size() < max_loop_samples_) {
        loop_buffer_.push_back(signal);
      }
      return signal;
    case Mode::REPLAY: {
      if (loop_buffer_.empty()) {
        return signal;
      }
      const SignalType output = static_cast<SignalType>(
          signal + (loop_buffer_[loop_position_] * loop_blend_));
      loop_position_ = (loop_position_ + 1) % loop_buffer_.size();
      return output;
    }
    }
    return signal;
  }

  void SetSampleRate(std::uint32_t sample_rate) override {
    if (sample_rate == 0 || sample_rate == sample_rate_) {
      return;
    }
    sample_rate_ = sample_rate;
    ReserveBuffer();
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = "Looper";

    info.knobs = {
        PedalKnob{
            .name = "loop_blend", .value = loop_blend_, .tweak_amount = 0.1},
    };
    return info;
  }

  void AdjustKnob(const PedalKnob& pedal_knob) override {
    if (pedal_knob.name == "bypass") {
      mode_ = Mode::BYPASS;
      loop_buffer_.clear();
      loop_position_ = 0;
    } else if (pedal_knob.name == "record") {
      mode_ = Mode::RECORD;
      loop_buffer_.clear();
      loop_position_ = 0;
    } else if (pedal_knob.name == "replay") {
      mode_ = loop_buffer_.empty() ? Mode::BYPASS : Mode::REPLAY;
      loop_position_ = 0;
    } else if (pedal_knob.name == "loop_blend" &&
               std::isfinite(pedal_knob.value)) {
      loop_blend_ = std::clamp(pedal_knob.value, 0.0, 2.0);
    }
  }

  // Override the button press impact on the looper pedal to shift states
  // instead of disabling.
  void Push() override {
    PedalKnob adjustment;
    switch (mode_) {
    case Mode::BYPASS:
      adjustment.name = "record";
      break;
    case Mode::RECORD:
      adjustment.name = "replay";
      break;
    case Mode::REPLAY:
      adjustment.name = "bypass";
      break;
    }
    AdjustKnob(adjustment);
  }

  std::string State() const override {
    switch (mode_) {
    case Mode::BYPASS:
      return "Bypass";
    case Mode::RECORD:
      return "Record";
    case Mode::REPLAY:
      return "Replay";
    }
    return "Bad State";
  }

private:
  static constexpr std::size_t kMaxLoopSeconds = 60;

  void ReserveBuffer() {
    max_loop_samples_ = static_cast<std::size_t>(sample_rate_) * kMaxLoopSeconds;
    loop_buffer_.reserve(max_loop_samples_);
  }

  std::size_t loop_position_ = 0;
  std::size_t max_loop_samples_ = 44100 * kMaxLoopSeconds;
  double loop_blend_ = 1.0;
  std::vector<SignalType> loop_buffer_;
  Mode mode_ = Mode::BYPASS;
};

REGISTER_PEDAL(
    "Looper",
    []() { return std::unique_ptr<Pedal>(new LooperPedal()); },
    PedalCategory::kAmpCabAndUtility);

#endif /* LOOPER_PEDAL_H */
