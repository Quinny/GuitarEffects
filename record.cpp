#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <vector>

#include "audio_transformer.h"
#include "signal_type.h"
#include "visualization/frame_buffer.h"

// Record audio signal and dump it to a file called "recording" which can then
// be read by a Playback object (see playback.h).
int main(int argc, char* argv[]) {
  AudioTransformer::DumpDeviceInfo();

  unsigned int input_device = 1;
  unsigned int output_device = 2;
  if (argc >= 3) {
    input_device = static_cast<unsigned int>(std::atoi(argv[1]));
    output_device = static_cast<unsigned int>(std::atoi(argv[2]));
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
  FrameBuffer recording_buffer(/* max_size= */ 48000 * 120);
  AudioTransformer at(
      [&recording_buffer](SignalType* buffer, unsigned int num_frames) {
        recording_buffer.AddBlock(buffer, num_frames);
      },
      input_device, output_device);

  at.Start();
  std::cout << "Press Enter to stop recording..." << std::endl;
  std::cin.get();
  at.Stop();

  std::vector<SignalType> recorded_signal;
  recording_buffer.Consume(&recorded_signal);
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
