#ifndef FILTER_PEDAL_H
#define FILTER_PEDAL_H

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "pedal.h"
#include "signal_type.h"

// A base class for standard filtering pedals (e.g. lowpass, bandpass, etc.).
template <typename FilterType> class FilterPedal : public Pedal {
public:
  std::string Category() const override {
    return PedalCategory::kAmpCabAndUtility;
  }

  virtual std::string GetName() = 0;

  SignalType Transform(SignalType input) override { return filter_(input); }

  void TransformBlock(SignalType* buffer, unsigned int num_frames) override {
    for (unsigned int i = 0; i < num_frames; ++i) {
      buffer[i] = filter_(buffer[i]);
    }
  }

  void SetSampleRate(std::uint32_t sample_rate) override {
    if (sample_rate == 0) {
      return;
    }
    sample_rate_ = sample_rate;
    filter_sample_rate_ = sample_rate;
    ClampAndConfigure();
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = GetName();

    info.knobs = {
        PedalKnob{
            .name = "cut_off_hz", .value = cut_off_hz_, .tweak_amount = 100},
        PedalKnob{.name = "sample_rate",
                  .value = static_cast<double>(filter_sample_rate_),
                  .tweak_amount = 100},
        PedalKnob{
            .name = "q", .value = q_, .tweak_amount = 0.1},
    };
    return info;
  }

  void AdjustKnob(const PedalKnob& pedal_knob) override {
    if (!std::isfinite(pedal_knob.value)) {
      return;
    }
    if (pedal_knob.name == "cut_off_hz") {
      cut_off_hz_ = pedal_knob.value;
    } else if (pedal_knob.name == "sample_rate") {
      filter_sample_rate_ = static_cast<std::uint32_t>(
          std::clamp(pedal_knob.value, 8000.0, 192000.0));
    } else if (pedal_knob.name == "q") {
      q_ = pedal_knob.value;
    }

    ClampAndConfigure();
  }

private:
  void ClampAndConfigure() {
    filter_sample_rate_ =
        std::clamp<std::uint32_t>(filter_sample_rate_, 8000, 192000);
    const double max_nyquist = filter_sample_rate_ * 0.45;
    cut_off_hz_ = std::clamp(cut_off_hz_, 20.0, max_nyquist);
    q_ = std::clamp(q_, 0.1, 20.0);
    filter_.config(cut_off_hz_, filter_sample_rate_, q_);
  }

  std::uint32_t filter_sample_rate_ = 44100;
  double cut_off_hz_ = 1000;
  double q_ = 0.7;
  FilterType filter_{cut_off_hz_, filter_sample_rate_, q_};
};

#endif /* FILTER_PEDAL_H */
