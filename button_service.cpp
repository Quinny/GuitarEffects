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
constexpr std::int64_t kPollTimeoutNs = 100LL * 1000LL * 1000LL;  // 100 ms
constexpr const char* kGpioChipPath = "/dev/gpiochip0";
constexpr const char* kConsumerName = "guitar_effects";

void DispatchDebouncedPress(
    unsigned int pin,
    std::int64_t event_ns,
    std::array<std::int64_t, kButtonMap.size()>* last_press_ns,
    PedalBoard& pedal_board,
    const ButtonService::UpdateCallback& on_update) {
  for (std::size_t b = 0; b < kButtonMap.size(); ++b) {
    if (kButtonMap[b].gpio_pin != pin) {
      continue;
    }
    if (event_ns - (*last_press_ns)[b] < kDebounceNs) {
      break;
    }
    (*last_press_ns)[b] = event_ns;

    if (pedal_board.Push(kButtonMap[b].pedal_index) && on_update) {
      on_update();
    }
    break;
  }
}

#if defined(GPIOD_LINE_BULK_MAX_LINES)

// libgpiod v1.x backend (Raspberry Pi OS Bullseye / Bookworm).
void RunGpiodLoop(std::atomic<bool>& running,
                  PedalBoard& pedal_board,
                  const ButtonService::UpdateCallback& on_update) {
  gpiod_chip* chip = gpiod_chip_open(kGpioChipPath);
  if (!chip) {
    std::cerr << "ButtonService: unable to open " << kGpioChipPath << " ("
              << std::strerror(errno) << "); physical buttons disabled."
              << std::endl;
    running.store(false, std::memory_order_release);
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
      running.store(false, std::memory_order_release);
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
    running.store(false, std::memory_order_release);
    return;
  }

  std::array<std::int64_t, kButtonMap.size()> last_press_ns{};
  last_press_ns.fill(-kDebounceNs);

  while (running.load(std::memory_order_acquire)) {
    const timespec timeout{0, kPollTimeoutNs};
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
      const std::int64_t event_ns =
          static_cast<std::int64_t>(event.ts.tv_sec) * 1000000000LL +
          static_cast<std::int64_t>(event.ts.tv_nsec);
      DispatchDebouncedPress(pin, event_ns, &last_press_ns, pedal_board,
                             on_update);
    }
  }

  gpiod_line_release_bulk(&bulk);
  gpiod_chip_close(chip);
}

#else

