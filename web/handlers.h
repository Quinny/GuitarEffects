#ifndef HANDLERS_H
#define HANDLERS_H

#include "audio_transformer.h"
#include "crow.h"
#include "pedal_registry.h"
#include "pedals/all_pedals.h"
#include "rtaudio/RtAudio.h"
#include "web/pedal_board.h"
#include "web/serializers.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

struct AudioDeviceEntry {
  int device_index;
  RtAudio::DeviceInfo info;
};

class AudioDeviceManager {
public:
  static constexpr const char* kDemoRiffConfigName = "__DEMO_RIFF__";
  static constexpr const char* kDemoRiffDisplayName =
      "Pre-recorded Demo Riff (Clean Guitar)";

  explicit AudioDeviceManager(std::string devices_file = "devices.txt")
      : devices_file_(std::move(devices_file)) {}

  void AttachTransformer(AudioTransformer* transformer) {
    std::lock_guard<std::mutex> lock(mu_);
    transformer_ = transformer;
    if (transformer_) {
      SyncCacheFromTransformerLocked();
    }
  }

  static std::vector<AudioDeviceEntry> EnumerateDevices(
      int* default_input_id = nullptr, int* default_output_id = nullptr) {
    std::vector<AudioDeviceEntry> devices;
    RtAudio audio;
    // Silence benign ALSA `snd_pcm_open` warnings on unplugged HDMI audio ports
    // (`Unknown error 524`) and busy `hw:` subdevices during enumeration.
    audio.showWarnings(false);
    if (default_input_id) {
      *default_input_id = static_cast<int>(audio.getDefaultInputDevice());
    }
    if (default_output_id) {
      *default_output_id = static_cast<int>(audio.getDefaultOutputDevice());
    }
    const unsigned int count = audio.getDeviceCount();
    for (unsigned int i = 0; i < count; ++i) {
      auto info = audio.getDeviceInfo(i);
      if (!info.probed) {
        continue;
      }
      devices.push_back(
          AudioDeviceEntry{.device_index = static_cast<int>(i), .info = info});
    }
    return devices;
  }

  // Determine initial (input_id, output_id) from devices.txt, falling back
  // automatically to connected hardware devices without blocking on stdin.
  std::pair<int, int> SelectInitialDevices(bool force_demo_input) {
    int default_in = -1;
    int default_out = -1;
    const auto all_devices = EnumerateDevices(&default_in, &default_out);
    {
      std::lock_guard<std::mutex> lock(mu_);
      cached_devices_ = all_devices;
    }

    int selected_input = AudioTransformer::kDemoInputDeviceId;
    int selected_output = -1;
    bool found_saved_input = false;
    bool found_saved_output = false;

    std::ifstream file(devices_file_);
    if (file) {
      std::string saved_in_name;
      std::string saved_out_name;
      std::getline(file, saved_in_name);
      std::getline(file, saved_out_name);

      if (saved_in_name == kDemoRiffConfigName) {
        selected_input = AudioTransformer::kDemoInputDeviceId;
        found_saved_input = true;
      } else if (!saved_in_name.empty()) {
        for (const auto& d : all_devices) {
          if (d.info.inputChannels > 0 && d.info.name == saved_in_name) {
            selected_input = d.device_index;
            found_saved_input = true;
            break;
          }
        }
      }

      if (!saved_out_name.empty()) {
        for (const auto& d : all_devices) {
          if (d.info.outputChannels > 0 && d.info.name == saved_out_name) {
            selected_output = d.device_index;
            found_saved_output = true;
            break;
          }
        }
      }
    }

    if (force_demo_input) {
      selected_input = AudioTransformer::kDemoInputDeviceId;
    } else if (!found_saved_input) {
      bool picked_hw_in = false;
      for (const auto& d : all_devices) {
        if (d.device_index == default_in && d.info.inputChannels > 0) {
          selected_input = d.device_index;
          picked_hw_in = true;
          break;
        }
      }
      if (!picked_hw_in) {
        for (const auto& d : all_devices) {
          if (d.info.inputChannels > 0) {
            selected_input = d.device_index;
            picked_hw_in = true;
            break;
          }
        }
      }
      if (!picked_hw_in) {
        selected_input = AudioTransformer::kDemoInputDeviceId;
      }
    }

    if (!found_saved_output) {
      // If a full-duplex hardware input interface (such as a USB guitar audio
      // interface) was auto-selected, prefer its own output so input & output
      // share the same hardware clock on ALSA.
      if (selected_input >= 0) {
        for (const auto& d : all_devices) {
          if (d.device_index == selected_input && d.info.outputChannels > 0) {
            selected_output = d.device_index;
            break;
          }
        }
      }
      if (selected_output < 0) {
        for (const auto& d : all_devices) {
          if (d.device_index == default_out && d.info.outputChannels > 0) {
            selected_output = d.device_index;
            break;
          }
        }
      }
      if (selected_output < 0) {
        for (const auto& d : all_devices) {
          if (d.info.outputChannels > 0) {
            selected_output = d.device_index;
            break;
          }
        }
      }
    }

    if (selected_output < 0) {
      throw std::runtime_error("No audio output devices available");
    }

    std::string in_label = kDemoRiffDisplayName;
    std::string out_label = "Unknown";
    for (const auto& d : all_devices) {
      if (d.device_index == selected_input) {
        in_label = d.info.name;
      }
      if (d.device_index == selected_output) {
        out_label = d.info.name;
      }
    }
    std::cout << "Audio input : " << in_label << "\n"
              << "Audio output: " << out_label << std::endl;

    return {selected_input, selected_output};
  }

