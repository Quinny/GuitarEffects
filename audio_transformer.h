#ifndef AUDIO_TRANSFORMER_H
#define AUDIO_TRANSFORMER_H

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

#include "rtaudio/RtAudio.h"
#include "signal_type.h"

// Fixed-size, lock-free single-producer single-consumer (SPSC) ring buffer used
// to tap post-effects output audio from the real-time RtAudio callback for
// WebSocket visualization with zero heap allocations or locks.
template <std::size_t Capacity = 8192>
class SignalTapBuffer {
  static_assert((Capacity & (Capacity - 1)) == 0,
                "SignalTapBuffer Capacity must be a power of two");

public:
  static constexpr std::size_t kCapacity = Capacity;

  int subscriber_count() const noexcept {
    return subscriber_count_.load(std::memory_order_relaxed);
  }

  void SetSubscriberCount(int count) noexcept {
    subscriber_count_.store(std::max(0, count), std::memory_order_release);
  }

  // Producer (RtAudio callback thread only): push up to `count` samples without
  // blocking or allocating. Excess samples are dropped if the consumer lags.
  void PushBlock(const SignalType* samples, unsigned int count) noexcept {
    if (!samples || count == 0) {
      return;
    }
    const std::size_t head = head_.load(std::memory_order_relaxed);
    const std::size_t tail = tail_.load(std::memory_order_acquire);
    const std::size_t used = head - tail;
    if (used >= Capacity) {
      return;
    }

    const std::size_t to_write =
        std::min<std::size_t>(count, Capacity - used);
    const std::size_t start_idx = head & kMask;
    const std::size_t first_chunk =
        std::min<std::size_t>(to_write, Capacity - start_idx);
    std::memcpy(&ring_[start_idx], samples, first_chunk * sizeof(SignalType));
    if (to_write > first_chunk) {
      std::memcpy(&ring_[0], samples + first_chunk,
                  (to_write - first_chunk) * sizeof(SignalType));
    }
    head_.store(head + to_write, std::memory_order_release);
  }

  // Consumer (broadcaster thread only): drain all available samples into `dst`.
  void Drain(std::vector<SignalType>* dst) {
    dst->clear();
    const std::size_t tail = tail_.load(std::memory_order_relaxed);
    const std::size_t head = head_.load(std::memory_order_acquire);
    std::size_t avail = head - tail;
    if (avail == 0) {
      return;
    }
    if (avail > Capacity) {
      avail = Capacity;
    }

    dst->resize(avail);
    const std::size_t start_idx = tail & kMask;
    const std::size_t first_chunk =
        std::min<std::size_t>(avail, Capacity - start_idx);
    std::memcpy(dst->data(), &ring_[start_idx],
                first_chunk * sizeof(SignalType));
    if (avail > first_chunk) {
      std::memcpy(dst->data() + first_chunk, &ring_[0],
                  (avail - first_chunk) * sizeof(SignalType));
    }
    tail_.store(tail + avail, std::memory_order_release);
  }

  // Consumer (broadcaster thread only): advance tail to head so stale buffered
  // samples are discarded when transitioning from 0 -> 1 subscribers.
  void DiscardPending() noexcept {
    const std::size_t head = head_.load(std::memory_order_acquire);
    tail_.store(head, std::memory_order_release);
  }

private:
  static constexpr std::size_t kMask = Capacity - 1;

  std::atomic<int> subscriber_count_{0};
  std::atomic<std::size_t> head_{0};
  std::atomic<std::size_t> tail_{0};
  std::array<SignalType, Capacity> ring_{};
};

namespace internal {

// Settings required for reading and writing to the stream via the RtAudio
// callback.
struct StreamSettings {
  SignalBlockTransformFn transform_block_fn;
  int num_output_channels = 1;
  std::vector<SignalType> scratch_buffer;
  std::atomic<std::uint64_t> overflow_count{0};
  SignalTapBuffer<8192> signal_tap;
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
// output buffer. Supports output-only streams (when `input_buffer == nullptr`,
// e.g. for pre-recorded demo riff playback) by passing a zeroed input block
// into `transform_block_fn`.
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

  const auto* input = static_cast<const SignalType*>(input_buffer);
  auto& scratch = stream_settings->scratch_buffer;
  const unsigned int scratch_capacity =
      static_cast<unsigned int>(scratch.size());

  unsigned int offset = 0;
  while (offset < buffered_frames) {
    const unsigned int chunk =
        std::min(buffered_frames - offset, scratch_capacity);
    if (input) {
      std::copy(input + offset, input + offset + chunk, scratch.data());
    } else {
      std::fill(scratch.begin(), scratch.begin() + chunk, 0.0f);
    }
    stream_settings->transform_block_fn(scratch.data(), chunk);

    const bool push_tap = stream_settings->signal_tap.subscriber_count() > 0;
    for (unsigned int frame = 0; frame < chunk; ++frame) {
      const SignalType sample = clip(scratch[frame]);
      scratch[frame] = sample;
      for (int channel = 0; channel < num_output_channels; ++channel) {
        *output++ = sample;
      }
    }
    if (push_tap) {
      stream_settings->signal_tap.PushBlock(scratch.data(), chunk);
    }
    offset += chunk;
  }
  return 0;
}

} // namespace internal

