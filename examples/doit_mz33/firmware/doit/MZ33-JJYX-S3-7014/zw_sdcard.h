#pragma once
#ifdef __cplusplus
extern "C" {
#endif

#include "config.h"
#include "esp_err.h"
#include "driver/sdmmc_host.h"

#define ZW_SDCARD_MOUNTPOINT "/sdcard"
#define ZW_SDCARD_MAX_OPEN_FILES 10
#define ZW_SDCARD_ALLOCATE_UNIT_SIZE 0

void zw_sdcard_usb_msc_enable();
void zw_sdcard_usb_msc_disable();

esp_err_t zw_sdcard_init();
void zw_sdcard_deinit();

#ifdef __cplusplus
}
#endif
