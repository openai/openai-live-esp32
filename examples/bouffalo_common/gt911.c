// SPDX-License-Identifier: Apache-2.0
#include "gt911.h"

#include <stdio.h>
#include <string.h>

#include "bflb_i2c.h"
#include "board_gpio_overlay.h"
#include "live_bouffalo.h"

#define GT911_PRODUCT_ID 0x8140
#define GT911_RESOLUTION 0x8146
#define GT911_POINT_STATUS 0x814e
#define GT911_FIRST_POINT 0x814f

static struct bflb_device_s *i2c;
static uint16_t address;
static lv_point_t point;
static uint16_t touch_width, touch_height;
static bool pressed;

static int read_register(uint16_t reg, uint8_t *data, uint16_t length) {
  uint8_t subaddr[] = {reg >> 8, reg & 0xff};
  struct bflb_i2c_msg_s messages[] = {
      {.addr = address, .flags = I2C_M_NOSTOP,
       .length = sizeof(subaddr), .buffer = subaddr},
      {.addr = address, .flags = I2C_M_READ, .length = length, .buffer = data},
  };
  return bflb_i2c_transfer(i2c, messages, 2);
}

static void read_touch(lv_indev_t *input, lv_indev_data_t *data) {
  if (live_bouffalo_try_lock_codec_bus()) {
    uint8_t status = 0;
    if (read_register(GT911_POINT_STATUS, &status, 1) < 0) {
      pressed = false;
    } else if (status & 0x80) {
      uint8_t xy[5];
      pressed = (status & 0x0f) &&
                read_register(GT911_FIRST_POINT, xy, sizeof(xy)) == 0;
      if (pressed) {
        lv_display_t *display = lv_indev_get_display(input);
        uint16_t x = xy[1] | (xy[2] << 8);
        uint16_t y = xy[3] | (xy[4] << 8);
        if (x < touch_width && y < touch_height) {
          point.x =
              x * lv_display_get_horizontal_resolution(display) / touch_width;
          point.y =
              y * lv_display_get_vertical_resolution(display) / touch_height;
        } else {
          pressed = false;
        }
      }
      uint8_t ack[] = {GT911_POINT_STATUS >> 8, GT911_POINT_STATUS & 0xff, 0};
      struct bflb_i2c_msg_s clear = {
          .addr = address, .length = sizeof(ack), .buffer = ack};
      bflb_i2c_transfer(i2c, &clear, 1);
    }
    live_bouffalo_unlock_codec_bus();
  }
  data->point = point;
  data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

bool live_gt911_init(lv_display_t *display) {
  i2c = bflb_device_get_by_name("i2c0");
  if (!i2c || !live_bouffalo_try_lock_codec_bus())
    return false;
  board_i2c0_gpio_init();
  bflb_i2c_init(i2c, 200000);
  const uint8_t addresses[] = {0x5d, 0x14};
  bool found = false;
  for (size_t index = 0; index < sizeof(addresses); ++index) {
    uint8_t id[4];
    address = addresses[index];
    if (read_register(GT911_PRODUCT_ID, id, sizeof(id)) == 0 &&
        memcmp(id, "911", 3) == 0) {
      found = true;
      break;
    }
  }
  touch_width = lv_display_get_horizontal_resolution(display);
  touch_height = lv_display_get_vertical_resolution(display);
  uint8_t resolution[4];
  if (found &&
      read_register(GT911_RESOLUTION, resolution, sizeof(resolution)) == 0) {
    uint16_t width = resolution[0] | (resolution[1] << 8);
    uint16_t height = resolution[2] | (resolution[3] << 8);
    if (width && height) {
      touch_width = width;
      touch_height = height;
    }
  }
  live_bouffalo_unlock_codec_bus();
  if (!found) {
    printf("Live: GT911 touch unavailable\r\n");
    return false;
  }

  lv_indev_t *input = lv_indev_create();
  if (!input)
    return false;
  lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
  lv_indev_set_display(input, display);
  lv_indev_set_read_cb(input, read_touch);
  printf("Live: GT911 touch ready at 0x%02x (%ux%u)\r\n",
         address, touch_width, touch_height);
  return true;
}
