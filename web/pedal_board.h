#ifndef PEDAL_BOARD_H
#define PEDAL_BOARD_H

#include "pedal.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

class PedalBoard : public Pedal {
public:
  using Pedal::AdjustKnob;
  using Pedal::Push;

  void AddPedal(std::unique_ptr<Pedal> pedal) {
    if (!pedal) {
      return;
    }
    pedal->SetSampleRate(sample_rate_);
    std::lock_guard<std::mutex> lock(mutex_);
    pedals_.push_back(std::move(pedal));
  }

  void SetSampleRate(std::uint32_t sample_rate) override {
    if (sample_rate == 0) {
      return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    sample_rate_ = sample_rate;
    for (const auto& pedal : pedals_) {
      pedal->SetSampleRate(sample_rate_);
    }
  }

  SignalType Transform(SignalType input) override {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& pedal : pedals_) {
      if (pedal->Enabled()) {
        input = pedal->Transform(input);
      }
    }
    return input;
  }

  void TransformBlock(SignalType* buffer, unsigned int num_frames) override {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& pedal : pedals_) {
      if (pedal->Enabled()) {
        pedal->TransformBlock(buffer, num_frames);
      }
    }
  }

  bool AdjustKnob(int pedal_index, const PedalKnob& knob) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!IsValidIndex(pedal_index)) {
      return false;
    }
    pedals_[static_cast<std::size_t>(pedal_index)]->AdjustKnob(knob);
    return true;
  }

  bool RemovePedal(int pedal_index) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!IsValidIndex(pedal_index)) {
      return false;
    }
    pedals_.erase(pedals_.begin() + pedal_index);
    return true;
  }

  PedalInfo Describe() override {
    PedalInfo info;
    info.name = "PedalBoard";
    info.state = State();
    return info;
  }

  bool Push(int index) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!IsValidIndex(index)) {
      return false;
    }
    pedals_[static_cast<std::size_t>(index)]->Push();
    return true;
  }

  std::vector<PedalInfo> GetPedals() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<PedalInfo> pedals;
    pedals.reserve(pedals_.size());
    for (const auto& pedal : pedals_) {
      pedals.push_back(pedal->Describe());
      pedals.back().category = pedal->Category();
      pedals.back().state = pedal->State();
    }
    return pedals;
  }

private:
  bool IsValidIndex(int index) const {
    return index >= 0 && static_cast<std::size_t>(index) < pedals_.size();
  }

  mutable std::mutex mutex_;
  std::vector<std::unique_ptr<Pedal>> pedals_;
};

#endif /* PEDAL_BOARD_H */
