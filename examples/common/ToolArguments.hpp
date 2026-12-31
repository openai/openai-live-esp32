#pragma once
#include "cJSON.h"
#include <cmath>
#include <cstddef>
#include <cstring>

namespace live_example::tool_args {
// These tools accept flat objects only. Reject nesting before cJSON recurses
// on the device's small worker stack, including malformed model arguments.
inline cJSON *parse_arguments(const char *text) {
  if (!text)
    return nullptr;
  unsigned depth = 0;
  bool quoted = false, escaped = false;
  std::size_t length = 0;
  for (; text[length]; ++length) {
    if (length == 512)
      return nullptr;
    const char c = text[length];
    if (quoted) {
      if (escaped)
        escaped = false;
      else if (c == '\\')
        escaped = true;
      else if (c == '"')
        quoted = false;
    } else if (c == '"') {
      quoted = true;
    } else if (c == '[' || (c == '{' && ++depth > 1)) {
      return nullptr;
    } else if (c == '}') {
      if (!depth)
        return nullptr;
      --depth;
    }
  }
  return cJSON_ParseWithOpts(text, nullptr, true);
}

inline bool integer(const cJSON *obj, const char *name, int lo, int hi,
                    int &value) {
  const auto *item = cJSON_GetObjectItemCaseSensitive(obj, name);
  if (!cJSON_IsNumber(item) || !std::isfinite(item->valuedouble) ||
      item->valuedouble < lo || item->valuedouble > hi ||
      std::floor(item->valuedouble) != item->valuedouble)
    return false;
  value = int(item->valuedouble);
  return true;
}

inline bool keys(const cJSON *obj, const char *const *names, unsigned count) {
  if (!cJSON_IsObject(obj) || cJSON_GetArraySize(obj) != int(count))
    return false;
  for (unsigned i = 0; i < count; ++i) {
    unsigned matches = 0;
    for (auto *item = obj->child; item; item = item->next)
      if (item->string && !std::strcmp(item->string, names[i]))
        ++matches;
    if (matches != 1)
      return false;
  }
  return true;
}
} // namespace live_example::tool_args
