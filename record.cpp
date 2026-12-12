#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <vector>

#include "audio_transformer.h"
#include "signal_type.h"

namespace {

// Lock-free single-producer single-consumer buffer pre-allocated up front so
// the audio callback never allocates on the heap while recording.
class RecordingBuffer {
public:
  explicit RecordingBuffer(std::size_t max_samples)
      : max_samples_(max_samples), samples_(max_samples, 0.0f) {}

  void PushBlock(const SignalType* data, unsigned int count) noexcept {
    const std::size_t pos = write_pos_.load(std::memory_order_relaxed);
    if (pos >= max_samples_) {
      return;
    }
    const std::size_t to_copy =
        std::min<std::size_t>(count, max_samples_ - pos);
    std::copy(data, data + to_copy, samples_.data() + pos);
    write_pos_.store(pos + to_copy, std::memory_order_release);
  }

  std::vector<SignalType> Take() {
    const std::size_t n = write_pos_.load(std::memory_order_acquire);
    return std::vector<SignalType>(samples_.begin(),
                                   samples_.begin() + static_cast<std::ptrdiff_t>(n));
  }

private:
  std::size_t max_samples_;
  std::vector<SignalType> samples_;
  std::atomic<std::size_t> write_pos_{0};
};

}  // namespace

// Record audio signal and dump it to a file called "recording" which can then
// be read by a Playback object (see playback.h).
int main(int argc, char* argv[]) {
  AudioTransformer::DumpDeviceInfo();

  int input_device = 1;
  int output_device = 2;
  if (argc >= 3) {
    input_device = std::atoi(argv[1]);
    output_device = std::atoi(argv[2]);
  } else {
    std::cout << "Input device ID: ";
    if (!(std::cin >> input_device)) {
      std::cerr << "Invalid input device ID" << std::endl;
      return 1;
    }
    std::cout << "Output device ID: ";
    if (!(std::cin >> output_device)) {
      std::cerr << "Invalid output device ID" << std::endl;
      return 1;
    }
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
  }

  // Pre-allocate up to 120 seconds at 48 kHz so the audio callback never
  // allocates on the heap.
  RecordingBuffer recording_buffer(/* max_samples= */ 48000 * 120);
  AudioTransformer at(
      [&recording_buffer](SignalType* buffer, unsigned int num_frames) {
        recording_buffer.PushBlock(buffer, num_frames);
      },
      input_device, output_device);

  at.Start();
  std::cout << "Press Enter to stop recording..." << std::endl;
  std::cin.get();
  at.Stop();

  const std::vector<SignalType> recorded_signal = recording_buffer.Take();
  std::cout << "Recorded " << recorded_signal.size() << " frames" << std::endl;

  std::ofstream output_file("recording");
  if (!output_file) {
    std::cerr << "Failed to open recording for writing" << std::endl;
    return 1;
  }
  for (const auto& signal : recorded_signal) {
    output_file << signal << " ";
  }

  return 0;
}
