#define CROW_MAIN

#include <atomic>
#include <cstring>
#include <iostream>
#include <string>

#include "audio_transformer.h"
#include "button_service.h"
#include "crow.h"
#include "playback.h"
#include "web/handlers.h"
#include "web/pedal_board.h"

int main(int argc, char* argv[]) {
  const bool in_debug_mode = argc > 1 && std::strcmp(argv[1], "debug") == 0;
  const int listen_port = in_debug_mode ? 8080 : 80;

  crow::SimpleApp app;
  PedalBoard pedal_board;
  AudioDeviceManager device_manager("devices.txt");
  SignalStreamHandler signal_stream_handler(/* broadcast_hz= */ 45);
  ButtonService button_service;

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

  CROW_ROUTE(app, "/ws/signal")
      .websocket()
      .onopen([&](crow::websocket::connection& conn) {
        signal_stream_handler.OnOpen(&conn);
      })
      .onmessage([&](crow::websocket::connection& conn,
                     const std::string& data,
                     bool is_binary) {
        signal_stream_handler.OnMessage(&conn, data, is_binary);
      })
      .onclose([&](crow::websocket::connection& conn,
                   const std::string& /* reason */) {
        signal_stream_handler.OnClose(&conn);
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

  NetworkInfoHandler network_info_handler(listen_port);
  CROW_ROUTE(app, "/api/network-info")(network_info_handler);

  CROW_ROUTE(app, "/<string>")(StaticFileHandler(static_file_handler));

  // Preload clean guitar demo riff so switching to "Pre-recorded Demo Riff"
  // from the web UI is instantaneous with zero disk latency.
  Playback pb;
  if (!pb.LoadWav("../pedals/wav_files/geetar.wav")) {
    pb.Load("../recording");
  }

  std::atomic<bool> use_demo_input{false};
  auto transform_block = [&use_demo_input, &pedal_board, &pb](
                             SignalType* buffer, unsigned int num_frames) {
    if (use_demo_input.load(std::memory_order_acquire) && !pb.empty()) {
      pb.FillBlock(buffer, num_frames);
    }
    pedal_board.TransformBlock(buffer, num_frames);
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
  signal_stream_handler.Start(&at.signal_tap());
  button_service.Start(pedal_board,
                       [&updates_handler]() { updates_handler.OnUpdate(); });
  at.Start();

  if (!in_debug_mode) {
    app.loglevel(crow::LogLevel::WARNING);
  }

  app.port(listen_port).run();
  button_service.Stop();
  signal_stream_handler.Stop();
  at.Stop();
  return 0;
}
