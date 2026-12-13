#ifndef BUTTON_SERVICE_H
#define BUTTON_SERVICE_H

#include <atomic>
#include <functional>
#include <thread>

#include "web/pedal_board.h"

// Monitors physical Raspberry Pi GPIO footswitch buttons (BCM pins 6, 12, 16,
// 20, 21) in-process on Linux via libgpiod, and compiles as a clean no-op on
// macOS and other non-Linux platforms.
class ButtonService {
public:
  using UpdateCallback = std::function<void()>;

  ButtonService() = default;
  ButtonService(const ButtonService&) = delete;
  ButtonService& operator=(const ButtonService&) = delete;
  ~ButtonService();

  // Start monitoring GPIO button presses and dispatching `PedalBoard::Push`
  // directly in-process. Optional `on_update` is invoked after a valid pedal
  // state change to broadcast updates to connected WebSocket UI clients.
  void Start(PedalBoard& pedal_board, UpdateCallback on_update = nullptr);

  // Stop monitoring and join the background worker thread if running.
  void Stop();

private:
  std::atomic<bool> running_{false};
  std::thread worker_;
};

#endif /* BUTTON_SERVICE_H */