  crow::json::wvalue DescribeDevices(bool force_rescan = false) const {
    int active_in = AudioTransformer::kDemoInputDeviceId;
    int active_out = -1;
    std::uint32_t sample_rate = 44100;
    std::vector<AudioDeviceEntry> all_devices;

    {
      std::lock_guard<std::mutex> lock(mu_);
      if (transformer_) {
        active_in = transformer_->input_device_id();
        active_out = transformer_->output_device_id();
        sample_rate = transformer_->sample_rate();
        SyncCacheFromTransformerLocked();
      }
      all_devices = cached_devices_;
    }

    if (force_rescan || all_devices.empty()) {
      auto fresh = EnumerateDevices();
      std::lock_guard<std::mutex> lock(mu_);
      // On Linux ALSA, opening a `hw:X,Y` stream holds its capture/playback
      // subdevices exclusively (`EBUSY`), causing a live probe to report 0
      // channels or `probed = false` for the active device. Merge cached
      // capabilities for active open devices so they never vanish on Rescan.
      for (const auto& prev : cached_devices_) {
        const bool is_active =
            (prev.device_index == active_in || prev.device_index == active_out);
        if (!is_active) {
          continue;
        }
        bool found = false;
        for (auto& cur : fresh) {
          if (cur.device_index == prev.device_index) {
            if (cur.info.inputChannels == 0 && prev.info.inputChannels > 0) {
              cur.info.inputChannels = prev.info.inputChannels;
            }
            if (cur.info.outputChannels == 0 && prev.info.outputChannels > 0) {
              cur.info.outputChannels = prev.info.outputChannels;
            }
            found = true;
            break;
          }
        }
        if (!found) {
          fresh.push_back(prev);
        }
      }
      std::sort(fresh.begin(), fresh.end(),
                [](const AudioDeviceEntry& a, const AudioDeviceEntry& b) {
                  return a.device_index < b.device_index;
                });
      cached_devices_ = fresh;
      all_devices = std::move(fresh);
    }

    std::vector<crow::json::wvalue> inputs;
    {
      crow::json::wvalue demo_entry;
      demo_entry["id"] = AudioTransformer::kDemoInputDeviceId;
      demo_entry["name"] = kDemoRiffDisplayName;
      inputs.push_back(std::move(demo_entry));
    }

    std::vector<crow::json::wvalue> outputs;
    for (const auto& d : all_devices) {
      if (d.info.inputChannels > 0) {
        crow::json::wvalue entry;
        entry["id"] = d.device_index;
        entry["name"] = d.info.name;
        inputs.push_back(std::move(entry));
      }
      if (d.info.outputChannels > 0) {
        crow::json::wvalue entry;
        entry["id"] = d.device_index;
        entry["name"] = d.info.name;
        outputs.push_back(std::move(entry));
      }
    }

    crow::json::wvalue response;
    response["selected_input"] = active_in;
    response["selected_output"] = active_out;
    response["sample_rate"] = sample_rate;
    response["inputs"] = std::move(inputs);
    response["outputs"] = std::move(outputs);
    return response;
  }

