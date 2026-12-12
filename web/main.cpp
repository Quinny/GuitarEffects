#define CROW_MAIN

#include <atomic>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>

#include "visualization/visualizer.h"

#include "audio_transformer.h"
#include "crow.h"
#include "playback.h"
#include "web/handlers.h"
#include "web/pedal_board.h"

int main(int argc, char* argv[]) {
  const bool in_debug_mode = argc > 1 && std::strcmp(argv[1], "debug") == 0;

  crow::SimpleApp app;
  PedalBoard pedal_board;
  AudioDeviceManager device_manager("devices.txt");

  ActivePedalHandler active_pedal_handler(&pedal_board);
  CROW_ROUTE(app, "/active_pedals")(active_pedal_handler);

  UpdatesHandler updates_handler;
  CROW_ROUTE(app, "/updates")
      .websocket()
      .onopen([&](crow::websocket::connection& conn) {
        updates_handler.RegisterConnection(&conn);
      })
      .onclose(
          [&](crow::websocket::connection& conn,
              const std::string& /* reason */) {
            updates_handler.RemoveConnection(&conn);
          });

  AddPedalHandler add_pedal_handler(&pedal_board, &updates_handler);
  CROW_ROUTE(app, "/add_pedal/<string>")
      .methods("GET"_method, "POST"_method)(add_pedal_handler);

  RemovePedalHandler remove_pedal_handler(&pedal_board, &updates_handler);
  CROW_ROUTE(app, "/remove_pedal/<int>")
      .methods("GET"_method, "POST"_method)(remove_pedal_handler);

  PushButtonHandler push_button_handler(&pedal_board, &updates_handler);
  CROW_ROUTE(app, "/push_button/<int>")
      .methods("GET"_method, "POST"_method)(push_button_handler);

  AdjustKnobHandler adjust_knob_handler(&pedal_board, &updates_handler);
  CROW_ROUTE(app, "/adjust_knob/<int>")
      .methods("GET"_method, "POST"_method)(adjust_knob_handler);

  AvailablePedalHandler available_pedal_handler;
  CROW_ROUTE(app, "/available_pedals")(available_pedal_handler);

  GetDevicesHandler get_devices_handler(&device_manager);
  CROW_ROUTE(app, "/devices")(get_devices_handler);

  SelectDevicesHandler select_devices_handler(&device_manager,
                                              &updates_handler);
  CROW_ROUTE(app, "/select_devices")
      .methods("GET"_method, "POST"_method)(select_devices_handler);

  StaticFileHandler static_file_handler(/* directory = */ "static");
  CROW_ROUTE(app, "/")
  ([handler = static_file_handler]() {
    return handler("index.html");
  });

  TemperatureHandler temperature_handler;
  CROW_ROUTE(app, "/temp")(temperature_handler);

  CROW_ROUTE(app, "/<string>")(StaticFileHandler(static_file_handler));

  FrameBuffer frame_buffer(/* max_size= */ 44100);
  Visualizer v(&frame_buffer, /* fps= */ 30);

  // Preload clean guitar demo riff so switching to "Pre-recorded Demo Riff"
  // from the web UI is instantaneous with zero disk latency.
  Playback pb;
  if (!pb.LoadWav("../pedals/wav_files/geetar.wav")) {
    pb.Load("../recording");
  }

  std::atomic<bool> use_demo_input{false};
  auto transform_block = [&use_demo_input, &pedal_board, &pb, &frame_buffer](
                             SignalType* buffer, unsigned int num_frames) {
    if (use_demo_input.load(std::memory_order_acquire) && !pb.empty()) {
      pb.FillBlock(buffer, num_frames);
    }
    pedal_board.TransformBlock(buffer, num_frames);
    frame_buffer.AddBlock(buffer, num_frames);
  };

  auto on_reconfigured = [&](std::uint32_t sample_rate, int input_id,
                             int /* output_id */) {
    use_demo_input.store(
        input_id == AudioTransformer::kDemoInputDeviceId,
        std::memory_order_release);
    pb.SetOutputSampleRate(sample_rate);
    pedal_board.SetSampleRate(sample_rate);
  };

  const auto initial_devices =
      device_manager.SelectInitialDevices(/* force_demo_input= */ in_debug_mode);
  AudioTransformer at(transform_block, initial_devices.first,
                      initial_devices.second, on_reconfigured);
  device_manager.AttachTransformer(&at);
  at.Start();

  if (!in_debug_mode) {
    app.loglevel(crow::LogLevel::WARNING);
  }

  std::thread app_thread([&]() { app.port(in_debug_mode ? 8080 : 80).run(); });
  v.BlockingStart();
  app.stop();
  app_thread.join();
  at.Stop();
  return 0;
}
