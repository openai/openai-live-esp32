#pragma once
#include "../../common/ToolArguments.hpp"
#include <cstring>
#include <string>

namespace board {
struct Capabilities {
  bool light;
  bool motor;
};

enum class Tool { Invalid, Info, Volume, Light, Vibrate };

struct Request {
  Tool tool;
  int percent;
  int red;
  int green;
  int blue;
  int duration_ms;
};

inline std::string tool_schema(Capabilities caps) {
  std::string json = R"([
    {"type":"function","name":"get_board_info","strict":true,
     "description":"Read the board name and available controls.",
     "parameters":{"type":"object","properties":{},"required":[],
                   "additionalProperties":false}},
    {"type":"function","name":"set_volume","strict":true,
     "description":"Set speaker volume as a percentage.",
     "parameters":{"type":"object","properties":{
       "percent":{"type":"integer","minimum":0,"maximum":100}},
       "required":["percent"],"additionalProperties":false}})";
  if (caps.light)
    json += R"(,
    {"type":"function","name":"set_lights","strict":true,
     "description":"Set the board lights to an RGB color for a limited time.",
     "parameters":{"type":"object","properties":{
       "red":{"type":"integer","minimum":0,"maximum":255},
       "green":{"type":"integer","minimum":0,"maximum":255},
       "blue":{"type":"integer","minimum":0,"maximum":255},
       "duration_ms":{"type":"integer","minimum":100,"maximum":5000}},
       "required":["red","green","blue","duration_ms"],
       "additionalProperties":false}})";
  if (caps.motor)
    json += R"(,
    {"type":"function","name":"vibrate","strict":true,
     "description":"Trigger a short vibration for the requested duration.",
     "parameters":{"type":"object","properties":{
       "duration_ms":{"type":"integer","minimum":10,"maximum":500}},
       "required":["duration_ms"],"additionalProperties":false}})";
  json += ']';
  return json;
}

inline Request parse_request(Capabilities caps, const char *name,
                             const char *arguments) {
  using live_example::tool_args::integer;
  using live_example::tool_args::keys;
  constexpr const char *volume[] = {"percent"};
  constexpr const char *light[] = {"red", "green", "blue", "duration_ms"};
  constexpr const char *motor[] = {"duration_ms"};
  if (!name)
    return {};
  auto *args = live_example::tool_args::parse_arguments(arguments);
  // cJSON exposes NUL-terminated keys, so reject escaped NUL suffixes.
  if (!args || std::strstr(arguments, "\\u0000")) {
    cJSON_Delete(args);
    return {};
  }
  Request r{};
  if (!std::strcmp(name, "get_board_info") && keys(args, nullptr, 0))
    r.tool = Tool::Info;
  else if (!std::strcmp(name, "set_volume") && keys(args, volume, 1) &&
           integer(args, "percent", 0, 100, r.percent))
    r.tool = Tool::Volume;
  else if (caps.light && !std::strcmp(name, "set_lights") &&
           keys(args, light, 4) && integer(args, "red", 0, 255, r.red) &&
           integer(args, "green", 0, 255, r.green) &&
           integer(args, "blue", 0, 255, r.blue) &&
           integer(args, "duration_ms", 100, 5000, r.duration_ms))
    r.tool = Tool::Light;
  else if (caps.motor && !std::strcmp(name, "vibrate") &&
           keys(args, motor, 1) &&
           integer(args, "duration_ms", 10, 500, r.duration_ms))
    r.tool = Tool::Vibrate;
  cJSON_Delete(args);
  return r.tool == Tool::Invalid ? Request{} : r;
}
} // namespace board
