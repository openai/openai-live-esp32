#pragma once
#ifdef __cplusplus
extern "C" {
#endif

#include "config.h"
#include "esp_err.h"

#define ZW_SPIFFS_MOUNTPOINT "/storage"
#define ZW_SPIFFS_PARTITION_LABEL "storage"
#define ZW_SPIFFS_MAX_OPEN_FILES 10

esp_err_t zw_spiffs_init(void);
void zw_spiffs_deinit(void);

#ifdef __cplusplus
}
#endif
