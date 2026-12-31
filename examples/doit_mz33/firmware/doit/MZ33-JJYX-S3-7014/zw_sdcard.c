#include "zw_sdcard.h"
#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "esp_err.h"
#include "esp_vfs_fat.h"
#include "freertos/idf_additions.h"
#include "freertos/projdefs.h"
#include "hal/gpio_types.h"
#include "lvgl.h" // 添加LVGL头文件
#include "portmacro.h"
#include "sd_protocol_types.h"
#include "sdmmc_cmd.h"
#include "vfs_fat_internal.h"
#include <stdbool.h>
#include <dirent.h>
#include <sys/stat.h>
#include "cl_ui.h"
// #include "application.h"
// #include "settings.h"

#include "tinyusb_msc.h"
#include "tinyusb_default_config.h"
#include "tinyusb.h"

#define TAG "zw_sdcard"
sdmmc_card_t *card;
static QueueHandle_t xQueue;
static void (*sd_detect_callback)(bool inserted);

// 添加LVGL文件系统驱动结构体
static lv_fs_drv_t fs_drv;

static void *fs_open(lv_fs_drv_t *drv, const char *path, lv_fs_mode_t mode) {
  (void)drv; // 未使用参数

  // 根据LVGL模式设置文件访问模式
  const char *modes;
  if (mode == LV_FS_MODE_WR) {
    modes = "wb";
  } else if (mode == LV_FS_MODE_RD) {
    modes = "rb";
  } else if (mode == LV_FS_MODE_WR || mode == LV_FS_MODE_RD) {
    modes = "rb+";
  } else {
    return NULL;
  }
  // 添加SD卡挂载点前缀
  char full_path[512];
  snprintf(full_path, sizeof(full_path), "%s%s", ZW_SDCARD_MOUNTPOINT, path);

  FILE *fp = fopen(full_path, modes);
  if (fp == NULL)
    return NULL;
  return fp;
}

static lv_fs_res_t fs_close(lv_fs_drv_t *drv, void *file_p) {
  (void)drv; // 未使用参数
  fclose(file_p);
  return LV_FS_RES_OK;
}

static lv_fs_res_t fs_read(lv_fs_drv_t *drv, void *file_p, void *buf,
                           uint32_t btr, uint32_t *br) {
  (void)drv; // 未使用参数
  *br = fread(buf, 1, btr, file_p);
  return LV_FS_RES_OK;
}

static lv_fs_res_t fs_seek(lv_fs_drv_t *drv, void *file_p, uint32_t pos,
                           lv_fs_whence_t whence) {
  (void)drv; // 未使用参数

  int w;
  switch (whence) {
  case LV_FS_SEEK_SET:
    w = SEEK_SET;
    break;
  case LV_FS_SEEK_CUR:
    w = SEEK_CUR;
    break;
  case LV_FS_SEEK_END:
    w = SEEK_END;
    break;
  default:
    return LV_FS_RES_INV_PARAM;
  }

  fseek(file_p, pos, w);
  return LV_FS_RES_OK;
}

static lv_fs_res_t fs_tell(lv_fs_drv_t *drv, void *file_p, uint32_t *pos_p) {
  (void)drv; // 未使用参数
  *pos_p = ftell(file_p);
  return LV_FS_RES_OK;
}



static lv_fs_res_t fs_write(lv_fs_drv_t *drv, void *file_p, const void *buf,
                            uint32_t btw, uint32_t *bw) {
  (void)drv;
  if (bw == NULL) return LV_FS_RES_INV_PARAM;
  *bw = fwrite(buf, 1, btw, file_p);
  if (*bw == btw)
    return LV_FS_RES_OK;
  return LV_FS_RES_FS_ERR;
}

static void *fs_dir_open(lv_fs_drv_t *drv, const char *path) {
  (void)drv;
  char full_path[512];
  snprintf(full_path, sizeof(full_path), "%s%s", ZW_SDCARD_MOUNTPOINT, path);
  DIR *d = opendir(full_path);
  return (void *)d;
}

static lv_fs_res_t fs_dir_read(lv_fs_drv_t *drv, void *rddir_p, char *fn,
                               uint32_t fn_len) {
  (void)drv;
  if (rddir_p == NULL || fn == NULL) return LV_FS_RES_INV_PARAM;
  DIR *d = (DIR *)rddir_p;
  struct dirent *entry;
  while ((entry = readdir(d)) != NULL) {
    const char *name = entry->d_name;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;

    /* 如果类型可用且是目录，前面加 '/' 标识目录（LVGL 约定） */
    bool is_dir = false;
#ifdef DT_DIR
    if (entry->d_type == DT_DIR) {
      is_dir = true;
    } else if (entry->d_type == DT_UNKNOWN) {
      /* d_type 未知时再使用 stat 判断 */
      char tmp_path[512];
      snprintf(tmp_path, sizeof(tmp_path), "%s/%s", ZW_SDCARD_MOUNTPOINT, name);
      struct stat st;
      if (stat(tmp_path, &st) == 0) {
        if (S_ISDIR(st.st_mode)) is_dir = true;
      }
    }
#else
    {
      char tmp_path[512];
      snprintf(tmp_path, sizeof(tmp_path), "%s/%s", ZW_SDCARD_MOUNTPOINT, name);
      struct stat st;
      if (stat(tmp_path, &st) == 0) {
        if (S_ISDIR(st.st_mode)) is_dir = true;
      }
    }
#endif

    if (is_dir) {
      /* 确保输出以 '/' 开头，后跟目录名 */
      if (snprintf(fn, fn_len, "/%s", name) >= (int)fn_len) {
        return LV_FS_RES_INV_PARAM;
      }
    } else {
      if (snprintf(fn, fn_len, "%s", name) >= (int)fn_len) {
        return LV_FS_RES_INV_PARAM;
      }
    }
    return LV_FS_RES_OK;
  }
  return LV_FS_RES_NOT_EX; /* 没有更多条目 */
}