  bool SelectDevices(int input_id, int output_id, std::string* error_message) {
    AudioTransformer* transformer = nullptr;
    {
      std::lock_guard<std::mutex> lock(mu_);
      transformer = transformer_;
    }
    if (!transformer) {
      if (error_message) {
        *error_message = "Audio engine not initialized";
      }
      return false;
    }

    if (!transformer->Reconfigure(input_id, output_id, error_message)) {
      return false;
    }

    std::vector<AudioDeviceEntry> all_devices;
    {
      std::lock_guard<std::mutex> lock(mu_);
      SyncCacheFromTransformerLocked();
      all_devices = cached_devices_;
    }

    std::string in_name = (input_id == AudioTransformer::kDemoInputDeviceId)
                              ? kDemoRiffConfigName
                              : "";
    std::string out_name;
    for (const auto& d : all_devices) {
      if (d.device_index == input_id && d.info.inputChannels > 0) {
        in_name = d.info.name;
      }
      if (d.device_index == output_id && d.info.outputChannels > 0) {
        out_name = d.info.name;
      }
    }

    if (!in_name.empty() && !out_name.empty()) {
      std::lock_guard<std::mutex> lock(mu_);
      std::ofstream out_file(devices_file_);
      if (out_file) {
        out_file << in_name << "\n" << out_name;
      }
    }
    return true;
  }

private:
  void SyncCacheFromTransformerLocked() const {
    if (!transformer_) {
      return;
    }
    const auto snapshot = transformer_->known_devices();
    if (snapshot.empty()) {
      return;
    }
    cached_devices_.clear();
    cached_devices_.reserve(snapshot.size());
    for (const auto& entry : snapshot) {
      cached_devices_.push_back(
          AudioDeviceEntry{entry.device_index, entry.info});
    }
  }

  std::string devices_file_;
  mutable std::mutex mu_;
  mutable std::vector<AudioDeviceEntry> cached_devices_;
  AudioTransformer* transformer_ = nullptr;
};

class StaticFileHandler {
public:
  StaticFileHandler(const std::string& directory)
      : directory_(directory), cache_(std::make_shared<Cache>()) {}

  crow::response operator()(const std::string& filename) const {
    if (!IsSafeFilename(filename)) {
      return crow::response(400);
    }

    {
      std::lock_guard<std::mutex> lock(cache_->mu);
      const auto it = cache_->files.find(filename);
      if (it != cache_->files.end()) {
        crow::response res(it->second.body);
        res.set_header("Content-Type", it->second.content_type);
        res.set_header("Cache-Control", "no-cache");
        return res;
      }
    }

    const auto file_path = directory_ + "/" + filename;
    std::ifstream file_stream(file_path, std::ios::binary | std::ios::ate);
    if (!file_stream) {
      return crow::response(404);
    }

    const std::streamsize size = file_stream.tellg();
    file_stream.seekg(0, std::ios::beg);
    std::string response_body;
    if (size > 0) {
      response_body.resize(static_cast<std::size_t>(size));
      if (!file_stream.read(&response_body[0], size)) {
        return crow::response(500);
      }
    }

    const std::string content_type = ContentTypeFor(filename);
    {
      std::lock_guard<std::mutex> lock(cache_->mu);
      cache_->files.emplace(filename, CachedFile{response_body, content_type});
    }

    crow::response res(std::move(response_body));
    res.set_header("Content-Type", content_type);
    res.set_header("Cache-Control", "no-cache");
    return res;
  }

private:
  struct CachedFile {
    std::string body;
    std::string content_type;
  };

