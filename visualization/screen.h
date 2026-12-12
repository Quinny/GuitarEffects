#ifndef SCREEN_H
#define SCREEN_H

#include <SDL2/SDL.h>
#include <iostream>
#include <string>
#include <vector>

#include "visualization/sdl-ptrs.h"

// A RAII wrapper around an SDL window and renderer.
class Screen {
 public:
  explicit Screen(const std::string& title) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
      std::cerr << "SDL_Init failed: " << SDL_GetError() << std::endl;
      open_ = false;
      return;
    }

    SDL_DisplayMode display_mode;
    if (SDL_GetCurrentDisplayMode(/* display_index = */ 0, &display_mode) == 0 &&
        display_mode.w > 0 && display_mode.h > 0) {
      width_ = display_mode.w;
      height_ = display_mode.h;
    } else {
      width_ = 800;
      height_ = 480;
    }

    window_.reset(SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED,
                                   SDL_WINDOWPOS_CENTERED, width_, height_,
                                   SDL_WINDOW_SHOWN));
    if (!window_) {
      std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << std::endl;
      SDL_Quit();
      open_ = false;
      return;
    }

    renderer_.reset(SDL_CreateRenderer(
        window_.get(), /* index = */ -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC));
    if (!renderer_) {
      renderer_.reset(SDL_CreateRenderer(window_.get(), /* index = */ -1, 0));
    }
    if (!renderer_) {
      std::cerr << "SDL_CreateRenderer failed: " << SDL_GetError() << std::endl;
      window_.reset();
      SDL_Quit();
      open_ = false;
      return;
    }
  }

  bool is_open() const { return open_ && window_ && renderer_; }
  int width() const { return width_; }
  int height() const { return height_; }

  void Update() {
    if (renderer_) {
      SDL_RenderPresent(renderer_.get());
    }
  }

  void DrawLines(const std::vector<SDL_Point>& points) {
    if (!renderer_ || points.size() < 2) {
      return;
    }
    SDL_SetRenderDrawColor(renderer_.get(), 255, 255, 255, 255);
    SDL_RenderDrawLines(renderer_.get(), points.data(),
                        static_cast<int>(points.size()));
  }

  void Clear() {
    if (!renderer_) {
      return;
    }
    SDL_SetRenderDrawColor(renderer_.get(), 0, 0, 0, 255);
    SDL_RenderClear(renderer_.get());
  }

  void Close() {
    if (!open_) {
      return;
    }

    // Destroy renderer before window as required by SDL2.
    renderer_.reset();
    window_.reset();
    SDL_Quit();
    open_ = false;
  }

  ~Screen() { Close(); }

 private:
  SdlWindowPtr window_;
  SdlRendererPtr renderer_;
  bool open_ = true;
  int width_ = 800;
  int height_ = 480;
};

#endif /* SCREEN_H */
