#ifndef PEDAL_H
#define PEDAL_H

#include <cstdint>
#include <string>
#include <vector>

#include "signal_type.h"

namespace PedalCategory {
inline constexpr const char* kDynamicsAndPitch = "Dynamics & Pitch";
inline constexpr const char* kGainAndDirt = "Gain & Dirt";
inline constexpr const char* kModulation = "Modulation";
inline constexpr const char* kTimeAndSpace = "Time & Space";
inline constexpr const char* kAmpCabAndUtility = "Amp, Cab & Utility";

inline const std::vector<std::string>& Ordered() {
  static const std::vector<std::string> kOrder = {
      kDynamicsAndPitch,
      kGainAndDirt,
      kModulation,
      kTimeAndSpace,
      kAmpCabAndUtility,
  };
  return kOrder;
}

inline int OrderIndex(const std::string& category) {
  const auto& order = Ordered();
  for (std::size_t i = 0; i < order.size(); ++i) {
    if (order[i] == category) {
      return static_cast<int>(i);
    }
  }
  return static_cast<int>(order.size());
}
}  // namespace PedalCategory

struct PedalKnob {
  std::string name;
  double value;
  double tweak_amount;
};

struct PedalInfo {
  std::string name;
  std::string category = PedalCategory::kAmpCabAndUtility;
  std::vector<PedalKnob> knobs;
  std::string state;
};

// The base pedal class which defines some transformation on the input signal.
//
// `signal` will be a floating point value in [-1, 1]. The result produced by
// the pedal should also conform to that range, otherwise the sound card may
// produce crackling noises.
class Pedal {
public:
  virtual SignalType Transform(SignalType signal) = 0;

  // Transform an entire mono block in-place. Subclasses (or PedalBase<Derived>)
  // can override this to allow devirtualized, inlined per-sample loops.
  virtual void TransformBlock(SignalType* buffer, unsigned int num_frames) {
    for (unsigned int i = 0; i < num_frames; ++i) {
      buffer[i] = Transform(buffer[i]);
    }
  }

  virtual void AdjustKnob(const PedalKnob& /* knob */) {}
  virtual PedalInfo Describe() = 0;
  virtual std::string Category() const {
    return PedalCategory::kAmpCabAndUtility;
  }
  virtual void SetSampleRate(std::uint32_t sample_rate) {
    if (sample_rate > 0) {
      sample_rate_ = sample_rate;
    }
  }
  std::uint32_t SampleRate() const { return sample_rate_; }

  virtual void Push() { enabled_ = !enabled_; }
  bool Enabled() const { return enabled_; }
  virtual std::string State() const {
    return enabled_ ? "Enabled" : "Disabled";
  }
  virtual ~Pedal() = default;

protected:
  std::uint32_t sample_rate_ = 44100;

private:
  bool enabled_ = true;
};

// CRTP helper that devirtualizes Transform() inside TransformBlock() so the
// compiler can inline DSP loops across each audio buffer.
template <typename Derived>
class PedalBase : public Pedal {
public:
  void TransformBlock(SignalType* buffer, unsigned int num_frames) override {
    auto* self = static_cast<Derived*>(this);
    for (unsigned int i = 0; i < num_frames; ++i) {
      buffer[i] = self->Derived::Transform(buffer[i]);
    }
  }
};

#endif /* PEDAL_H */