  struct Cache {
    std::mutex mu;
    std::unordered_map<std::string, CachedFile> files;
  };

  static bool IsSafeFilename(const std::string& filename) {
    return !filename.empty() &&
           filename.find("..") == std::string::npos &&
           filename.find('/') == std::string::npos &&
           filename.find('\\') == std::string::npos &&
           filename.find('%') == std::string::npos;
  }

  static std::string ContentTypeFor(const std::string& filename) {
    const auto dot = filename.rfind('.');
    if (dot == std::string::npos) {
      return "application/octet-stream";
    }
    const std::string ext = filename.substr(dot);
    if (ext == ".html") {
      return "text/html; charset=utf-8";
    }
    if (ext == ".css") {
      return "text/css; charset=utf-8";
    }
    if (ext == ".js" || ext == ".jsx") {
      return "application/javascript; charset=utf-8";
    }
    if (ext == ".json") {
      return "application/json; charset=utf-8";
    }
    return "application/octet-stream";
  }

  std::string directory_;
  std::shared_ptr<Cache> cache_;
};

class AvailablePedalHandler {
public:
  crow::response operator()() const {
    const auto available = PedalRegistry::GetInstance().GetAvailablePedals();

    std::vector<crow::json::wvalue> items;
    items.reserve(available.size());
    for (const auto& entry : available) {
      crow::json::wvalue item;
      item["name"] = entry.name;
      item["category"] = entry.category;
      items.push_back(std::move(item));
    }

    crow::json::wvalue response;
    response = std::move(items);
    return crow::response(response);
  }
};

class ActivePedalHandler {
public:
  ActivePedalHandler(const PedalBoard* pedal_board)
      : pedal_board_(pedal_board) {}

  crow::response operator()() const {
    std::vector<crow::json::wvalue> active_pedals;
    auto pedals = pedal_board_->GetPedals();
    active_pedals.reserve(pedals.size());
    for (const auto& pedal : pedals) {
      active_pedals.push_back(SerializePedalInfo(pedal));
    }

    crow::json::wvalue response;
    response["pedals"] = std::move(active_pedals);
    return response;
  }

private:
  const PedalBoard* pedal_board_;
};

class UpdatesHandler {
public:
  void RegisterConnection(crow::websocket::connection* connection) {
    std::lock_guard<std::mutex> lock(mu_);
    connections_.insert(connection);
  }

  void RemoveConnection(crow::websocket::connection* connection) {
    std::lock_guard<std::mutex> lock(mu_);
    connections_.erase(connection);
  }

  void OnUpdate() {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto* connection : connections_) {
      try {
        connection->send_text("ping");
      } catch (...) {
      }
    }
  }

private:
  std::mutex mu_;
  std::unordered_set<crow::websocket::connection*> connections_;
};

class RemovePedalHandler {
public:
  RemovePedalHandler(PedalBoard* pedal_board, UpdatesHandler* updates)
      : pedal_board_(pedal_board), updates_(updates) {}

  crow::response operator()(int pedal_index) const {
    if (!pedal_board_->RemovePedal(pedal_index)) {
      return crow::response(404);
    }
    updates_->OnUpdate();
    return crow::response(200);
  }

private:
  mutable PedalBoard* pedal_board_;
  mutable UpdatesHandler* updates_;
};

class AdjustKnobHandler {
public:
  AdjustKnobHandler(PedalBoard* pedal_board, UpdatesHandler* updates)
      : pedal_board_(pedal_board), updates_(updates) {}