class AudioTransformer {
public:
  struct DeviceEntry {
    int device_index;
    RtAudio::DeviceInfo info;
  };

  // Virtual input device ID used when streaming from the pre-recorded demo riff
  // instead of a physical audio input device.
  static constexpr int kDemoInputDeviceId = -1;

  using ReconfigureCallback =
      std::function<void(std::uint32_t sample_rate, int input_id, int output_id)>;

  // Open an audio stream that reads signal from `input_device_index` (or
  // `kDemoInputDeviceId` for output-only demo mode), transforms it block-by-block
  // using `transform_block_fn`, and writes the result to `output_device_index`.
  AudioTransformer(SignalBlockTransformFn transform_block_fn,
                   int input_device_index,
                   int output_device_index,
                   ReconfigureCallback on_reconfigured = nullptr)
      : on_reconfigured_(std::move(on_reconfigured)) {
    stream_settings_.transform_block_fn = std::move(transform_block_fn);
    stream_settings_.scratch_buffer.assign(4096, 0.0f);
    OpenStreamLocked(input_device_index, output_device_index);
  }

  // Convenience overload accepting a per-sample transform function.
  AudioTransformer(SignalTransformFn transform_fn,
                   int input_device_index,
                   int output_device_index) {
    stream_settings_.transform_block_fn =
        [fn = std::move(transform_fn)](SignalType* buffer,
                                       unsigned int num_frames) {
          for (unsigned int i = 0; i < num_frames; ++i) {
            buffer[i] = fn(buffer[i]);
          }
        };
    stream_settings_.scratch_buffer.assign(4096, 0.0f);
    OpenStreamLocked(input_device_index, output_device_index);
  }

  AudioTransformer(const AudioTransformer&) = delete;
  AudioTransformer& operator=(const AudioTransformer&) = delete;

  ~AudioTransformer() { Stop(); }

  void Start() {
    std::lock_guard<std::mutex> lock(control_mu_);
    if (audio_interface_ && audio_interface_->isStreamOpen() &&
        !audio_interface_->isStreamRunning()) {
      audio_interface_->startStream();
    }
  }

  void Abort() {
    std::lock_guard<std::mutex> lock(control_mu_);
    AbortLocked();
  }

  void Stop() {
    std::lock_guard<std::mutex> lock(control_mu_);
    StopLocked();
  }

  // Safely switch to new input/output devices at runtime. If opening the new
  // device pair fails, attempts to restore the previous stream and returns false.
  bool Reconfigure(int new_input_device_index,
                   int new_output_device_index,
                   std::string* error_message = nullptr) {
    std::lock_guard<std::mutex> lock(control_mu_);
    const int prev_input = input_device_id_;
    const int prev_output = output_device_id_;
    const bool was_running =
        audio_interface_ && audio_interface_->isStreamRunning();

    StopLocked();
    try {
      OpenStreamLocked(new_input_device_index, new_output_device_index);
      if (was_running) {
        audio_interface_->startStream();
      }
      return true;
    } catch (const RtAudioError& err) {
      if (error_message) {
        *error_message = err.getMessage();
      }
    } catch (const std::exception& err) {
      if (error_message) {
        *error_message = err.what();
      }
    }

    // Attempt rollback so audio doesn't stay dead if the new device rejected
    // the stream configuration.
    try {
      StopLocked();
      OpenStreamLocked(prev_input, prev_output);
      if (was_running) {
        audio_interface_->startStream();
      }
    } catch (...) {
    }
    return false;
  }

  std::uint32_t sample_rate() const {
    std::lock_guard<std::mutex> lock(control_mu_);
    return sample_rate_;
  }

  int input_device_id() const {
    std::lock_guard<std::mutex> lock(control_mu_);
    return input_device_id_;
  }

  int output_device_id() const {
    std::lock_guard<std::mutex> lock(control_mu_);
    return output_device_id_;
  }

  std::vector<DeviceEntry> known_devices() const {
    std::lock_guard<std::mutex> lock(control_mu_);
    return known_devices_;
  }

  unsigned int frames_to_buffer() const {
    std::lock_guard<std::mutex> lock(control_mu_);
    return frames_to_buffer_;
  }

  std::uint64_t OverflowCount() const {
    return stream_settings_.overflow_count.load(std::memory_order_relaxed);
  }

