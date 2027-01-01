#ifndef OPENAI_LIVE_CJSON_H
#define OPENAI_LIVE_CJSON_H

#include "cJSON.h"
#include "live.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Optional single-parse receive path. A non-NULL handler replaces on_event
 * for this message and receives the session's configured context. The tree,
 * type, and raw bytes are borrowed for the callback only. Do not modify,
 * retain, or free them. The same state and reentry rules apply as in live.h. */
typedef void (*live_cjson_event_fn)(void *context, const char *type,
                                    const char *json, size_t length,
                                    const cJSON *root);
live_result_t live_session_receive_cjson(live_session_t *session,
                                         const char *json, size_t length,
                                         live_cjson_event_fn handler);

#ifdef __cplusplus
}
#endif
#endif
