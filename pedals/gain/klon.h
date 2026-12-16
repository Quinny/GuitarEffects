#ifndef KLON_PEDAL_H
#define KLON_PEDAL_H

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "q/support/base.hpp"
#include "q/support/frequency.hpp"
#include "q/support/literals.hpp"

#include "pedal.h"
#include "pedal_registry.h"
#include "q/fx/biquad.hpp"
#include "signal_type.h"

// Klon Centaur transparent overdrive clone:
//   input -> 35 Hz buffer high-pass
//         -> parallel split:
//              (A) Clean feedforward path (~400 Hz subtle body push), inversely
//                  scaled as Gain rises
//              (B) Dirty path: ~1 kHz mid-hump peaking EQ (scales with Gain)
//                  -> asymmetric 1N34A germanium diode soft-clipper (~0.35V knee)
//                  -> 4.8 kHz post-clipping low-pass
//         -> sum (A + B) -> active Treble high-shelf (~650 Hz)
//         -> Output level trim -> smooth headroom soft-limit into [-1.0, 1.0]
class KlonPedal : public PedalBase<KlonPedal> {
 public:
  KlonPedal() { UpdateParameters(); }

  std::string Category() const override {
    return PedalCategory::kGainAndDirt;
  }

  SignalType Transform(SignalType signal) override {
    if (!std::isfinite(signal)) {
      return 0.0f;
    }

    // 1. Input buffer / tight sub-bass roll-off (~35 Hz).
    const float buffered = input_highpass_(signal);

    // 2. Parallel clean feedforward branch (dominates at low Gain).
    const float clean = clean_mid_eq_(buffered) * clean_mix_;

    // 3. Parallel dirty branch (~1 kHz mid-hump -> germanium diodes -> LPF).
    const float mid_pushed = dirty_pre_eq_(buffered);
    const float clipped = GermaniumClip(mid_pushed * drive_gain_);
    const float dirty = dirty_post_lowpass_(clipped) * dirty_mix_;

    // 4. Sum clean + dirty, shape via active Treble shelf, and scale Output.
    const float summed = clean + dirty;
    const float toned = treble_shelf_(summed) * output_gain_;

    return SoftLimit(toned);
  }

  void SetSampleRate(std::uint32_t sample_rate) override {
    if (sample_rate == 0) {
      return;
    }
    sample_rate_ = sample_rate;
    UpdateParameters();
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = "Klon";
    info.knobs = {
        PedalKnob{.name = "Gain", .value = gain_, .tweak_amount = 0.05},
        PedalKnob{.name = "Treble", .value = treble_, .tweak_amount = 0.05},
        PedalKnob{.name = "Output", .value = output_, .tweak_amount = 0.05},
    };
    return info;
  }

  void AdjustKnob(const PedalKnob& pedal_knob) override {
    if (!std::isfinite(pedal_knob.value)) {
      return;
    }
    if (pedal_knob.name == "Gain" || pedal_knob.name == "gain") {
      gain_ = std::clamp(pedal_knob.value, 0.0, 1.0);
    } else if (pedal_knob.name == "Treble" || pedal_knob.name == "treble") {
      treble_ = std::clamp(pedal_knob.value, 0.0, 1.0);
    } else if (pedal_knob.name == "Output" || pedal_knob.name == "output") {
      output_ = std::clamp(pedal_knob.value, 0.0, 1.0);
    }
    UpdateParameters();
  }

 private:
  // Models a pair of 1N34A germanium clipping diodes (~0.35V forward threshold
  // with slight pair asymmetry for even-order harmonics and series-resistor
  // conduction slope).
  static float GermaniumClip(float x) noexcept {
    static constexpr float kPosKnee = 0.35f;
    static constexpr float kNegKnee = 0.38f;
    const float knee = (x >= 0.0f) ? kPosKnee : kNegKnee;
    const float soft = knee * std::tanh(x / knee) + 0.08f * std::tanh(x);
    return soft * 2.1f;
  }

  // C1-continuous headroom limiter modeling the Klon's 18V charge-pump rail
  // (linear up to +/-0.80, smooth soft-knee compression to +/-1.0).
  static SignalType SoftLimit(float x) noexcept {
    static constexpr float kLinearHeadroom = 0.80f;
    static constexpr float kKneeSpan = 0.20f;
    float out = x;
    if (x > kLinearHeadroom) {
      out = kLinearHeadroom +
            kKneeSpan * std::tanh((x - kLinearHeadroom) / kKneeSpan);
    } else if (x < -kLinearHeadroom) {
      out = -kLinearHeadroom +
            kKneeSpan * std::tanh((x + kLinearHeadroom) / kKneeSpan);
    }
    return std::clamp(out, -1.0f, 1.0f);
  }

  void UpdateParameters() {
    const double max_nyquist = sample_rate_ * 0.45;

    // Dual-ganged Gain pot: simultaneously increases dirty pre-gain + 1 kHz
    // mid-hump while crossfading from clean feedforward to clipped overdrive.
    clean_mix_ =
        static_cast<float>(std::pow(1.0 - gain_, 1.25) * 0.90 + 0.10);
    dirty_mix_ =
        static_cast<float>(0.15 + 0.85 * std::pow(gain_, 0.75));
    drive_gain_ =
        static_cast<float>(1.0 + 3.0 * gain_ + 15.0 * gain_ * gain_);

    // Audio-taper Output pot: 0.0 = mute, 0.5 = 1.0x unity, 1.0 = +12 dB boost.
    output_gain_ = static_cast<float>(4.0 * output_ * output_);

    input_highpass_.config(std::min(35.0, max_nyquist), sample_rate_, 0.707);
    clean_mid_eq_.config(/* db_gain= */ 3.0, std::min(400.0, max_nyquist),
                         sample_rate_, /* q= */ 0.8);

    const double dirty_mid_db = 1.5 + 13.5 * gain_;
    dirty_pre_eq_.config(dirty_mid_db, std::min(1000.0, max_nyquist),
                         sample_rate_, /* q= */ 0.9);
    dirty_post_lowpass_.config(std::min(4800.0, max_nyquist), sample_rate_,
                               0.707);

    // Active Treble shelf centered around 650 Hz: 0.5 = 0 dB flat, +/-10 dB range.
    const double treble_db = (treble_ - 0.5) * 20.0;
    treble_shelf_.config(treble_db, std::min(650.0, max_nyquist), sample_rate_,
                         0.707);
  }

  double gain_ = 0.5;
  double treble_ = 0.5;
  double output_ = 0.5;

  float clean_mix_ = 0.48f;
  float dirty_mix_ = 0.66f;
  float drive_gain_ = 6.25f;
  float output_gain_ = 1.0f;

  cycfi::q::highpass input_highpass_{35.0, 44100, 0.707};
  cycfi::q::peaking clean_mid_eq_{3.0, 400.0, 44100, 0.8};
  cycfi::q::peaking dirty_pre_eq_{8.25, 1000.0, 44100, 0.9};
  cycfi::q::lowpass dirty_post_lowpass_{4800.0, 44100, 0.707};
  cycfi::q::highshelf treble_shelf_{0.0, 650.0, 44100, 0.707};
};

REGISTER_PEDAL(
    "Klon",
    []() { return std::unique_ptr<Pedal>(new KlonPedal()); },
    PedalCategory::kGainAndDirt);

#endif /* KLON_PEDAL_H */
