#include "mz_mmap_assets.h"

#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_partition.h"
#include "spi_flash_mmap.h"

#define TAG "mz_mmap_assets"

#define MZ_MMAP_ASSETS_MAGIC 0x4d5a4150UL
#define MZ_MMAP_ASSETS_VERSION 1U
#define MZ_MMAP_ASSETS_PATH_MAX 64U

typedef enum {
    MZ_MMAP_ASSET_TYPE_UNKNOWN = 0,
    MZ_MMAP_ASSET_TYPE_GIF = 1,
    MZ_MMAP_ASSET_TYPE_VPG = 2,
    MZ_MMAP_ASSET_TYPE_JPG = 3,
} mz_mmap_asset_type_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved;
    uint32_t file_count;
    uint32_t table_size;
    uint32_t payload_size;
} mz_mmap_assets_header_t;

typedef struct __attribute__((packed)) {
    char path[MZ_MMAP_ASSETS_PATH_MAX];
    uint32_t offset;
    uint32_t size;
    uint16_t type;
    uint16_t reserved;
} mz_mmap_assets_file_t;

typedef struct {
    const mz_mmap_assets_file_t *file;
    const uint8_t *data;
    lv_image_dsc_t image;
} mz_mmap_asset_runtime_t;

static const esp_partition_t *s_partition;
static esp_partition_mmap_handle_t s_mmap_handle;
static const uint8_t *s_mmap_root;
static const mz_mmap_assets_header_t *s_header;
static const mz_mmap_assets_file_t *s_files;
static mz_mmap_asset_runtime_t *s_runtime;
static bool s_ready;

static void mz_mmap_assets_reset_state(void)
{
    s_partition = NULL;
    s_mmap_handle = 0;
    s_mmap_root = NULL;
    s_header = NULL;
    s_files = NULL;
    s_runtime = NULL;
    s_ready = false;
}

static uint32_t mz_mmap_assets_free_bytes(void)
{
    int free_pages = spi_flash_mmap_get_free_pages(SPI_FLASH_MMAP_DATA);
    if(free_pages <= 0) {
        return 0;
    }

    return (uint32_t)free_pages * 64U * 1024U;
}

static bool mz_mmap_assets_is_supported_type(uint16_t type)
{
    return type == MZ_MMAP_ASSET_TYPE_GIF ||
           type == MZ_MMAP_ASSET_TYPE_VPG ||
           type == MZ_MMAP_ASSET_TYPE_JPG;
}

static bool mz_mmap_assets_validate_name(const char *name)
{
    if(name == NULL || name[0] == '\0') {
        return false;
    }

    for(size_t i = 0; name[i] != '\0'; ++i) {
        unsigned char c = (unsigned char)name[i];
        if(!(isalnum(c) || c == '_' || c == '-' || c == '/' || c == '.')) {
            return false;
        }
    }

    return true;
}

static bool mz_mmap_assets_validate_file(const mz_mmap_assets_file_t *file,
                                         uint32_t payload_limit)
{
    size_t path_len;

    if(file == NULL) {
        return false;
    }

    path_len = strnlen(file->path, sizeof(file->path));
    if(path_len == 0 || path_len >= sizeof(file->path)) {
        ESP_LOGE(TAG, "invalid asset path entry");
        return false;
    }

    if(!mz_mmap_assets_validate_name(file->path)) {
        ESP_LOGE(TAG, "unsupported asset path: %s", file->path);
        return false;
    }

    if(file->offset > payload_limit || file->size > payload_limit ||
       file->offset + file->size > payload_limit) {
        ESP_LOGE(TAG, "asset out of payload range: %s", file->path);
        return false;
    }

    if(!mz_mmap_assets_is_supported_type(file->type)) {
        ESP_LOGE(TAG, "unsupported asset type: %s (%u)", file->path, (unsigned)file->type);
        return false;
    }

    return true;
}

static const mz_mmap_asset_runtime_t * mz_mmap_assets_find(const char *name)
{
    uint32_t i;

    if(!s_ready || name == NULL) {
        return NULL;
    }

    for(i = 0; i < s_header->file_count; ++i) {
        if(strcmp(s_files[i].path, name) == 0) {
            return &s_runtime[i];
        }
    }

    return NULL;
}

