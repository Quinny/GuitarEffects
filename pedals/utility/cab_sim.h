#ifndef CAB_SIM_PEDAL_H
#define CAB_SIM_PEDAL_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "q/support/base.hpp"
#include "q/support/frequency.hpp"
#include "q/support/literals.hpp"

#include "pedal.h"
#include "pedal_registry.h"
#include "q/fx/biquad.hpp"
#include "signal_type.h"

// Guitar Speaker Cabinet Simulator using a 5-stage cascaded biquad EQ:
//   1. Sub-bass 2nd-order HPF (~75-85 Hz)
//   2. Enclosure resonant thump peaking EQ (~100-115 Hz, Q ~2.2, 0..+6 dB)
//   3. Speaker cone boxiness notch (~400-460 Hz, Q ~1.8, -3..-4.5 dB)
//   4. Upper-mid presence peak (~1.8-2.4 kHz, Q ~1.5, +2.5..+5 dB by Cab Type)
//   5. Steep 24 dB/oct 4th-order Butterworth speaker roll-off (two cascaded
//      2nd-order LPFs sweeping ~3.8-5.5 kHz via Mic Axis / Dark)
//   -> Output trim + smooth cone-excursion soft-limit strictly in [-1.0, 1.0]
class CabSimPedal : public PedalBase<CabSimPedal> {
 public:
  enum class Mode {
    OPEN_BACK_1X12 = 0,
    VINTAGE_30_4X12 = 1,
    GREENBACK_4X12 = 2,
    BYPASS = 3,
  };

  CabSimPedal() { UpdateParameters(); }

  std::string Category() const override {
    return PedalCategory::kAmpCabAndUtility;
  }

  SignalType Transform(SignalType signal) override {
    if (!std::isfinite(signal)) {
      return 0.0f;
    }
    if (mode_ == Mode::BYPASS) {
      return signal;
    }

    float s = sub_highpass_(signal);
    s = thump_peaking_(s);
    s = cone_notch_(s);
    s = presence_peaking_(s);
    s = rolloff_lp1_(s);
    s = rolloff_lp2_(s);

    return SoftLimit(s * output_gain_);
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
    info.name = "CabSim";
    info.knobs = {
        PedalKnob{
            .name = "Resonance", .value = resonance_, .tweak_amount = 0.05},
        PedalKnob{
            .name = "Mic Axis / Dark", .value = mic_axis_, .tweak_amount = 0.05},
        PedalKnob{.name = "Output", .value = output_, .tweak_amount = 0.05},
    };
    return info;
  }

  void AdjustKnob(const PedalKnob& pedal_knob) override {
    if (pedal_knob.name == "1x12" || pedal_knob.name == "open_back") {
      SetMode(Mode::OPEN_BACK_1X12);
      return;
    }
    if (pedal_knob.name == "v30" || pedal_knob.name == "vintage_30") {
      SetMode(Mode::VINTAGE_30_4X12);
      return;
    }
    if (pedal_knob.name == "greenback") {
      SetMode(Mode::GREENBACK_4X12);
      return;
    }
    if (pedal_knob.name == "bypass") {
      SetMode(Mode::BYPASS);
      return;
    }

    if (!std::isfinite(pedal_knob.value)) {
      return;
    }
    if (pedal_knob.name == "Cab Type" || pedal_knob.name == "cab_type") {
      if (pedal_knob.value < (1.0 / 3.0)) {
        SetMode(Mode::OPEN_BACK_1X12);
      } else if (pedal_knob.value < (2.0 / 3.0)) {
        SetMode(Mode::VINTAGE_30_4X12);
      } else {
        SetMode(Mode::GREENBACK_4X12);
      }
      return;
    }
    if (pedal_knob.name == "Resonance" || pedal_knob.name == "resonance") {
      resonance_ = std::clamp(pedal_knob.value, 0.0, 1.0);
    } else if (pedal_knob.name == "Mic Axis / Dark" ||
               pedal_knob.name == "mic_axis") {
      mic_axis_ = std::clamp(pedal_knob.value, 0.0, 1.0);
    } else if (pedal_knob.name == "Output" || pedal_knob.name == "output") {
      output_ = std::clamp(pedal_knob.value, 0.0, 1.0);
    }
    UpdateParameters();
  }

  // Cycle cab voicings (and Bypass) via the pedal button, matching LooperPedal.
  void Push() override {
    switch (mode_) {
      case Mode::OPEN_BACK_1X12:
        SetMode(Mode::VINTAGE_30_4X12);
        break;
      case Mode::VINTAGE_30_4X12:
        SetMode(Mode::GREENBACK_4X12);
        break;
      case Mode::GREENBACK_4X12:
        SetMode(Mode::BYPASS);
        break;
      case Mode::BYPASS:
        SetMode(Mode::OPEN_BACK_1X12);
        break;
    }
  }

  std::string State() const override {
    switch (mode_) {
      case Mode::OPEN_BACK_1X12:
        return "1x12 Open-Back";
      case Mode::VINTAGE_30_4X12:
        return "4x12 Vintage 30";
      case Mode::GREENBACK_4X12:
        return "4x12 Greenback";
      case Mode::BYPASS:
        return "Bypass";
    }
    return "Bypass";
  }

