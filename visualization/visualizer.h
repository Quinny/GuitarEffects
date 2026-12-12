#ifndef VISUALIZER_H
#define VISUALIZER_H

#include "visualization/frame_buffer.h"
#include "visualization/screen.h"

#include <SDL2/SDL.h>
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <thread>
#include <vector>

class Visualizer {
 public:
  Visualizer(FrameBuffer* frame_buffer, int fps)
      : frame_buffer_(frame_buffer),
        screen_(/* title= */ "Audio Signal Visualizer"),
        seconds_per_frame_(1.0 / std::max(fps, 1)) {}

  // Start the UI process and block the current thread until the window is
  // closed.
  void BlockingStart() {
    if (!screen_.is_open()) {
      return;
    }

    while (!CheckQuit()) {
      using Clock = std::chrono::steady_clock;
      const auto frame_start = Clock::now();
      RenderSignal();
      const auto frame_duration = Clock::now() - frame_start;
      if (frame_duration < seconds_per_frame_) {
        std::this_thread::sleep_for(seconds_per_frame_ - frame_duration);
      }
    }
    screen_.Close();
  }

 private:
  int SignalToY(SignalType signal) const {
    const int half_h = screen_.height() / 2;
    const int y = static_cast<int>(half_h * signal) + half_h;
    return std::clamp(y, 0, std::max(0, screen_.height() - 1));
  }

  // Render the audio signal from the frame buffer to the screen.
  void RenderSignal() {
    frame_buffer_->Consume(&frames_);
    points_.clear();

    const int w = screen_.width();
    if (frames_.empty()) {
      const int mid_y = screen_.height() / 2;
      points_.push_back({0, mid_y});
      points_.push_back({std::max(1, w - 1), mid_y});
    } else if (frames_.size() <= static_cast<std::size_t>(w * 2)) {
      points_.reserve(frames_.size());
      const double dx =
          frames_.size() > 1 ? static_cast<double>(w) / frames_.size() : 0.0;
      for (std::size_t i = 0; i < frames_.size(); ++i) {
        points_.push_back({static_cast<int>(dx * i), SignalToY(frames_[i])});
      }
    } else {
      // Min/max envelope per pixel column so large buffers render quickly and
      // accurately without overdraw.
      points_.reserve(static_cast<std::size_t>(w) * 2);
      const double samples_per_pixel =
          static_cast<double>(frames_.size()) / static_cast<double>(w);
      for (int x = 0; x < w; ++x) {
        const std::size_t start = static_cast<std::size_t>(x * samples_per_pixel);
        const std::size_t end = std::min<std::size_t>(
            frames_.size(),
            static_cast<std::size_t>((x + 1) * samples_per_pixel));
        if (start >= end) {
          continue;
        }
        SignalType min_s = frames_[start];
        SignalType max_s = frames_[start];
        for (std::size_t i = start + 1; i < end; ++i) {
          min_s = std::min(min_s, frames_[i]);
          max_s = std::max(max_s, frames_[i]);
        }
        points_.push_back({x, SignalToY(min_s)});
        if (max_s != min_s) {
          points_.push_back({x, SignalToY(max_s)});
        }
      }
    }

    screen_.Clear();
    screen_.DrawLines(points_);
    screen_.Update();
  }

  bool CheckQuit() {
    SDL_Event sdl_event;
    while (SDL_PollEvent(&sdl_event)) {
      if (sdl_event.type == SDL_QUIT) {
        return true;
      }
      if (sdl_event.type == SDL_WINDOWEVENT &&
          sdl_event.window.event == SDL_WINDOWEVENT_CLOSE) {
        return true;
      }
    }
    return false;
  }

  FrameBuffer* frame_buffer_;
  Screen screen_;
  std::chrono::duration<double> seconds_per_frame_;
  std::vector<SignalType> frames_;
  std::vector<SDL_Point> points_;
};

#endif /* VISUALIZER_H */
