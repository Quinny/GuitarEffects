#ifndef HANDLERS_H
#define HANDLERS_H

#include "crow.h"
#include "pedal_registry.h"
#include "pedals/all_pedals.h"
#include "web/pedal_board.h"
#include "web/serializers.h"

#include <cmath>
#include <fstream>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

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
    const auto pedal_names =
        PedalRegistry::GetInstance().GetRegisteredPedalNames();

    crow::json::wvalue response;
    response = pedal_names;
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

#endif /* HANDLERS_H */
