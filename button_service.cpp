#include "button_service.h"

#if defined(__linux__) || defined(BUTTON_SERVICE_FORCE_LINUX_GPIOD)

#include <gpiod.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <iostream>
#include <thread>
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

// Software settle check used when kernel debounce is unavailable (libgpiod v1).
constexpr auto kSettleCheckDelay = std::chrono::milliseconds(15);
// Minimum interval between two distinct button presses (250 ms).
constexpr std::int64_t kMinPressIntervalNs = 250LL * 1000LL * 1000LL;
// Lockout window after a rising (release) edge so spring bounce during button
// release cannot re-trigger a false press even after a long hold (100 ms).
constexpr std::int64_t kPostReleaseGuardNs = 100LL * 1000LL * 1000LL;
constexpr std::int64_t kPollTimeoutNs = 100LL * 1000LL * 1000LL;  // 100 ms
constexpr const char* kGpioChipPath = "/dev/gpiochip0";
constexpr const char* kConsumerName = "guitar_effects";

struct ButtonTrackState {
  bool is_pressed = false;
  std::int64_t last_press_ns = -kMinPressIntervalNs;
  std::int64_t last_release_ns = -kPostReleaseGuardNs;
};

int FindButtonSlot(unsigned int pin) {
  for (std::size_t b = 0; b < kButtonMap.size(); ++b) {
    if (kButtonMap[b].gpio_pin == pin) {
      return static_cast<int>(b);
    }
  }
  return -1;
}

bool CanAcceptPress(const ButtonTrackState& state, std::int64_t event_ns) {
  if (state.is_pressed) {
    return false;
  }
  if (event_ns - state.last_press_ns < kMinPressIntervalNs) {
    return false;
  }
  if (event_ns - state.last_release_ns < kPostReleaseGuardNs) {
    return false;
  }
  return true;
}

void RecordRelease(ButtonTrackState* state, std::int64_t event_ns) {
  state->is_pressed = false;
  state->last_release_ns = event_ns;
}

void CommitPress(int slot,
                 std::int64_t event_ns,
                 std::array<ButtonTrackState, kButtonMap.size()>* states,
                 PedalBoard& pedal_board,
                 const ButtonService::UpdateCallback& on_update) {
  auto& st = (*states)[static_cast<std::size_t>(slot)];
  st.is_pressed = true;
  st.last_press_ns = event_ns;
  if (pedal_board.Push(kButtonMap[static_cast<std::size_t>(slot)].pedal_index) &&
      on_update) {
    on_update();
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
  config.request_type = GPIOD_LINE_REQUEST_EVENT_BOTH_EDGES;
  config.flags = GPIOD_LINE_REQUEST_FLAG_BIAS_PULL_UP;
  if (gpiod_line_request_bulk(&bulk, &config, nullptr) < 0) {
    std::cerr << "ButtonService: failed to request GPIO lines ("
              << std::strerror(errno) << "); physical buttons disabled."
              << std::endl;
    gpiod_chip_close(chip);
    running.store(false, std::memory_order_release);
    return;
  }

  std::array<ButtonTrackState, kButtonMap.size()> states{};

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

      const int slot = FindButtonSlot(gpiod_line_offset(line));
      if (slot < 0) {
        continue;
      }
      const std::int64_t event_ns =
          static_cast<std::int64_t>(event.ts.tv_sec) * 1000000000LL +
          static_cast<std::int64_t>(event.ts.tv_nsec);

      if (event.event_type == GPIOD_LINE_EVENT_RISING_EDGE) {
        RecordRelease(&states[static_cast<std::size_t>(slot)], event_ns);
      } else if (event.event_type == GPIOD_LINE_EVENT_FALLING_EDGE) {
        if (!CanAcceptPress(states[static_cast<std::size_t>(slot)], event_ns)) {
          continue;
        }
        // Confirm the button is still held LOW after contact bounce settles so
        // release bounce (LOW -> HIGH -> brief LOW glitch -> HIGH) is rejected.
        std::this_thread::sleep_for(kSettleCheckDelay);
        if (gpiod_line_get_value(line) != 0) {
          RecordRelease(&states[static_cast<std::size_t>(slot)], event_ns);
          continue;
        }
        CommitPress(slot, event_ns, &states, pedal_board, on_update);
      }
    }
  }

  gpiod_line_release_bulk(&bulk);
  gpiod_chip_close(chip);
}