  SignalTapBuffer<8192>& signal_tap() noexcept {
    return stream_settings_.signal_tap;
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
  void AbortLocked() {
    if (audio_interface_ && audio_interface_->isStreamRunning()) {
      audio_interface_->abortStream();
    }
  }

  void StopLocked() {
    AbortLocked();
    if (audio_interface_ && audio_interface_->isStreamOpen()) {
      audio_interface_->closeStream();
    }
  }

  void OpenStreamLocked(int input_device_index, int output_device_index) {
    // Recreate RtAudio instance so newly connected/disconnected USB audio
    // interfaces are discovered and backend state is completely fresh.
    // Probe all devices NOW (while any previous stream is closed) with ALSA
    // probe warnings muted so unplugged HDMI ports don't spam stderr and active
    // Linux ALSA `hw:` devices never appear "busy" to UI device queries.
    audio_interface_ = std::make_unique<RtAudio>();
    audio_interface_->showWarnings(false);
    const int device_count =
        static_cast<int>(audio_interface_->getDeviceCount());

    std::vector<RtAudio::DeviceInfo> all_infos(
        static_cast<std::size_t>(std::max(0, device_count)));
    known_devices_.clear();
    for (int i = 0; i < device_count; ++i) {
      all_infos[static_cast<std::size_t>(i)] =
          audio_interface_->getDeviceInfo(static_cast<unsigned int>(i));
      if (all_infos[static_cast<std::size_t>(i)].probed) {
        known_devices_.push_back(
            DeviceEntry{i, all_infos[static_cast<std::size_t>(i)]});
      }
    }

    if (output_device_index < 0 || output_device_index >= device_count) {
      throw std::out_of_range("Output audio device index out of range");
    }
    const auto& output_device =
        all_infos[static_cast<std::size_t>(output_device_index)];
    if (!output_device.probed || output_device.outputChannels == 0) {
      throw std::runtime_error("Selected output device has no output channels");
    }

    const bool use_demo_input = (input_device_index == kDemoInputDeviceId);
    RtAudio::DeviceInfo input_device{};
    if (!use_demo_input) {
      if (input_device_index < 0 || input_device_index >= device_count) {
        throw std::out_of_range("Input audio device index out of range");
      }
      input_device = all_infos[static_cast<std::size_t>(input_device_index)];
      if (!input_device.probed || input_device.inputChannels == 0) {
        throw std::runtime_error("Selected input device has no input channels");
      }
    }

    if (use_demo_input) {
      sample_rate_ = output_device.preferredSampleRate;
    } else {
      sample_rate_ = std::min(input_device.preferredSampleRate,
                              output_device.preferredSampleRate);
    }
    if (sample_rate_ == 0) {
      sample_rate_ = 44100;
    }

    stream_settings_.num_output_channels =
        static_cast<int>(output_device.outputChannels);

    output_stream_parameters_ = RtAudio::StreamParameters{};
    output_stream_parameters_.deviceId =
        static_cast<unsigned int>(output_device_index);
    output_stream_parameters_.nChannels = output_device.outputChannels;

    RtAudio::StreamParameters* input_params_ptr = nullptr;
    if (!use_demo_input) {
      input_stream_parameters_ = RtAudio::StreamParameters{};
      input_stream_parameters_.deviceId =
          static_cast<unsigned int>(input_device_index);
      // Most guitars just output mono.
      input_stream_parameters_.nChannels = 1;
      input_params_ptr = &input_stream_parameters_;
    }

    audio_interface_->showWarnings(true);
    frames_to_buffer_ = 32;
    stream_options_ = RtAudio::StreamOptions{};

    input_device_id_ = input_device_index;
    output_device_id_ = output_device_index;

    // Notify sample-rate / input-mode listeners before the stream starts so
    // pedals and Playback update without racing the audio callback.
    if (on_reconfigured_) {
      on_reconfigured_(sample_rate_, input_device_id_, output_device_id_);
    }

    audio_interface_->openStream(
        &output_stream_parameters_, input_params_ptr, RTAUDIO_FLOAT32,
        sample_rate_, &frames_to_buffer_, &internal::callback,
        &stream_settings_, &stream_options_);
  }

  mutable std::mutex control_mu_;
  std::unique_ptr<RtAudio> audio_interface_;
  RtAudio::StreamParameters input_stream_parameters_;
  RtAudio::StreamParameters output_stream_parameters_;
  RtAudio::StreamOptions stream_options_;
  internal::StreamSettings stream_settings_;
  ReconfigureCallback on_reconfigured_;
  int input_device_id_ = kDemoInputDeviceId;
  int output_device_id_ = 0;
  std::uint32_t sample_rate_ = 44100;
  unsigned int frames_to_buffer_ = 0;
  std::vector<DeviceEntry> known_devices_;
};

#endif /* AUDIO_TRANSFORMER_H */
