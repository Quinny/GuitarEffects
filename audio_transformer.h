#ifndef AUDIO_TRANSFORMER_H
#define AUDIO_TRANSFORMER_H

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <vector>

#include "rtaudio/RtAudio.h"
#include "signal_type.h"

namespace internal {

// Settings required for reading and writing to the stream via the RtAudio
// callback.
struct StreamSettings {
  SignalBlockTransformFn transform_block_fn;
  int num_output_channels = 1;
  std::vector<SignalType> scratch_buffer;
  std::atomic<std::uint64_t> overflow_count{0};
};

inline SignalType clip(SignalType input) {
  if (!std::isfinite(input)) {
    return 0.0f;
  }
  if (input > 1.0f) {
    return 1.0f;
  }
  if (input < -1.0f) {
    return -1.0f;
  }
  return input;
}

// Callback on each buffer received from the RtAudio library. Applies the
// block transformation function to the signal and writes the result into the
// output buffer.
inline int callback(void* output_buffer, void* input_buffer,
                    unsigned int buffered_frames, double /* stream_time */,
                    RtAudioStreamStatus status, void* data) {
  if (!output_buffer || buffered_frames == 0 || !data) {
    return 0;
  }

  auto* output = static_cast<SignalType*>(output_buffer);
  auto* stream_settings = static_cast<StreamSettings*>(data);
  const int num_output_channels = stream_settings->num_output_channels;

  if (status) {
    stream_settings->overflow_count.fetch_add(1, std::memory_order_relaxed);
  }

  if (!input_buffer) {
    std::memset(output, 0,
                static_cast<std::size_t>(buffered_frames) *
                    static_cast<std::size_t>(num_output_channels) *
                    sizeof(SignalType));
    return 0;
  }

  const auto* input = static_cast<const SignalType*>(input_buffer);
  auto& scratch = stream_settings->scratch_buffer;
  const unsigned int scratch_capacity =
      static_cast<unsigned int>(scratch.size());

  unsigned int offset = 0;
  while (offset < buffered_frames) {
    const unsigned int chunk =
        std::min(buffered_frames - offset, scratch_capacity);
    std::copy(input + offset, input + offset + chunk, scratch.data());
    stream_settings->transform_block_fn(scratch.data(), chunk);

    for (unsigned int frame = 0; frame < chunk; ++frame) {
      const SignalType sample = clip(scratch[frame]);
      for (int channel = 0; channel < num_output_channels; ++channel) {
        *output++ = sample;
      }
    }
    offset += chunk;
  }
  return 0;
}

} // namespace internal

class AudioTransformer {
public:
  // Open an audio stream that reads signal from `input_device_index`,
  // transforms it block-by-block using `transform_block_fn` and writes the
  // result to `output_device_index`.
  AudioTransformer(SignalBlockTransformFn transform_block_fn,
                   unsigned int input_device_index,
                   unsigned int output_device_index) {
    Init(std::move(transform_block_fn), input_device_index,
         output_device_index);
  }

  // Convenience overload accepting a per-sample transform function.
  AudioTransformer(SignalTransformFn transform_fn,
                   unsigned int input_device_index,
                   unsigned int output_device_index) {
    SignalBlockTransformFn block_fn =
        [fn = std::move(transform_fn)](SignalType* buffer,
                                         unsigned int num_frames) {
          for (unsigned int i = 0; i < num_frames; ++i) {
            buffer[i] = fn(buffer[i]);
          }
        };
    Init(std::move(block_fn), input_device_index, output_device_index);
  }

  AudioTransformer(const AudioTransformer&) = delete;
  AudioTransformer& operator=(const AudioTransformer&) = delete;

  ~AudioTransformer() { Stop(); }

  void Start() { audio_interface_.startStream(); }

  void Abort() {
    if (audio_interface_.isStreamRunning()) {
      audio_interface_.abortStream();
    }
  }

  void Stop() {
    Abort();
    if (audio_interface_.isStreamOpen()) {
      audio_interface_.closeStream();
    }
  }

  std::uint32_t sample_rate() const { return sample_rate_; }
  unsigned int frames_to_buffer() const { return frames_to_buffer_; }
  std::uint64_t OverflowCount() const {
    return stream_settings_.overflow_count.load(std::memory_order_relaxed);
  }

  static void DumpDeviceInfo() {
    RtAudio audio_interface;
    unsigned int devices = audio_interface.getDeviceCount();
    for (unsigned int i = 0; i < devices; i++) {
      auto info = audio_interface.getDeviceInfo(i);
      if (info.probed) {
        std::cout << "device ID = " << i << std::endl;
        std::cout << "device name: " << info.name << std::endl;
        std::cout << ": maximum output channels = " << info.outputChannels
                  << std::endl;
        std::cout << ": maximum input channels = " << info.inputChannels
                  << std::endl;
        std::cout << "Native format: " << info.nativeFormats << std::endl;
        std::cout << "Sample rate " << info.preferredSampleRate << std::endl;
      }
    }
  }

private:
  void Init(SignalBlockTransformFn transform_block_fn,
            unsigned int input_device_index,
            unsigned int output_device_index) {
    const unsigned int device_count = audio_interface_.getDeviceCount();
    if (input_device_index >= device_count ||
        output_device_index >= device_count) {
      throw std::out_of_range("Audio device index out of range");
    }

    const auto input_device =
        audio_interface_.getDeviceInfo(input_device_index);
    const auto output_device =
        audio_interface_.getDeviceInfo(output_device_index);
    if (!input_device.probed || input_device.inputChannels == 0) {
      throw std::runtime_error("Selected input device has no input channels");
    }
    if (!output_device.probed || output_device.outputChannels == 0) {
      throw std::runtime_error("Selected output device has no output channels");
    }

    sample_rate_ = std::min(input_device.preferredSampleRate,
                            output_device.preferredSampleRate);
    if (sample_rate_ == 0) {
      sample_rate_ = 44100;
    }

    stream_settings_.transform_block_fn = std::move(transform_block_fn);
    stream_settings_.num_output_channels =
        static_cast<int>(output_device.outputChannels);
    // Pre-allocate scratch buffer larger than typical callback sizes so the
    // callback never allocates even if the backend passes a larger buffer.
    stream_settings_.scratch_buffer.assign(4096, 0.0f);

    input_stream_parameters_.deviceId = input_device_index;
    // Most guitars just output mono.
    input_stream_parameters_.nChannels = 1;

    output_stream_parameters_.deviceId = output_device_index;
    output_stream_parameters_.nChannels = output_device.outputChannels;

    audio_interface_.showWarnings(true);

    // 32 was chosen experimentally as the lowest possible value that doesn't
    // cause sound cards to complain.
    frames_to_buffer_ = 32;

    audio_interface_.openStream(
        &output_stream_parameters_, &input_stream_parameters_, RTAUDIO_FLOAT32,
        sample_rate_, &frames_to_buffer_, &internal::callback,
        &stream_settings_, &stream_options_);
  }

  RtAudio audio_interface_;
  RtAudio::StreamParameters input_stream_parameters_;
  RtAudio::StreamParameters output_stream_parameters_;
  RtAudio::StreamOptions stream_options_;
  internal::StreamSettings stream_settings_;
  std::uint32_t sample_rate_ = 44100;
  // Zero means let RtAudio pick the smallest allowed buffer size. Smaller
  // buffers means lower latency as the library waits less for frames.
  unsigned int frames_to_buffer_ = 0;
};

#endif /* AUDIO_TRANSFORMER_H */
