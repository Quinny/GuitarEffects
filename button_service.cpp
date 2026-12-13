#include "button_service.h"

#if defined(__linux__) || defined(BUTTON_SERVICE_FORCE_LINUX_GPIOD)

#include <gpiod.h>

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <iostream>
#include <utility>

namespace {

struct ButtonBinding {
  unsigned int gpio_pin;
  int pedal_index;
};

// Matches the exact BCM GPIO pin -> pedal index mapping from button_service.py.
constexpr std::array<ButtonBinding, 5> kButtonMap = {{
    {21, 0},
    {20, 1},
    {16, 2},
    {12, 3},
    {6, 4},
}};

// 80 ms contact-bounce filter window.
constexpr std::int64_t kDebounceNs = 80LL * 1000LL * 1000LL;
constexpr const char* kGpioChipPath = "/dev/gpiochip0";
constexpr const char* kConsumerName = "guitar_effects";

}  // namespace

ButtonService::~ButtonService() { Stop(); }

void ButtonService::Start(PedalBoard& pedal_board, UpdateCallback on_update) {
  bool expected = false;
  if (!running_.compare_exchange_strong(expected, true)) {
    return;
  }

  worker_ = std::thread([this, &pedal_board,
                         on_update = std::move(on_update)]() {
    gpiod_chip* chip = gpiod_chip_open(kGpioChipPath);
    if (!chip) {
      std::cerr << "ButtonService: unable to open " << kGpioChipPath << " ("
                << std::strerror(errno) << "); physical buttons disabled."
                << std::endl;
      running_.store(false, std::memory_order_release);
      return;
    }

    gpiod_line_bulk bulk;
    gpiod_line_bulk_init(&bulk);
    for (const auto& binding : kButtonMap) {
      gpiod_line* line = gpiod_chip_get_line(chip, binding.gpio_pin);
      if (!line) {
        std::cerr << "ButtonService: unable to acquire GPIO line "
                  << binding.gpio_pin << " (" << std::strerror(errno)
                  << "); physical buttons disabled." << std::endl;
        gpiod_chip_close(chip);
        running_.store(false, std::memory_order_release);
        return;
      }
      gpiod_line_bulk_add(&bulk, line);
    }

    gpiod_line_request_config config{};
    config.consumer = kConsumerName;
    config.request_type = GPIOD_LINE_REQUEST_EVENT_FALLING_EDGE;
    config.flags = GPIOD_LINE_REQUEST_FLAG_BIAS_PULL_UP;
    if (gpiod_line_request_bulk(&bulk, &config, nullptr) < 0) {
      std::cerr << "ButtonService: failed to request GPIO lines ("
                << std::strerror(errno) << "); physical buttons disabled."
                << std::endl;
      gpiod_chip_close(chip);
      running_.store(false, std::memory_order_release);
      return;
    }

    std::array<std::int64_t, kButtonMap.size()> last_press_ns{};
    last_press_ns.fill(-kDebounceNs);

    while (running_.load(std::memory_order_acquire)) {
      const timespec timeout{0, 100LL * 1000LL * 1000LL};  // 100 ms
      gpiod_line_bulk event_bulk;
      gpiod_line_bulk_init(&event_bulk);

      const int rc = gpiod_line_event_wait_bulk(&bulk, &timeout, &event_bulk);
      if (rc < 0) {
        if (errno == EINTR) {
          continue;
        }
        std::cerr << "ButtonService: error waiting for GPIO events ("
                  << std::strerror(errno) << ")" << std::endl;
        break;
      }
      if (rc == 0) {
        continue;
      }

      const unsigned int num_events = gpiod_line_bulk_num_lines(&event_bulk);
      for (unsigned int i = 0; i < num_events; ++i) {
        gpiod_line* line = gpiod_line_bulk_get_line(&event_bulk, i);
        gpiod_line_event event{};
        if (gpiod_line_event_read(line, &event) < 0) {
          continue;
        }
        if (event.event_type != GPIOD_LINE_EVENT_FALLING_EDGE) {
          continue;
        }

        const unsigned int pin = gpiod_line_offset(line);
        for (std::size_t b = 0; b < kButtonMap.size(); ++b) {
          if (kButtonMap[b].gpio_pin != pin) {
            continue;
          }
          const std::int64_t event_ns =
              static_cast<std::int64_t>(event.ts.tv_sec) * 1000000000LL +
              static_cast<std::int64_t>(event.ts.tv_nsec);
          if (event_ns - last_press_ns[b] < kDebounceNs) {
            break;
          }
          last_press_ns[b] = event_ns;

          if (pedal_board.Push(kButtonMap[b].pedal_index) && on_update) {
            on_update();
          }
          break;
        }
      }
    }

    gpiod_line_release_bulk(&bulk);
    gpiod_chip_close(chip);
  });
}

void ButtonService::Stop() {
  running_.store(false, std::memory_order_release);
  if (worker_.joinable()) {
    worker_.join();
  }
}

#else

ButtonService::~ButtonService() { Stop(); }

void ButtonService::Start(PedalBoard& /* pedal_board */,
                          UpdateCallback /* on_update */) {}

void ButtonService::Stop() {
  running_.store(false, std::memory_order_release);
  if (worker_.joinable()) {
    worker_.join();
  }
}

#endif
