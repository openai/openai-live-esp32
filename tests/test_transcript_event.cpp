#include "transcript.hpp"
#include "transcript_event.hpp"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <string>

static std::string console;

void capture_log(const char *tag, const char *format, ...) {
  assert(!strcmp(tag, "LiveVoice"));
  char line[256];
  va_list args;
  va_start(args, format);
  const int length = vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  assert(length >= 0 && size_t(length) < sizeof(line));
  console += line;
  console += '\n';
}

int main(int argc, char **argv) {
  assert(argc == 2);
  const bool log_text = !strcmp(argv[1], "text");
  assert(log_text || !strcmp(argv[1], "metadata"));
  live_transcript_t captions{};
  auto publish = [&](live_speaker_t speaker, const char *text, uint32_t start,
                     uint32_t end) {
    live_captions::append(captions, speaker, text, start, end);
  };
  auto receive = [&](const char *type, const char *json) {
    cJSON *root = cJSON_ParseWithLength(json, strlen(json));
    live_captions::receive_delta("LiveVoice", type, root, publish);
    cJSON_Delete(root);
  };

  // Distinct sentinels catch a leak from either speaker. Count decoded UTF-8
  // bytes, not JSON escape characters or Unicode code points.
  receive("session.input_transcript.delta",
          R"({"delta":"user-100%","start_ms":12,"end_ms":34})");
  receive("session.output_transcript.delta", R"({"delta":"answer-\u732b"})");
  receive("session.input_transcript.delta", R"({"delta":42})");
  receive("session.output_transcript.delta", "invalid");
  assert(captions.count == 2);
  assert(captions.blocks[0].speaker == LIVE_SPEAKER_USER);
  assert(!strcmp(captions.blocks[0].text, "user-100%"));
  assert(captions.blocks[0].start_ms == 12 && captions.blocks[0].end_ms == 34);
  assert(captions.blocks[1].speaker == LIVE_SPEAKER_ASSISTANT);
  assert(!strcmp(captions.blocks[1].text, "answer-猫"));

  if (log_text)
    assert(console == "session.input_transcript.delta: user-100%\n"
                      "session.output_transcript.delta: answer-猫\n");
  else
    assert(console == "session.input_transcript.delta: 9 bytes\n"
                      "session.output_transcript.delta: 10 bytes\n");
}
