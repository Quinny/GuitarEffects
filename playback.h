#ifndef PLAYBACK_H
#define PLAYBACK_H

#include <cstddef>
#include <fstream>
#include <string>
#include <vector>

#include "signal_type.h"

// Reads a recording file (see record.cpp to generate such files) into memory
// and replays the signal in a loop through the "next()" method.
//
// This is useful when debugging/testing new pedals as you don't need to keep
// your guitar around. You can just make a recording and then loop it back
// through the effects loop.
class Playback {
 public:
  Playback() = default;

  explicit Playback(const std::string& filename) { Load(filename); }

  bool Load(const std::string& filename) {
    frames_.clear();
    next_frame_ = 0;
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

  SignalType next() {
    if (frames_.empty()) {
      return 0.0f;
    }
    const auto signal = frames_[next_frame_];
    next_frame_ = (next_frame_ + 1) % frames_.size();
    return signal;
  }

  bool empty() const { return frames_.empty(); }
  const std::vector<SignalType>& frames() const { return frames_; }

 private:
  std::vector<SignalType> frames_;
  std::size_t next_frame_ = 0;
};

#endif /* PLAYBACK_H */
