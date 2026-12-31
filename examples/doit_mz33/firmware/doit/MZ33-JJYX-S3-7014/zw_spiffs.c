#include "zw_spiffs.h"
#include "esp_log.h"
#include "esp_spiffs.h"
#include "lvgl.h"
#include <dirent.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define TAG "zw_spiffs"

static lv_fs_drv_t s_spiffs_fs_drv;
static bool s_spiffs_mounted = false;
static bool s_lvgl_fs_registered = false;

typedef struct {
  DIR *dir;
  char path[512];
} zw_spiffs_dir_t;

static const char *zw_spiffs_mode_to_stdio(lv_fs_mode_t mode) {
  if (mode == LV_FS_MODE_WR) {
    return "wb";
  }
  if (mode == LV_FS_MODE_RD) {
    return "rb";
  }
  if ((mode & LV_FS_MODE_WR) && (mode & LV_FS_MODE_RD)) {
    return "rb+";
  }
  return NULL;
}

static bool zw_spiffs_build_path(const char *path, char *out, size_t out_len) {
  int written = snprintf(out, out_len, "%s%s", ZW_SPIFFS_MOUNTPOINT, path);
  return written >= 0 && (size_t)written < out_len;
}

static void *zw_spiffs_open(lv_fs_drv_t *drv, const char *path,
                            lv_fs_mode_t mode) {
  (void)drv;

  const char *modes = zw_spiffs_mode_to_stdio(mode);
  if (modes == NULL) {
    return NULL;
  }

  char full_path[512];
  if (!zw_spiffs_build_path(path, full_path, sizeof(full_path))) {
    return NULL;
  }

  return fopen(full_path, modes);
}

static lv_fs_res_t zw_spiffs_close(lv_fs_drv_t *drv, void *file_p) {
  (void)drv;
  fclose((FILE *)file_p);
  return LV_FS_RES_OK;
}

static lv_fs_res_t zw_spiffs_read(lv_fs_drv_t *drv, void *file_p, void *buf,
                                  uint32_t btr, uint32_t *br) {
  (void)drv;
  if (br == NULL) {
    return LV_FS_RES_INV_PARAM;
  }

  *br = fread(buf, 1, btr, (FILE *)file_p);
  return LV_FS_RES_OK;
}

static lv_fs_res_t zw_spiffs_write(lv_fs_drv_t *drv, void *file_p,
                                   const void *buf, uint32_t btw,
                                   uint32_t *bw) {
  (void)drv;
  if (bw == NULL) {
    return LV_FS_RES_INV_PARAM;
  }

  *bw = fwrite(buf, 1, btw, (FILE *)file_p);
  return (*bw == btw) ? LV_FS_RES_OK : LV_FS_RES_FS_ERR;
}

static lv_fs_res_t zw_spiffs_seek(lv_fs_drv_t *drv, void *file_p, uint32_t pos,
                                  lv_fs_whence_t whence) {
  int stdio_whence;

  (void)drv;
  switch (whence) {
  case LV_FS_SEEK_SET:
    stdio_whence = SEEK_SET;
    break;
  case LV_FS_SEEK_CUR:
    stdio_whence = SEEK_CUR;
    break;
  case LV_FS_SEEK_END:
    stdio_whence = SEEK_END;
    break;
  default:
    return LV_FS_RES_INV_PARAM;
  }

  return fseek((FILE *)file_p, (long)pos, stdio_whence) == 0 ? LV_FS_RES_OK
                                                             : LV_FS_RES_FS_ERR;
}

static lv_fs_res_t zw_spiffs_tell(lv_fs_drv_t *drv, void *file_p,
                                  uint32_t *pos_p) {
  long pos;

  (void)drv;
  if (pos_p == NULL) {
    return LV_FS_RES_INV_PARAM;
  }

  pos = ftell((FILE *)file_p);
  if (pos < 0) {
    return LV_FS_RES_FS_ERR;
  }

  *pos_p = (uint32_t)pos;
  return LV_FS_RES_OK;
}

static void *zw_spiffs_dir_open(lv_fs_drv_t *drv, const char *path) {
  zw_spiffs_dir_t *dir_ctx;

  (void)drv;
  dir_ctx = calloc(1, sizeof(zw_spiffs_dir_t));
  if (dir_ctx == NULL) {
    return NULL;
  }

  if (!zw_spiffs_build_path(path, dir_ctx->path, sizeof(dir_ctx->path))) {
    free(dir_ctx);
    return NULL;
  }

  dir_ctx->dir = opendir(dir_ctx->path);
  if (dir_ctx->dir == NULL) {
    free(dir_ctx);
    return NULL;
  }

  return dir_ctx;
}