  crow::response operator()(const crow::request& request,
                            int pedal_index) const {
    auto* name_param = request.url_params.get("name");
    auto* value_param = request.url_params.get("value");

    if (!name_param || !value_param) {
      return crow::response(400);
    }

    double parsed_value = 0.0;
    try {
      const std::string value_str(value_param);
      std::size_t parsed_len = 0;
      parsed_value = std::stod(value_str, &parsed_len);
      if (parsed_len != value_str.size() || !std::isfinite(parsed_value)) {
        return crow::response(400);
      }
    } catch (const std::exception&) {
      return crow::response(400);
    }

    PedalKnob knob;
    knob.name = name_param;
    knob.value = parsed_value;
    if (!pedal_board_->AdjustKnob(pedal_index, knob)) {
      return crow::response(404);
    }
    updates_->OnUpdate();
    return crow::response(200);
  }

private:
  mutable PedalBoard* pedal_board_;
  mutable UpdatesHandler* updates_;
};

class PushButtonHandler {
public:
  PushButtonHandler(PedalBoard* pedal_board, UpdatesHandler* updates)
      : pedal_board_(pedal_board), updates_(updates) {}

  crow::response operator()(int pedal_index) const {
    if (!pedal_board_->Push(pedal_index)) {
      return crow::response(404);
    }
    updates_->OnUpdate();
    return crow::response(200);
  }

private:
  mutable PedalBoard* pedal_board_;
  mutable UpdatesHandler* updates_;
};

class AddPedalHandler {
public:
  AddPedalHandler(PedalBoard* pedal_board, UpdatesHandler* updates)
      : pedal_board_(pedal_board), updates_(updates) {}

  crow::response operator()(const std::string& pedal_name) const {
    auto pedal_factory =
        PedalRegistry::GetInstance().GetPedalFactoryOrNull(pedal_name);
    if (!pedal_factory) {
      return crow::response(404);
    }

    pedal_board_->AddPedal((*pedal_factory)());
    updates_->OnUpdate();
    return crow::response(200);
  }

private:
  mutable PedalBoard* pedal_board_;
  mutable UpdatesHandler* updates_;
};

class TemperatureHandler {
public:
  crow::response operator()() const {
    int temp_celcius;
    // Try to read the file where the raspberry PI stores the core temp. If
    // opening that file fails we probably aren't on a pi and thus don't have a
    // uniform way to read core temp, so return a random number from 50-59 so we
    // can still test the UI.
    std::ifstream temp_file_stream("/sys/class/thermal/thermal_zone0/temp");
    if (temp_file_stream) {
      double milli_degrees;
      temp_file_stream >> milli_degrees;
      temp_celcius = static_cast<int>(milli_degrees / 1000.0);
    } else {
      thread_local std::mt19937 rng{std::random_device{}()};
      std::uniform_int_distribution<int> dist(50, 59);
      temp_celcius = dist(rng);
    }

    crow::json::wvalue response;
    response["temp"] = temp_celcius;
    return response;
  }
};

class NetworkInfoHandler {
public:
  explicit NetworkInfoHandler(int port) : port_(port) {}

  crow::response operator()() const {
    const std::string mdns_host = ResolveMdnsHostname();
    const std::string ip = ResolveLanIpv4();
    const std::string port_suffix =
        (port_ == 80) ? "" : (":" + std::to_string(port_));

    crow::json::wvalue response;
    response["hostname"] = mdns_host;
    response["ip"] = ip;
    response["url"] = "http://" + ip + port_suffix;
    response["mdnsUrl"] = "http://" + mdns_host + port_suffix;
    return response;
  }

private:
  static std::string ResolveMdnsHostname() {
    char host_buf[256] = {};
    if (gethostname(host_buf, sizeof(host_buf) - 1) != 0 ||
        host_buf[0] == '\0') {
      return "localhost";
    }
    std::string host(host_buf);
    static const std::string kLocalSuffix = ".local";
    if (host.size() >= kLocalSuffix.size() &&
        host.compare(host.size() - kLocalSuffix.size(), kLocalSuffix.size(),
                     kLocalSuffix) == 0) {
      return host;
    }
    const auto dot = host.find('.');
    if (dot != std::string::npos) {
      host = host.substr(0, dot);
    }
    if (host.empty() || host == "localhost") {
      return "localhost";
    }
    return host + ".local";
  }