static lv_fs_res_t fs_dir_close(lv_fs_drv_t *drv, void *rddir_p) {
  (void)drv;
  if (rddir_p == NULL) return LV_FS_RES_INV_PARAM;
  closedir((DIR *)rddir_p);
  return LV_FS_RES_OK;
}

// LVGL文件系统回调函数实现
static void fs_init(void) {
  lv_fs_drv_init(&fs_drv);
  fs_drv.letter = 'P'; // 使用'S'作为SD卡的驱动器字母
  fs_drv.open_cb = fs_open;
  fs_drv.close_cb = fs_close;
  fs_drv.read_cb = fs_read;
  fs_drv.write_cb = fs_write;
  fs_drv.seek_cb = fs_seek;
  fs_drv.tell_cb = fs_tell;
  /* 目录操作回调 */
  fs_drv.dir_open_cb = fs_dir_open;
  fs_drv.dir_read_cb = fs_dir_read;
  fs_drv.dir_close_cb = fs_dir_close;
  lv_fs_drv_register(&fs_drv);
}

static esp_err_t zw_sdcard_mount() {
  esp_err_t ret;

  esp_vfs_fat_sdmmc_mount_config_t mount_config = {
      .format_if_mount_failed = false,
      .max_files = ZW_SDCARD_MAX_OPEN_FILES,
      .allocation_unit_size = ZW_SDCARD_ALLOCATE_UNIT_SIZE,
  };

  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  host.slot = SDMMC_HOST_SLOT_0;
  host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;

  sdmmc_slot_config_t slot_config = SDMMC_SLOT_CONFIG_DEFAULT();
  slot_config.width = 4;
  slot_config.clk = SD_CLK;
  slot_config.cmd = SD_CMD;
  slot_config.d0 = SD_D0;
  slot_config.d1 = SD_D1;
  slot_config.d2 = SD_D2;
  slot_config.d3 = SD_D3;

  slot_config.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

  ESP_LOGI(TAG, "Mounting filesystem");
  ret = esp_vfs_fat_sdmmc_mount(ZW_SDCARD_MOUNTPOINT, &host, &slot_config,
                                &mount_config, &card);

  if (ret != ESP_OK) {
    if (ret == ESP_FAIL) {
      ESP_LOGE(TAG, "Failed to mount filesystem. "
                    "If you want the card to be formatted, set the "
                    "CONFIG_EXAMPLE_FORMAT_IF_MOUNT_FAILED menuconfig option.");
    } else {
      ESP_LOGE(TAG,
               "Failed to initialize the card (%s). "
               "Make sure SD card lines have pull-up resistors in place.",
               esp_err_to_name(ret));
    }
    return ret;
  }
  ESP_LOGI(TAG, "Filesystem mounted");

  // Card has been initialized, print its properties
  sdmmc_card_print_info(stdout, card);

  // 注册到LVGL文件系统
  fs_init();

 // 初始化 TinyUSB
  // const tinyusb_config_t tusb_cfg = TINYUSB_DEFAULT_CONFIG();
  // ESP_ERROR_CHECK(tinyusb_driver_install(&tusb_cfg));

  // 2) 绑定 SD 卡为 MSC 存储（v2.x 新 API）
  // tinyusb_msc_storage_handle_t storage_hdl;
  // const tinyusb_msc_storage_config_t msc_cfg = {
  //     .medium.card = card,     // 关键：把 sdmmc_card_t* 塞到 union 里
  //     // 这里没有 .base_path / .lun / .read_only 等老字段了
  // };
  // ESP_ERROR_CHECK(tinyusb_msc_new_storage_sdmmc(&msc_cfg, &storage_hdl));

	// int debug_on = xz_setting_get_int("debug",0);
  // if (debug_on == 0)
  // {
  //   zw_sdcard_usb_msc_enable();
  //   ESP_LOGI(TAG, "USB MSC initialized. Connect to PC.");
  // } else if (debug_on == 3) {

  // } else {
  //   xz_setting_set_int("debug", 0);
  // }

  return ret;
}

void zw_sdcard_usb_msc_enable() {
  // 初始化 TinyUSB
  const tinyusb_config_t tusb_cfg = TINYUSB_DEFAULT_CONFIG();
  ESP_ERROR_CHECK(tinyusb_driver_install(&tusb_cfg));

  // 2) 绑定 SD 卡为 MSC 存储（v2.x 新 API）
  tinyusb_msc_storage_handle_t storage_hdl;
  const tinyusb_msc_storage_config_t msc_cfg = {
      .medium.card = card,     // 关键：把 sdmmc_card_t* 塞到 union 里
      // 这里没有 .base_path / .lun / .read_only 等老字段了
  };
  ESP_ERROR_CHECK(tinyusb_msc_new_storage_sdmmc(&msc_cfg, &storage_hdl));
}

void zw_sdcard_usb_msc_disable() {
  tinyusb_driver_uninstall();
}

static esp_err_t zw_sdcard_unmount() {
  return esp_vfs_fat_sdcard_unmount(ZW_SDCARD_MOUNTPOINT, card);
}

esp_err_t zw_sdcard_init() {

  esp_err_t ret = zw_sdcard_mount();
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "sdcard mount failed.");
    return ret;
  }
  return ret;
}

void zw_sdcard_deinit() {
  zw_sdcard_unmount();
  ESP_LOGI(TAG, "Card unmounted");
}