 private:
  struct CabVoicing {
    double hpf_hz;
    double thump_hz;
    double thump_q;
    double notch_hz;
    double notch_q;
    double notch_db;
    double presence_hz;
    double presence_q;
    double presence_db;
  };

  // 0: 1x12 Open-Back / Fender-style
  // 1: 4x12 Vintage 30 / Marshall-style
  // 2: 4x12 Greenback / Warm British
  static constexpr std::array<CabVoicing, 3> kVoicings = {{
      {85.0, 115.0, 2.0, 400.0, 1.8, -4.5, 2400.0, 1.4, 3.5},
      {75.0, 102.0, 2.3, 460.0, 1.8, -4.0, 2150.0, 1.6, 5.0},
      {78.0, 108.0, 2.2, 430.0, 1.7, -3.0, 1800.0, 1.4, 2.5},
  }};

  static SignalType SoftLimit(float x) noexcept {
    static constexpr float kLinearHeadroom = 0.85f;
    static constexpr float kKneeSpan = 0.15f;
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

  static void ClearBiquadState(cycfi::q::biquad& bq) noexcept {
    bq.x1 = 0.0f;
    bq.x2 = 0.0f;
    bq.y1 = 0.0f;
    bq.y2 = 0.0f;
  }

  void ResetFilterStates() noexcept {
    ClearBiquadState(sub_highpass_);
    ClearBiquadState(thump_peaking_);
    ClearBiquadState(cone_notch_);
    ClearBiquadState(presence_peaking_);
    ClearBiquadState(rolloff_lp1_);
    ClearBiquadState(rolloff_lp2_);
  }

  void SetMode(Mode next_mode) {
    if (mode_ == next_mode) {
      return;
    }
    const bool leaving_bypass = (mode_ == Mode::BYPASS);
    mode_ = next_mode;
    if (leaving_bypass || mode_ == Mode::BYPASS) {
      ResetFilterStates();
    }
    UpdateParameters();
  }

  std::size_t ActiveVoicingIndex() const noexcept {
    switch (mode_) {
      case Mode::OPEN_BACK_1X12:
        return 0;
      case Mode::VINTAGE_30_4X12:
        return 1;
      case Mode::GREENBACK_4X12:
        return 2;
      case Mode::BYPASS:
        return 0;
    }
    return 0;
  }

  void UpdateParameters() {
    const double max_nyquist = sample_rate_ * 0.45;
    const CabVoicing& v = kVoicings[ActiveVoicingIndex()];

    // 1. Sub-bass high-pass (~75-85 Hz).
    sub_highpass_.config(std::min(v.hpf_hz, max_nyquist), sample_rate_, 0.707);

    // 2. Cabinet enclosure thump (~100-115 Hz, 0 to +6 dB).
    const double thump_db = 6.0 * resonance_;
    thump_peaking_.config(thump_db, std::min(v.thump_hz, max_nyquist),
                          sample_rate_, v.thump_q);

    // 3. Speaker cone notch (~400-460 Hz, -3 to -4.5 dB).
    cone_notch_.config(v.notch_db, std::min(v.notch_hz, max_nyquist),
                       sample_rate_, v.notch_q);

    // 4. Upper-mid presence peak (~1.8-2.4 kHz, +2.5 to +5 dB).
    presence_peaking_.config(v.presence_db,
                             std::min(v.presence_hz, max_nyquist),
                             sample_rate_, v.presence_q);

    // 5. Steep 24 dB/oct roll-off (4th-order Butterworth Q pair: 0.5412, 1.3066)
    // sweeping exponentially from 3.8 kHz (off-axis/dark) to 5.5 kHz (on-axis).
    const double rolloff_hz = std::min(
        3800.0 * std::pow(5500.0 / 3800.0, mic_axis_), max_nyquist);
    rolloff_lp1_.config(rolloff_hz, sample_rate_, 0.5412);
    rolloff_lp2_.config(rolloff_hz, sample_rate_, 1.3066);

    // Audio-taper Output trim (0.0 = mute, 0.5 = ~unity with slight filter
    // insertion-loss makeup, 1.0 = +12 dB makeup boost).
    output_gain_ = static_cast<float>(4.4 * output_ * output_);
  }

  Mode mode_ = Mode::OPEN_BACK_1X12;
  double resonance_ = 0.5;
  double mic_axis_ = 0.5;
  double output_ = 0.5;
  float output_gain_ = 1.1f;

  cycfi::q::highpass sub_highpass_{85.0, 44100, 0.707};
  cycfi::q::peaking thump_peaking_{3.0, 115.0, 44100, 2.0};
  cycfi::q::peaking cone_notch_{-4.5, 400.0, 44100, 1.8};
  cycfi::q::peaking presence_peaking_{3.5, 2400.0, 44100, 1.4};
  cycfi::q::lowpass rolloff_lp1_{4570.0, 44100, 0.5412};
  cycfi::q::lowpass rolloff_lp2_{4570.0, 44100, 1.3066};
};

REGISTER_PEDAL(
    "CabSim",
    []() { return std::unique_ptr<Pedal>(new CabSimPedal()); },
    PedalCategory::kAmpCabAndUtility);

#endif /* CAB_SIM_PEDAL_H */