esp_err_t mz_mmap_assets_init(void)
{
    esp_err_t err;
    uint32_t required_size;
    uint32_t i;
    uint32_t free_bytes;
    const uint8_t *payload_root;

    if(s_ready) {
        return ESP_OK;
    }

    mz_mmap_assets_deinit();

    s_partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                           ESP_PARTITION_SUBTYPE_ANY,
                                           MZ_MMAP_ASSETS_PARTITION_LABEL);
    if(s_partition == NULL) {
        ESP_LOGE(TAG, "partition not found: %s", MZ_MMAP_ASSETS_PARTITION_LABEL);
        return ESP_ERR_NOT_FOUND;
    }

    free_bytes = mz_mmap_assets_free_bytes();
    if(free_bytes < s_partition->size) {
        ESP_LOGE(TAG, "mmap free bytes=%lu partition=%lu",
                 (unsigned long)free_bytes,
                 (unsigned long)s_partition->size);
        return ESP_ERR_NO_MEM;
    }

    err = esp_partition_mmap(s_partition,
                             0,
                             s_partition->size,
                             ESP_PARTITION_MMAP_DATA,
                             (const void **)&s_mmap_root,
                             &s_mmap_handle);
    if(err != ESP_OK) {
        ESP_LOGE(TAG, "esp_partition_mmap failed: %s", esp_err_to_name(err));
        mz_mmap_assets_deinit();
        return err;
    }

    s_header = (const mz_mmap_assets_header_t *)s_mmap_root;
    if(s_header->magic != MZ_MMAP_ASSETS_MAGIC) {
        ESP_LOGE(TAG, "invalid assets magic: 0x%08lx", (unsigned long)s_header->magic);
        mz_mmap_assets_deinit();
        return ESP_ERR_INVALID_RESPONSE;
    }

    if(s_header->version != MZ_MMAP_ASSETS_VERSION) {
        ESP_LOGE(TAG, "unsupported assets version: %u", (unsigned)s_header->version);
        mz_mmap_assets_deinit();
        return ESP_ERR_NOT_SUPPORTED;
    }

    required_size = (uint32_t)sizeof(mz_mmap_assets_header_t) + s_header->table_size + s_header->payload_size;
    if(required_size > s_partition->size || s_header->table_size != s_header->file_count * sizeof(mz_mmap_assets_file_t)) {
        ESP_LOGE(TAG, "invalid assets layout count=%lu table=%lu payload=%lu required=%lu",
                 (unsigned long)s_header->file_count,
                 (unsigned long)s_header->table_size,
                 (unsigned long)s_header->payload_size,
                 (unsigned long)required_size);
        mz_mmap_assets_deinit();
        return ESP_ERR_INVALID_SIZE;
    }

    s_files = (const mz_mmap_assets_file_t *)(s_mmap_root + sizeof(mz_mmap_assets_header_t));
    payload_root = s_mmap_root + sizeof(mz_mmap_assets_header_t) + s_header->table_size;
    s_runtime = (mz_mmap_asset_runtime_t *)calloc(s_header->file_count, sizeof(mz_mmap_asset_runtime_t));
    if(s_runtime == NULL) {
        ESP_LOGE(TAG, "alloc runtime asset table failed");
        mz_mmap_assets_deinit();
        return ESP_ERR_NO_MEM;
    }

    for(i = 0; i < s_header->file_count; ++i) {
        const mz_mmap_assets_file_t *file = &s_files[i];
        if(!mz_mmap_assets_validate_file(file, s_header->payload_size)) {
            mz_mmap_assets_deinit();
            return ESP_ERR_INVALID_STATE;
        }

        s_runtime[i].file = file;
        s_runtime[i].data = payload_root + file->offset;
        s_runtime[i].image.header.magic = LV_IMAGE_HEADER_MAGIC;
        s_runtime[i].image.header.flags = 0;
        s_runtime[i].image.header.cf = LV_COLOR_FORMAT_RAW;
        s_runtime[i].image.header.w = 1;
        s_runtime[i].image.header.h = 1;
        s_runtime[i].image.header.stride = 0;
        s_runtime[i].image.data_size = file->size;
        s_runtime[i].image.data = s_runtime[i].data;
    }

    s_ready = true;
    ESP_LOGI(TAG, "mapped %lu assets from %s (%lu bytes payload)",
             (unsigned long)s_header->file_count,
             MZ_MMAP_ASSETS_PARTITION_LABEL,
             (unsigned long)s_header->payload_size);
    return ESP_OK;
}

void mz_mmap_assets_deinit(void)
{
    if(s_runtime != NULL) {
        free(s_runtime);
        s_runtime = NULL;
    }

    if(s_mmap_handle != 0) {
        esp_partition_munmap(s_mmap_handle);
    }

    mz_mmap_assets_reset_state();
}

bool mz_mmap_assets_is_ready(void)
{
    return s_ready;
}

bool mz_mmap_assets_get_data(const char *name, const void **data, size_t *size)
{
    const mz_mmap_asset_runtime_t *asset = mz_mmap_assets_find(name);

    if(asset == NULL) {
        ESP_LOGW(TAG, "asset not found: %s", name ? name : "<null>");
        return false;
    }

    if(data != NULL) {
        *data = asset->data;
    }
    if(size != NULL) {
        *size = asset->file->size;
    }
    return true;
}

const lv_image_dsc_t * mz_mmap_assets_get_image(const char *name)
{
    const mz_mmap_asset_runtime_t *asset = mz_mmap_assets_find(name);

    if(asset == NULL) {
        ESP_LOGW(TAG, "image asset not found: %s", name ? name : "<null>");
        return NULL;
    }

    return &asset->image;
}