// libgpiod v2.x backend (Raspberry Pi OS Trixie / Debian 13+).
void RunGpiodLoop(std::atomic<bool>& running,
                  PedalBoard& pedal_board,
                  const ButtonService::UpdateCallback& on_update) {
  gpiod_chip* chip = gpiod_chip_open(kGpioChipPath);
  if (!chip) {
    std::cerr << "ButtonService: unable to open " << kGpioChipPath << " ("
              << std::strerror(errno) << "); physical buttons disabled."
              << std::endl;
    running.store(false, std::memory_order_release);
    return;
  }

  gpiod_line_settings* settings = gpiod_line_settings_new();
  gpiod_line_config* line_cfg = gpiod_line_config_new();
  gpiod_request_config* req_cfg = gpiod_request_config_new();
  if (!settings || !line_cfg || !req_cfg) {
    std::cerr << "ButtonService: failed to allocate libgpiod v2 config; "
                 "physical buttons disabled."
              << std::endl;
    if (req_cfg) gpiod_request_config_free(req_cfg);
    if (line_cfg) gpiod_line_config_free(line_cfg);
    if (settings) gpiod_line_settings_free(settings);
    gpiod_chip_close(chip);
    running.store(false, std::memory_order_release);
    return;
  }

  gpiod_line_settings_set_direction(settings, GPIOD_LINE_DIRECTION_INPUT);
  gpiod_line_settings_set_edge_detection(settings, GPIOD_LINE_EDGE_FALLING);
  gpiod_line_settings_set_bias(settings, GPIOD_LINE_BIAS_PULL_UP);

  std::array<unsigned int, kButtonMap.size()> offsets{};
  for (std::size_t i = 0; i < kButtonMap.size(); ++i) {
    offsets[i] = kButtonMap[i].gpio_pin;
  }

  if (gpiod_line_config_add_line_settings(line_cfg, offsets.data(),
                                          offsets.size(), settings) < 0) {
    std::cerr << "ButtonService: failed to configure GPIO line settings ("
              << std::strerror(errno) << "); physical buttons disabled."
              << std::endl;
    gpiod_request_config_free(req_cfg);
    gpiod_line_config_free(line_cfg);
    gpiod_line_settings_free(settings);
    gpiod_chip_close(chip);
    running.store(false, std::memory_order_release);
    return;
  }

  gpiod_request_config_set_consumer(req_cfg, kConsumerName);
  gpiod_line_request* request =
      gpiod_chip_request_lines(chip, req_cfg, line_cfg);

  gpiod_request_config_free(req_cfg);
  gpiod_line_config_free(line_cfg);
  gpiod_line_settings_free(settings);
  gpiod_chip_close(chip);

  if (!request) {
    std::cerr << "ButtonService: failed to request GPIO lines ("
              << std::strerror(errno) << "); physical buttons disabled."
              << std::endl;
    running.store(false, std::memory_order_release);
    return;
  }

  static constexpr std::size_t kEventBufferCapacity = 16;
  gpiod_edge_event_buffer* event_buf =
      gpiod_edge_event_buffer_new(kEventBufferCapacity);
  if (!event_buf) {
    std::cerr << "ButtonService: failed to allocate GPIO edge event buffer; "
                 "physical buttons disabled."
              << std::endl;
    gpiod_line_request_release(request);
    running.store(false, std::memory_order_release);
    return;
  }

  std::array<std::int64_t, kButtonMap.size()> last_press_ns{};
  last_press_ns.fill(-kDebounceNs);

  while (running.load(std::memory_order_acquire)) {
    const int wait_rc =
        gpiod_line_request_wait_edge_events(request, kPollTimeoutNs);
    if (wait_rc < 0) {
      if (errno == EINTR) {
        continue;
      }
      std::cerr << "ButtonService: error waiting for GPIO events ("
                << std::strerror(errno) << ")" << std::endl;
      break;
    }
    if (wait_rc == 0) {
      continue;
    }

    const int num_events = gpiod_line_request_read_edge_events(
        request, event_buf, kEventBufferCapacity);
    if (num_events < 0) {
      if (errno == EINTR) {
        continue;
      }
      std::cerr << "ButtonService: error reading GPIO events ("
                << std::strerror(errno) << ")" << std::endl;
      break;
    }

    for (int i = 0; i < num_events; ++i) {
      gpiod_edge_event* event = gpiod_edge_event_buffer_get_event(
          event_buf, static_cast<unsigned long>(i));
      if (!event || gpiod_edge_event_get_event_type(event) !=
                        GPIOD_EDGE_EVENT_FALLING_EDGE) {
        continue;
      }

      const unsigned int pin = gpiod_edge_event_get_line_offset(event);
      const std::int64_t event_ns =
          static_cast<std::int64_t>(gpiod_edge_event_get_timestamp_ns(event));
      DispatchDebouncedPress(pin, event_ns, &last_press_ns, pedal_board,
                             on_update);
    }
  }

  gpiod_edge_event_buffer_free(event_buf);
  gpiod_line_request_release(request);
}

#endif  // defined(GPIOD_LINE_BULK_MAX_LINES)

}  // namespace

ButtonService::~ButtonService() { Stop(); }

void ButtonService::Start(PedalBoard& pedal_board, UpdateCallback on_update) {
  bool expected = false;
  if (!running_.compare_exchange_strong(expected, true)) {
    return;
  }

  worker_ = std::thread([this, &pedal_board,
                         on_update = std::move(on_update)]() {
    RunGpiodLoop(running_, pedal_board, on_update);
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
