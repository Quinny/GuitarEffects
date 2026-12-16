#ifndef WAV_LOOPER_H
#define WAV_LOOPER_H

#include "AudioFile/AudioFile.h"
#include "pedal_registry.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <dirent.h>
#include <iostream>
#include <string>
#include <vector>

// A pedal which allows for looping of WAV files on top of the input signal.
class WavLooper : public PedalBase<WavLooper> {
 public:
  std::string Category() const override {
    return PedalCategory::kAmpCabAndUtility;
  }

  // The provided directory is where the pedal will look for files to load.
  explicit WavLooper(const std::string& directory) {
    const auto paths = GetAllWavFiles(directory);
    for (const auto& path : paths) {
      AudioFile<SignalType> audio_file;
      if (audio_file.load(path) && audio_file.getNumChannels() > 0 &&
          audio_file.getNumSamplesPerChannel() > 0) {
        loaded_files_.push_back(std::move(audio_file));
      }
    }
    if (loaded_files_.empty()) {
      std::cerr << "WavLooper: no valid .wav files found in " << directory
                << std::endl;
    }
  }

  SignalType Transform(SignalType input) override {
    if (loaded_files_.empty()) {
      return input;
    }

    const auto& current_file = loaded_files_[current_file_index_];
    const int num_channels = current_file.getNumChannels();
    const int num_samples = current_file.getNumSamplesPerChannel();
    if (num_channels <= 0 || num_samples <= 0) {
      return input;
    }

    double wav_sample = 0.0;
    for (int ch = 0; ch < num_channels; ++ch) {
      wav_sample += current_file.samples[static_cast<std::size_t>(ch)]
                                        [static_cast<std::size_t>(frame_index_)];
    }
    wav_sample /= static_cast<double>(num_channels);

    frame_index_ = (frame_index_ + 1) % num_samples;
    return static_cast<SignalType>(input + (wav_blend_ * wav_sample));
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = "WavLooper";

    info.knobs = {
        PedalKnob{.name = "file",
                  .value = static_cast<double>(current_file_index_),
                  .tweak_amount = 1},
        PedalKnob{
            .name = "wav_blend", .value = wav_blend_, .tweak_amount = 0.1},
    };

    return info;
  }

  void AdjustKnob(const PedalKnob& pedal_knob) override {
    if (!std::isfinite(pedal_knob.value)) {
      return;
    }
    if (pedal_knob.name == "file") {
      if (loaded_files_.empty()) {
        return;
      }
      const int n = static_cast<int>(loaded_files_.size());
      const int raw = static_cast<int>(pedal_knob.value);
      const std::size_t next_index =
          static_cast<std::size_t>(((raw % n) + n) % n);
      if (next_index != current_file_index_) {
        current_file_index_ = next_index;
        frame_index_ = 0;
      }
    } else if (pedal_knob.name == "wav_blend") {
      wav_blend_ = std::clamp(pedal_knob.value, 0.0, 2.0);
    }
  }

 private:
  static bool HasWavExtension(const std::string& filename) {
    if (filename.size() < 4) {
      return false;
    }
    std::string ext = filename.substr(filename.size() - 4);
    for (char& c : ext) {
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return ext == ".wav";
  }

  static std::vector<std::string> GetAllWavFiles(
      const std::string& directory_path) {
    std::vector<std::string> files;
    DIR* directory = opendir(directory_path.c_str());
    if (!directory) {
      return files;
    }

    const std::string prefix =
        (!directory_path.empty() && directory_path.back() == '/')
            ? directory_path
            : directory_path + "/";
    for (struct dirent* entity = readdir(directory); entity != nullptr;
         entity = readdir(directory)) {
      const std::string name(entity->d_name);
      if (HasWavExtension(name)) {
        files.push_back(prefix + name);
      }
    }
    closedir(directory);
    std::sort(files.begin(), files.end());
    return files;
  }

  int frame_index_ = 0;
  std::size_t current_file_index_ = 0;
  double wav_blend_ = 1.0;
  std::vector<AudioFile<SignalType>> loaded_files_;
};

REGISTER_PEDAL(
    "WavLooper",
    []() {
      return std::unique_ptr<Pedal>(new WavLooper("../pedals/wav_files/"));
    },
    PedalCategory::kAmpCabAndUtility);

#endif /* WAV_LOOPER_H */
