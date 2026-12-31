#include "live_url.h"
#include <cassert>

int main() {
    assert(LiveEndpoint("https://api.openai.com/v1", false) == "https://api.openai.com/v1/live/sessions");
    assert(LiveEndpoint("https://api.openai.com/v1/", false) == "https://api.openai.com/v1/live/sessions");
    assert(LiveEndpoint("https://voice.example.com:8443/gateway/v1//", false) ==
           "https://voice.example.com:8443/gateway/v1/live/sessions");
    assert(LiveEndpoint("https://voice.example.com", true) == "https://voice.example.com/live/connections");

    for (auto base : {"", "http://example.com", "https://", "https:///v1", "https://:443",
                      "https://user@example.com", "https://example.com?x", "https://example.com/#x",
                      "https://example.com\\x", "https://example.com/\r\n", "https://example.com/ v1"}) {
        assert(LiveEndpoint(base, false).empty());
    }
}