static lv_fs_res_t zw_spiffs_dir_read(lv_fs_drv_t *drv, void *rddir_p, char *fn,
                                      uint32_t fn_len) {
  (void)drv;
  if (rddir_p == NULL || fn == NULL) {
    return LV_FS_RES_INV_PARAM;
  }

  zw_spiffs_dir_t *dir_ctx = (zw_spiffs_dir_t *)rddir_p;
  struct dirent *entry;
  while ((entry = readdir(dir_ctx->dir)) != NULL) {
    const char *name = entry->d_name;
    bool is_dir = false;

    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
      continue;
    }

#ifdef DT_DIR
    if (entry->d_type == DT_DIR) {
      is_dir = true;
    } else if (entry->d_type == DT_UNKNOWN) {
      char full_path[512];
      struct stat st;
      if (snprintf(full_path, sizeof(full_path), "%s/%s", dir_ctx->path, name) <
              (int)sizeof(full_path) &&
          stat(full_path, &st) == 0) {
        is_dir = S_ISDIR(st.st_mode);
      }
    }
#else
    {
      char full_path[512];
      struct stat st;
      if (snprintf(full_path, sizeof(full_path), "%s/%s", dir_ctx->path, name) <
              (int)sizeof(full_path) &&
          stat(full_path, &st) == 0) {
        is_dir = S_ISDIR(st.st_mode);
      }
    }
#endif

    if (is_dir) {
      if (snprintf(fn, fn_len, "/%s", name) >= (int)fn_len) {
        return LV_FS_RES_INV_PARAM;
      }
    } else if (snprintf(fn, fn_len, "%s", name) >= (int)fn_len) {
      return LV_FS_RES_INV_PARAM;
    }

    return LV_FS_RES_OK;
  }

  return LV_FS_RES_NOT_EX;
}

static lv_fs_res_t zw_spiffs_dir_close(lv_fs_drv_t *drv, void *rddir_p) {
  zw_spiffs_dir_t *dir_ctx;

  (void)drv;
  if (rddir_p == NULL) {
    return LV_FS_RES_INV_PARAM;
  }

  dir_ctx = (zw_spiffs_dir_t *)rddir_p;
  closedir(dir_ctx->dir);
  free(dir_ctx);
  return LV_FS_RES_OK;
}

static void zw_spiffs_register_lvgl_fs(void) {
  if (s_lvgl_fs_registered) {
    return;
  }

  lv_fs_drv_init(&s_spiffs_fs_drv);
  s_spiffs_fs_drv.letter = 'P';
  s_spiffs_fs_drv.open_cb = zw_spiffs_open;
  s_spiffs_fs_drv.close_cb = zw_spiffs_close;
  s_spiffs_fs_drv.read_cb = zw_spiffs_read;
  s_spiffs_fs_drv.write_cb = zw_spiffs_write;
  s_spiffs_fs_drv.seek_cb = zw_spiffs_seek;
  s_spiffs_fs_drv.tell_cb = zw_spiffs_tell;
  s_spiffs_fs_drv.dir_open_cb = zw_spiffs_dir_open;
  s_spiffs_fs_drv.dir_read_cb = zw_spiffs_dir_read;
  s_spiffs_fs_drv.dir_close_cb = zw_spiffs_dir_close;
  lv_fs_drv_register(&s_spiffs_fs_drv);
  s_lvgl_fs_registered = true;
}

esp_err_t zw_spiffs_init(void) {
  esp_err_t ret;
  esp_vfs_spiffs_conf_t conf = {
      .base_path = ZW_SPIFFS_MOUNTPOINT,
      .partition_label = ZW_SPIFFS_PARTITION_LABEL,
      .max_files = ZW_SPIFFS_MAX_OPEN_FILES,
      .format_if_mount_failed = true,
  };

  if (s_spiffs_mounted) {
    return ESP_OK;
  }

  ESP_LOGI(TAG, "Mounting SPIFFS partition '%s' at %s",
           ZW_SPIFFS_PARTITION_LABEL, ZW_SPIFFS_MOUNTPOINT);
  ret = esp_vfs_spiffs_register(&conf);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Failed to mount SPIFFS partition '%s': %s",
             ZW_SPIFFS_PARTITION_LABEL, esp_err_to_name(ret));
    return ret;
  }

  zw_spiffs_register_lvgl_fs();
  s_spiffs_mounted = true;
  return ESP_OK;
}

void zw_spiffs_deinit(void) {
  if (!s_spiffs_mounted) {
    return;
  }

  esp_vfs_spiffs_unregister(ZW_SPIFFS_PARTITION_LABEL);
  s_spiffs_mounted = false;
  ESP_LOGI(TAG, "SPIFFS unmounted");
}
