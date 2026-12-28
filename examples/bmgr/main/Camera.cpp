#include "Camera.hpp"
#include "sdkconfig.h"

#if CONFIG_ESP_BOARD_DEV_CAMERA_SUPPORT
#include "CameraPixels.hpp"
#include "Display.hpp"
#include "dev_camera.h"
#include "esp_board_manager.h"
#include "esp_board_manager_defs.h"
#include "esp_heap_caps.h"
#include "esp_jpeg_enc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_video_ioctl.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <new>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

namespace board {
namespace {
constexpr char TAG[] = "BmgrCamera";
constexpr auto name = ESP_BOARD_DEVICE_NAME_CAMERA;
constexpr size_t rgb_size = 320 * 240 * 3;
std::atomic<bool> busy{false};

uint8_t *allocate(size_t bytes) {
  return static_cast<uint8_t *>(
      heap_caps_aligned_alloc(16, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
}

// The video driver owns the mapped buffers. Always stop before closing the
// descriptor and dropping BMGR's references to power, clock and SCCB.
struct Stream {
  int fd = -1;
  int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
  bool running = false;
  uint8_t *data[2]{};
  size_t sizes[2]{};

  esp_err_t read(uint8_t *rgb, int64_t deadline) {
    using camera::Format;
    v4l2_format fmt{};
    fmt.type = type;
    if (ioctl(fd, VIDIOC_G_FMT, &fmt))
      return ESP_FAIL;
    const auto &p = fmt.fmt.pix;
    ESP_LOGI(TAG, "Source %ux%u format=%08x stride=%u", unsigned(p.width),
             unsigned(p.height), unsigned(p.pixelformat),
             unsigned(p.bytesperline));
    Format format;
    switch (p.pixelformat) {
    case V4L2_PIX_FMT_RGB565:
      format = Format::RGB565LE;
      break;
    case V4L2_PIX_FMT_RGB565X:
      format = Format::RGB565BE;
      break;
    case V4L2_PIX_FMT_YUYV:
      format = Format::YUYV;
      break;
    case V4L2_PIX_FMT_UYVY:
      format = Format::UYVY;
      break;
    default:
      return ESP_ERR_NOT_SUPPORTED;
    }
    v4l2_requestbuffers req{};
    req.type = type;
    req.memory = V4L2_MEMORY_MMAP;
    req.count = 2;
    if (ioctl(fd, VIDIOC_REQBUFS, &req) || req.count != 2)
      return ESP_ERR_NO_MEM;
    v4l2_buffer buf{};
    for (unsigned i = 0; i < req.count; ++i) {
      buf = {};
      buf.type = type;
      buf.memory = req.memory;
      buf.index = i;
      if (ioctl(fd, VIDIOC_QUERYBUF, &buf))
        return ESP_FAIL;
      sizes[i] = buf.length;
      data[i] = static_cast<uint8_t *>(mmap(nullptr, buf.length,
                                            PROT_READ | PROT_WRITE, MAP_SHARED,
                                            fd, buf.m.offset));
      if (!data[i] || ioctl(fd, VIDIOC_QBUF, &buf))
        return ESP_FAIL;
    }
    if (ioctl(fd, VIDIOC_STREAMON, &type))
      return ESP_FAIL;
    running = true;
    // Give automatic exposure a few frames. Never block indefinitely on an
    // unplugged sensor. Reserve time for STREAMOFF and JPEG compression.
    for (int n = 0; n < 8; ++n) {
      const auto left = deadline - esp_timer_get_time();
      if (left < 2000)
        return ESP_ERR_TIMEOUT;
      timeval wait{};
      wait.tv_usec = std::min<int64_t>(left, 650000);
      buf = {};
      buf.type = type;
      buf.memory = req.memory;
      if (ioctl(fd, VIDIOC_S_DQBUF_TIMEOUT, &wait) ||
          ioctl(fd, VIDIOC_DQBUF, &buf))
        return ESP_ERR_TIMEOUT;
      if (buf.index >= req.count)
        return ESP_ERR_INVALID_RESPONSE;
      const bool valid = (buf.flags & V4L2_BUF_FLAG_DONE) &&
                         !(buf.flags & V4L2_BUF_FLAG_ERROR) && buf.bytesused &&
                         buf.bytesused <= sizes[buf.index];
      const bool take = valid && (n >= 3 || left < 400000);
      const bool ok =
          take && camera::scale(format, data[buf.index], buf.bytesused, p.width,
                                p.height, p.bytesperline, rgb, rgb_size);
      if (ioctl(fd, VIDIOC_QBUF, &buf))
        return ESP_FAIL;
      if (take)
        return ok ? ESP_OK : ESP_ERR_INVALID_SIZE;
    }
    return ESP_ERR_INVALID_RESPONSE;
  }

  esp_err_t capture(uint8_t *rgb, int64_t deadline) {
    auto err = esp_board_manager_init_device_by_name(name);
    if (err != ESP_OK)
      return err;
    void *raw = nullptr;
    err = esp_board_manager_get_device_handle(name, &raw);
    if (err == ESP_OK) {
      const auto *dev = static_cast<const dev_camera_handle_t *>(raw);
      if (dev && dev->dev_path)
        fd = open(dev->dev_path, O_RDWR);
      err = fd < 0 ? ESP_ERR_NOT_FOUND : read(rgb, deadline);
    }
    if (running && ioctl(fd, VIDIOC_STREAMOFF, &type))
      err = ESP_FAIL;
    for (unsigned i = 0; i < 2; ++i)
      if (data[i])
        munmap(data[i], sizes[i]);
    if (fd >= 0 && close(fd))
      err = ESP_FAIL;
    const auto released = esp_board_manager_deinit_device_by_name(name);
    return err == ESP_OK ? released : err;
  }
};

esp_err_t encode(const uint8_t *rgb, uint8_t *jpeg, size_t capacity,
                 size_t *length, int64_t deadline) {
  // Give the software encoder a full worst-case 4:2:0 workspace (including
  // Huffman codes and byte stuffing), never the SDK's small wire buffer.
  constexpr int bytes = 320 * 240 * 12 + 4096;
  auto *work = allocate(bytes);
  if (!work)
    return ESP_ERR_NO_MEM;
  esp_err_t err = ESP_ERR_INVALID_SIZE;
  jpeg_enc_config_t cfg = DEFAULT_JPEG_ENC_CONFIG();
  cfg.width = 320;
  cfg.height = 240;
  cfg.src_type = JPEG_PIXEL_FORMAT_RGB888;
  cfg.subsampling = JPEG_SUBSAMPLE_420;
  for (int quality : {70, 50, 35, 20, 10}) {
    if (esp_timer_get_time() >= deadline) {
      err = ESP_ERR_TIMEOUT;
      break;
    }
    cfg.quality = quality;
    jpeg_enc_handle_t enc = nullptr;
    if (jpeg_enc_open(&cfg, &enc) != JPEG_ERR_OK) {
      err = ESP_FAIL;
      break;
    }
    int n = 0;
    const auto result = jpeg_enc_process(enc, rgb, rgb_size, work, bytes, &n);
    jpeg_enc_close(enc);
    if (result != JPEG_ERR_OK || n < 4 || n > bytes || work[0] != 0xff ||
        work[1] != 0xd8 || work[n - 2] != 0xff || work[n - 1] != 0xd9) {
      err = ESP_FAIL;
      break;
    }
    if (size_t(n) <= capacity) {
      std::memcpy(jpeg, work, n);
      *length = n;
      err = ESP_OK;
      break;
    }
    vTaskDelay(1);
  }
  free(work);
  return err;
}

// A driver can block during sensor probing or teardown, outside the DQBUF
// timeout. The caller and worker own one reference each. Neither the caller's
// stack nor the SDK's JPEG buffer is ever passed to the worker.
struct Capture {
  const int64_t start;
  const size_t capacity;
  SemaphoreHandle_t done = xSemaphoreCreateBinary();
  std::atomic<unsigned> owners{2};
  uint8_t *rgb = nullptr;
  uint8_t *jpeg = nullptr;
  size_t length = 0;
  esp_err_t result = ESP_ERR_NO_MEM;

  void release() {
    if (owners.fetch_sub(1) == 1) {
      vSemaphoreDelete(done);
      free(rgb);
      free(jpeg);
      delete this;
      display_camera(false);
      busy = false;
    }
  }

  static void run(void *arg) {
    auto &job = *static_cast<Capture *>(arg);
    job.rgb = allocate(rgb_size);
    job.jpeg = allocate(job.capacity);
    if (job.rgb && job.jpeg) {
      const auto deadline = job.start + 2200000;
      job.result = esp_timer_get_time() >= deadline
                       ? ESP_ERR_TIMEOUT
                       : Stream{}.capture(job.rgb, deadline);
      if (job.result == ESP_OK)
        job.result = encode(job.rgb, job.jpeg, job.capacity, &job.length,
                            job.start + 2850000);
    }
    xSemaphoreGive(job.done);
    job.release();
    vTaskDelete(nullptr);
  }
};
} // namespace

bool camera_configured() {
  void *cursor = nullptr;
  const char *device = nullptr;
  while (esp_board_device_iterate_name_by_type(ESP_BOARD_DEVICE_TYPE_CAMERA,
                                               &cursor, &device) == ESP_OK)
    if (!std::strcmp(device, name))
      return true; // init_skip cameras are explicitly acquired only on request.
  return false;
}

esp_err_t capture_photo(void *, uint8_t *jpeg, size_t capacity,
                        size_t *length) {
  if (!length || !jpeg || !capacity)
    return ESP_ERR_INVALID_ARG;
  *length = 0;
  if (busy.exchange(true))
    return ESP_ERR_INVALID_STATE;
  const auto start = esp_timer_get_time();
  auto *job =
      new (std::nothrow) Capture{start, std::min<size_t>(capacity, 10 * 1024)};
  if (!job || !job->done) {
    delete job;
    busy = false;
    return ESP_ERR_NO_MEM;
  }

  // CSI and the display share DW-GDMA interrupts. Install their callbacks
  // on the same core. DVP can use either core.
#if CONFIG_ESP_BOARD_DEV_CAMERA_SUB_CSI_SUPPORT
  constexpr auto core = CONFIG_ESP_MAIN_TASK_AFFINITY;
#else
  constexpr auto core = tskNO_AFFINITY;
#endif
  display_camera(true);
  auto err = ESP_ERR_NO_MEM;
  if (xTaskCreatePinnedToCore(Capture::run, "live_frame", 12 * 1024, job, 2,
                              nullptr, core) == pdPASS) {
    const auto left = start + 2900000 - esp_timer_get_time();
    err = ESP_ERR_TIMEOUT;
    if (left > 0 &&
        xSemaphoreTake(job->done, pdMS_TO_TICKS(left / 1000)) == pdTRUE &&
        esp_timer_get_time() < start + 2900000) {
      err = job->result;
      if (err == ESP_OK) {
        std::memcpy(jpeg, job->jpeg, job->length);
        *length = job->length;
        display_photo(job->rgb);
        job->rgb = nullptr;
      }
    }
  } else {
    job->release(); // The worker never took its reference.
  }
  job->release();
  ESP_LOGI(TAG, "Photo %s jpeg=%u ms=%u", esp_err_to_name(err),
           unsigned(*length), unsigned((esp_timer_get_time() - start) / 1000));
  return err;
}

esp_err_t photo_test() {
  // Local check only. Do not submit an SDK tool result or log the image.
  constexpr size_t capacity = 10 * 1024;
  auto *jpeg = allocate(capacity);
  if (!jpeg)
    return ESP_ERR_NO_MEM;
  size_t length = 0;
  auto err = capture_photo(nullptr, jpeg, capacity, &length);
  free(jpeg);
  return err;
}
} // namespace board
#else
namespace board {
bool camera_configured() { return false; }
esp_err_t photo_test() { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t capture_photo(void *, uint8_t *, size_t, size_t *) {
  return ESP_ERR_NOT_SUPPORTED;
}
} // namespace board
#endif
