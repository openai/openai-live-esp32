#ifndef MZ_MMAP_ASSETS_H
#define MZ_MMAP_ASSETS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MZ_MMAP_ASSETS_PARTITION_LABEL "doit_assets"

esp_err_t mz_mmap_assets_init(void);
void mz_mmap_assets_deinit(void);
bool mz_mmap_assets_is_ready(void);

bool mz_mmap_assets_get_data(const char *name, const void **data, size_t *size);
const lv_image_dsc_t * mz_mmap_assets_get_image(const char *name);

#ifdef __cplusplus
}
#endif

#endif