  static bool IsPreferredInterfaceName(const char* name) {
    if (!name) {
      return false;
    }
    return std::strncmp(name, "wlan", 4) == 0 ||
           std::strncmp(name, "eth", 3) == 0 ||
           std::strncmp(name, "en", 2) == 0;
  }

  static std::string ResolveLanIpv4() {
    struct ifaddrs* raw_ifaddrs = nullptr;
    if (getifaddrs(&raw_ifaddrs) != 0 || !raw_ifaddrs) {
      return "127.0.0.1";
    }
    std::unique_ptr<struct ifaddrs, decltype(&freeifaddrs)> guard(
        raw_ifaddrs, &freeifaddrs);

    std::string fallback_non_link_local;
    std::string fallback_any;

    for (struct ifaddrs* ifa = raw_ifaddrs; ifa != nullptr;
         ifa = ifa->ifa_next) {
      if (!ifa->ifa_addr) {
        continue;
      }
      if ((ifa->ifa_flags & IFF_UP) == 0 ||
          (ifa->ifa_flags & IFF_LOOPBACK) != 0) {
        continue;
      }
      if (ifa->ifa_addr->sa_family != AF_INET) {
        continue;
      }

      char ip_buf[INET_ADDRSTRLEN] = {};
      const auto* sin =
          reinterpret_cast<const struct sockaddr_in*>(ifa->ifa_addr);
      if (!inet_ntop(AF_INET, &sin->sin_addr, ip_buf, sizeof(ip_buf))) {
        continue;
      }

      const std::string ip(ip_buf);
      if (ip.empty()) {
        continue;
      }
      const bool is_link_local = (ip.rfind("169.254.", 0) == 0);
      if (!is_link_local && IsPreferredInterfaceName(ifa->ifa_name)) {
        return ip;
      }
      if (!is_link_local && fallback_non_link_local.empty()) {
        fallback_non_link_local = ip;
      } else if (fallback_any.empty()) {
        fallback_any = ip;
      }
    }

    if (!fallback_non_link_local.empty()) {
      return fallback_non_link_local;
    }
    if (!fallback_any.empty()) {
      return fallback_any;
    }
    return "127.0.0.1";
  }

  int port_;
};

class GetDevicesHandler {
public:
  explicit GetDevicesHandler(const AudioDeviceManager* device_manager)
      : device_manager_(device_manager) {}

  crow::response operator()(const crow::request& request) const {
    const bool force_rescan = (request.url_params.get("rescan") != nullptr);
    return crow::response(device_manager_->DescribeDevices(force_rescan));
  }

private:
  const AudioDeviceManager* device_manager_;
};

class SelectDevicesHandler {
public:
  SelectDevicesHandler(AudioDeviceManager* device_manager,
                       UpdatesHandler* updates)
      : device_manager_(device_manager), updates_(updates) {}

  crow::response operator()(const crow::request& request) const {
    auto* input_param = request.url_params.get("input");
    auto* output_param = request.url_params.get("output");
    if (!input_param || !output_param) {
      return crow::response(400, "Missing 'input' or 'output' parameter");
    }

    int input_id = 0;
    int output_id = 0;
    try {
      const std::string in_str(input_param);
      const std::string out_str(output_param);
      std::size_t in_len = 0;
      std::size_t out_len = 0;
      input_id = std::stoi(in_str, &in_len);
      output_id = std::stoi(out_str, &out_len);
      if (in_len != in_str.size() || out_len != out_str.size()) {
        return crow::response(400, "Invalid device ID");
      }
    } catch (const std::exception&) {
      return crow::response(400, "Invalid device ID");
    }

    std::string error_message;
    if (!device_manager_->SelectDevices(input_id, output_id, &error_message)) {
      return crow::response(
          400, error_message.empty() ? "Failed to switch audio devices"
                                     : error_message);
    }

    updates_->OnUpdate();
    return crow::response(200);
  }

private:
  mutable AudioDeviceManager* device_manager_;
  mutable UpdatesHandler* updates_;
};

