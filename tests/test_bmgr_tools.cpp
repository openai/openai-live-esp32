#include "ToolPolicy.hpp"
#include "client_tools.hpp"
#include <cassert>
#include <string>

using board::parse_request;
using board::Tool;

static void check_tools(board::Capabilities caps) {
  const auto schema = board::tool_schema(caps);
  std::string wire;
  assert(live_tools::configure(schema.c_str(), false, wire));
  assert(live_tools::declared(wire, "get_board_info"));
  assert(live_tools::declared(wire, "set_volume"));
  assert(live_tools::declared(wire, "set_lights") == caps.light);
  assert(live_tools::declared(wire, "vibrate") == caps.motor);
  auto *tools = cJSON_Parse(wire.c_str());
  assert(cJSON_GetArraySize(tools) == 2 + caps.light + caps.motor);
  for (auto *item = tools->child; item; item = item->next) {
    auto *params = cJSON_GetObjectItemCaseSensitive(item, "parameters");
    auto *props = cJSON_GetObjectItemCaseSensitive(params, "properties");
    auto *required = cJSON_GetObjectItemCaseSensitive(params, "required");
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "strict")));
    assert(cJSON_IsFalse(
        cJSON_GetObjectItemCaseSensitive(params, "additionalProperties")));
    assert(cJSON_IsObject(props) && cJSON_IsArray(required));
    assert(cJSON_GetArraySize(props) == cJSON_GetArraySize(required));
    for (auto *key = required->child; key; key = key->next) {
      assert(cJSON_IsString(key));
      assert(cJSON_GetObjectItemCaseSensitive(props, key->valuestring));
    }
  }
  cJSON_Delete(tools);

  assert(parse_request(caps, "get_board_info", " { } ").tool == Tool::Info);
  auto v = parse_request(caps, "set_volume", R"({"percent":0})");
  assert(v.tool == Tool::Volume && v.percent == 0);
  v = parse_request(caps, "set_volume", R"({"percent":100})");
  assert(v.tool == Tool::Volume && v.percent == 100);
  auto l =
      parse_request(caps, "set_lights",
                    R"({"blue":255,"green":12,"red":0,"duration_ms":100})");
  assert(l.tool == (caps.light ? Tool::Light : Tool::Invalid));
  if (caps.light)
    assert(l.red == 0 && l.green == 12 && l.blue == 255 &&
           l.duration_ms == 100);
  auto m = parse_request(caps, "vibrate", R"({"duration_ms":10})");
  assert(m.tool == (caps.motor ? Tool::Vibrate : Tool::Invalid));
  if (caps.motor)
    assert(m.duration_ms == 10);
}

int main() {
  for (bool light : {false, true})
    for (bool motor : {false, true})
      check_tools({light, motor});

  constexpr board::Capabilities all{true, true};
  const auto light =
      parse_request(all, "set_lights",
                    R"({"red":255,"green":0,"blue":5,"duration_ms":5000})");
  assert(light.tool == Tool::Light && light.duration_ms == 5000);
  const auto motor = parse_request(all, "vibrate", R"({"duration_ms":500})");
  assert(motor.tool == Tool::Vibrate && motor.duration_ms == 500);

  assert(parse_request(all, nullptr, "{}").tool == Tool::Invalid);
  assert(parse_request(all, "unknown", "{}").tool == Tool::Invalid);
  assert(parse_request(all, "get_board_info", nullptr).tool == Tool::Invalid);
  for (auto *json : {"", "{", "[]", "null", "{} junk", R"({"extra":1})"})
    assert(parse_request(all, "get_board_info", json).tool == Tool::Invalid);
  std::string padded(live_tools::MAX_ARGUMENTS - 2, ' ');
  padded += "{}";
  assert(parse_request(all, "get_board_info", padded.c_str()).tool ==
         Tool::Info);
  padded += ' ';
  assert(parse_request(all, "get_board_info", padded.c_str()).tool ==
         Tool::Invalid);

  for (auto *json :
       {"{}", R"({"percent":-1})", R"({"percent":101})", R"({"percent":1.5})",
        R"({"percent":1e999})", R"({"percent":"30"})", R"({"percent":false})",
        R"({"percent":[]})", R"({"percent":{}})", R"({"Percent":50})",
        R"({"percent\u0000x":50})", R"({"percent":20,"percent":10})",
        R"({"percent":10,"x":1})"})
    assert(parse_request(all, "set_volume", json).tool == Tool::Invalid);
  for (auto *json : {R"({"duration_ms":9})", R"({"duration_ms":501})",
                     R"({"duration_ms":10,"strength":1})"})
    assert(parse_request(all, "vibrate", json).tool == Tool::Invalid);
  for (auto *json : {R"({"red":1,"green":2,"blue":3})",
                     R"({"red":1,"green":2,"red":3,"duration_ms":100})",
                     R"({"red":-1,"green":2,"blue":3,"duration_ms":100})",
                     R"({"red":1,"green":256,"blue":3,"duration_ms":100})",
                     R"({"red":1,"green":2,"blue":3.1,"duration_ms":100})",
                     R"({"red":1,"green":2,"blue":3,"duration_ms":99})",
                     R"({"red":1,"green":2,"blue":3,"duration_ms":5001})"})
    assert(parse_request(all, "set_lights", json).tool == Tool::Invalid);
}
