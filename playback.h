#ifndef PLAYBACK_H
#define PLAYBACK_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#include "AudioFile/AudioFile.h"
#include "signal_type.h"

// Reads a recording file (or WAV file) into memory and replays the signal in a
// loop through `next()` / `FillBlock()`.
//
// Useful when testing pedals or auditioning effects in the web UI without
// plugging in a guitar.
class Playback {
 public:
  static constexpr std::uint32_t kDefaultRecordingSampleRate = 44100;

  Playback() = default;

  explicit Playback(const std::string& filename) { Load(filename); }

  bool Load(const std::string& filename) {
    frames_.clear();
    read_pos_ = 0.0;
    source_sample_rate_ = kDefaultRecordingSampleRate;
    UpdateStep();

    std::ifstream stream(filename);
    if (!stream) {
      return false;
    }
    SignalType signal;
    while (stream >> signal) {
      frames_.push_back(signal);
    }
    return !frames_.empty();
  }

  // Load a WAV file as a clean mono guitar loop, trimming dead leading/trailing
  // silence, normalizing to realistic guitar pickup level, and applying short
  // raised-cosine fades at loop boundaries to prevent clicks.
  bool LoadWav(const std::string& filename, SignalType target_peak = 0.35f) {
    AudioFile<SignalType> wav;
    if (!wav.load(filename) || wav.getNumChannels() <= 0 ||
        wav.getNumSamplesPerChannel() <= 0) {
      return false;
    }

    const int num_channels = wav.getNumChannels();
    const int num_samples = wav.getNumSamplesPerChannel();
    const std::uint32_t sr =
        wav.getSampleRate() > 0 ? wav.getSampleRate() : kDefaultRecordingSampleRate;

    std::vector<SignalType> mono(static_cast<std::size_t>(num_samples), 0.0f);
    double sum = 0.0;
    for (int i = 0; i < num_samples; ++i) {
      double s = 0.0;
      for (int ch = 0; ch < num_channels; ++ch) {
        s += wav.samples[static_cast<std::size_t>(ch)]
                        [static_cast<std::size_t>(i)];
      }
      s /= static_cast<double>(num_channels);
      mono[static_cast<std::size_t>(i)] = static_cast<SignalType>(s);
      sum += s;
    }

    // Remove DC offset.
    const SignalType mean =
        static_cast<SignalType>(sum / static_cast<double>(num_samples));
    for (auto& s : mono) {
      s -= mean;
    }

    // Trim leading/trailing dead silence with a 30 ms pad.
    static constexpr SignalType kSilenceThreshold = 0.002f;
    std::size_t start = 0;
    while (start < mono.size() && std::abs(mono[start]) <= kSilenceThreshold) {
      ++start;
    }
    std::size_t end = mono.size();
    while (end > start && std::abs(mono[end - 1]) <= kSilenceThreshold) {
      --end;
    }
    if (start >= end) {
      start = 0;
      end = mono.size();
    } else {
      const std::size_t pad = static_cast<std::size_t>(0.03 * sr);
      start = start > pad ? (start - pad) : 0;
      end = std::min(mono.size(), end + pad);
    }

    frames_.assign(mono.begin() + static_cast<std::ptrdiff_t>(start),
                   mono.begin() + static_cast<std::ptrdiff_t>(end));

    // Normalize peak to target_peak.
    SignalType peak = 0.0f;
    for (SignalType s : frames_) {
      peak = std::max(peak, std::abs(s));
    }
    if (peak > 1e-6f && target_peak > 0.0f) {
      const SignalType scale = target_peak / peak;
      for (auto& s : frames_) {
        s *= scale;
      }
    }

    // Apply 25 ms raised-cosine fade-in/out for click-free looping.
    const std::size_t fade =
        std::min<std::size_t>(static_cast<std::size_t>(0.025 * sr),
                              frames_.size() / 4);
    static constexpr double kPi = 3.14159265358979323846;
    for (std::size_t i = 0; i < fade; ++i) {
      const SignalType gain = static_cast<SignalType>(
          0.5 * (1.0 - std::cos(kPi * static_cast<double>(i) /
                                static_cast<double>(fade))));
      frames_[i] *= gain;
      frames_[frames_.size() - 1 - i] *= gain;
    }

    read_pos_ = 0.0;
    source_sample_rate_ = sr;
    UpdateStep();
    return !frames_.empty();
  }

  void SetOutputSampleRate(std::uint32_t output_sample_rate) {
    if (output_sample_rate > 0) {
      output_sample_rate_ = output_sample_rate;
      UpdateStep();
    }
  }

  SignalType next() {
    if (frames_.empty()) {
      return 0.0f;
    }
    const std::size_t n = frames_.size();
    const std::size_t idx1 = static_cast<std::size_t>(read_pos_) % n;
    const std::size_t idx2 = (idx1 + 1) % n;
    const double frac = read_pos_ - std::floor(read_pos_);
    const SignalType sample = static_cast<SignalType>(
        frames_[idx1] * (1.0 - frac) + frames_[idx2] * frac);

    read_pos_ += step_;
    const double n_d = static_cast<double>(n);
    if (read_pos_ >= n_d) {
      read_pos_ -= n_d * std::floor(read_pos_ / n_d);
    }
    return sample;
  }

  void FillBlock(SignalType* buffer, unsigned int num_frames) {
    for (unsigned int i = 0; i < num_frames; ++i) {
      buffer[i] = next();
    }
  }

  bool empty() const { return frames_.empty(); }
  const std::vector<SignalType>& frames() const { return frames_; }

 private:
  void UpdateStep() {
    if (output_sample_rate_ > 0 && source_sample_rate_ > 0) {
      step_ = static_cast<double>(source_sample_rate_) /
              static_cast<double>(output_sample_rate_);
    }
  }

  std::vector<SignalType> frames_;
  std::uint32_t source_sample_rate_ = kDefaultRecordingSampleRate;
  std::uint32_t output_sample_rate_ = kDefaultRecordingSampleRate;
  double read_pos_ = 0.0;
  double step_ = 1.0;
};

#endif /* PLAYBACK_H */