// Streams binary float32 audio signal frames over `/ws/signal` only to clients
// that have explicitly sent `{"action":"subscribe"}`. Sleeps with zero CPU or
// audio-tap overhead whenever there are zero active subscribers.
class SignalStreamHandler {
public:
  explicit SignalStreamHandler(int broadcast_hz = 45)
      : broadcast_hz_(std::max(1, broadcast_hz)) {}

  ~SignalStreamHandler() { Stop(); }

  void Start(SignalTapBuffer<8192>* tap) {
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (worker_.joinable()) {
        return;
      }
      tap_ = tap;
      stopping_ = false;
      UpdateSubscriberCountLocked();
    }
    worker_ = std::thread(&SignalStreamHandler::RunLoop, this);
  }

  void Stop() {
    {
      std::lock_guard<std::mutex> lock(mu_);
      stopping_ = true;
      subscribed_.clear();
      UpdateSubscriberCountLocked();
    }
    cv_.notify_all();
    if (worker_.joinable()) {
      worker_.join();
    }
  }

  void OnOpen(crow::websocket::connection* conn) {
    std::lock_guard<std::mutex> lock(mu_);
    connected_.insert(conn);
  }

  void OnClose(crow::websocket::connection* conn) {
    std::lock_guard<std::mutex> lock(mu_);
    connected_.erase(conn);
    if (subscribed_.erase(conn) > 0) {
      UpdateSubscriberCountLocked();
    }
  }

  void OnMessage(crow::websocket::connection* conn,
                 const std::string& data,
                 bool is_binary) {
    if (is_binary) {
      return;
    }
    const auto msg = crow::json::load(data);
    if (!msg || !msg.has("action") ||
        msg["action"].t() != crow::json::type::String) {
      return;
    }
    const std::string action = msg["action"].s();

    std::lock_guard<std::mutex> lock(mu_);
    if (connected_.find(conn) == connected_.end()) {
      return;
    }
    if (action == "subscribe") {
      if (subscribed_.insert(conn).second) {
        UpdateSubscriberCountLocked();
        cv_.notify_one();
      }
    } else if (action == "unsubscribe") {
      if (subscribed_.erase(conn) > 0) {
        UpdateSubscriberCountLocked();
      }
    }
  }

private:
  void UpdateSubscriberCountLocked() {
    if (tap_) {
      tap_->SetSubscriberCount(static_cast<int>(subscribed_.size()));
    }
  }

  void RunLoop() {
    std::vector<SignalType> samples;
    samples.reserve(SignalTapBuffer<8192>::kCapacity);
    std::string payload;
    payload.reserve(SignalTapBuffer<8192>::kCapacity * sizeof(SignalType));

    const auto tick_interval =
        std::chrono::milliseconds(1000 / broadcast_hz_);
    bool was_idle = true;

    while (true) {
      {
        std::unique_lock<std::mutex> lock(mu_);
        if (subscribed_.empty() && !stopping_) {
          was_idle = true;
          cv_.wait(lock, [this]() {
            return stopping_ || !subscribed_.empty();
          });
        }
        if (stopping_) {
          break;
        }
        if (was_idle) {
          if (tap_) {
            tap_->DiscardPending();
          }
          was_idle = false;
        }
      }

      {
        std::unique_lock<std::mutex> lock(mu_);
        if (cv_.wait_for(lock, tick_interval,
                         [this]() { return stopping_; })) {
          break;
        }
        if (subscribed_.empty() || !tap_) {
          continue;
        }

        tap_->Drain(&samples);
        if (samples.empty()) {
          continue;
        }

        payload.assign(reinterpret_cast<const char*>(samples.data()),
                       samples.size() * sizeof(SignalType));
        for (auto* conn : subscribed_) {
          try {
            conn->send_binary(payload);
          } catch (...) {
          }
        }
      }
    }
  }

  int broadcast_hz_;
  std::mutex mu_;
  std::condition_variable cv_;
  SignalTapBuffer<8192>* tap_ = nullptr;
  std::unordered_set<crow::websocket::connection*> connected_;
  std::unordered_set<crow::websocket::connection*> subscribed_;
  bool stopping_ = false;
  std::thread worker_;
};

#endif /* HANDLERS_H */