#else

// libgpiod v2.x backend (Raspberry Pi OS Trixie / Debian 13+).
// Kernel steady-state glitch filter: line must remain continuously at the new
// level for 20 ms before an edge is emitted (absorbs press & release chatter).
constexpr unsigned long kKernelDebounceUs = 20000UL;  // 20 ms

gpiod_line_request* RequestLinesV2(gpiod_chip* chip,
                                   const unsigned int* offsets,
                                   std::size_t num_offsets,
                                   unsigned long debounce_us) {
  gpiod_line_settings* settings = gpiod_line_settings_new();
  gpiod_line_config* line_cfg = gpiod_line_config_new();
  gpiod_request_config* req_cfg = gpiod_request_config_new();
  if (!settings || !line_cfg || !req_cfg) {
    if (req_cfg) gpiod_request_config_free(req_cfg);
    if (line_cfg) gpiod_line_config_free(line_cfg);
    if (settings) gpiod_line_settings_free(settings);
    return nullptr;
  }

  gpiod_line_settings_set_direction(settings, GPIOD_LINE_DIRECTION_INPUT);
  gpiod_line_settings_set_edge_detection(settings, GPIOD_LINE_EDGE_BOTH);
  gpiod_line_settings_set_bias(settings, GPIOD_LINE_BIAS_PULL_UP);
  if (debounce_us > 0) {
    gpiod_line_settings_set_debounce_period_us(settings, debounce_us);
  }

  gpiod_line_request* request = nullptr;
  if (gpiod_line_config_add_line_settings(line_cfg, offsets, num_offsets,
                                          settings) == 0) {
    gpiod_request_config_set_consumer(req_cfg, kConsumerName);
    request = gpiod_chip_request_lines(chip, req_cfg, line_cfg);
  }

  gpiod_request_config_free(req_cfg);
  gpiod_line_config_free(line_cfg);
  gpiod_line_settings_free(settings);
  return request;
}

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

  std::array<unsigned int, kButtonMap.size()> offsets{};
  for (std::size_t i = 0; i < kButtonMap.size(); ++i) {
    offsets[i] = kButtonMap[i].gpio_pin;
  }

  bool kernel_debounce_active = true;
  gpiod_line_request* request = RequestLinesV2(
      chip, offsets.data(), offsets.size(), kKernelDebounceUs);
  if (!request) {
    // Fallback if a kernel driver rejects hardware/gpiolib debounce period.
    kernel_debounce_active = false;
    request = RequestLinesV2(chip, offsets.data(), offsets.size(), 0);
  }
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

  std::array<ButtonTrackState, kButtonMap.size()> states{};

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
      if (!event) {
        continue;
      }

      const unsigned int pin = gpiod_edge_event_get_line_offset(event);
      const int slot = FindButtonSlot(pin);
      if (slot < 0) {
        continue;
      }
      const std::int64_t event_ns =
          static_cast<std::int64_t>(gpiod_edge_event_get_timestamp_ns(event));
      const auto type = gpiod_edge_event_get_event_type(event);

      if (type == GPIOD_EDGE_EVENT_RISING_EDGE) {
        RecordRelease(&states[static_cast<std::size_t>(slot)], event_ns);
      } else if (type == GPIOD_EDGE_EVENT_FALLING_EDGE) {
        if (!CanAcceptPress(states[static_cast<std::size_t>(slot)], event_ns)) {
          continue;
        }
        if (!kernel_debounce_active) {
          std::this_thread::sleep_for(kSettleCheckDelay);
          if (gpiod_line_request_get_value(request, pin) !=
              GPIOD_LINE_VALUE_INACTIVE) {
            RecordRelease(&states[static_cast<std::size_t>(slot)], event_ns);
            continue;
          }
        }
        CommitPress(slot, event_ns, &states, pedal_board, on_update);
      }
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
