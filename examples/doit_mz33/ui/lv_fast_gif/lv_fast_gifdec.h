/**
 * @file lv_fast_gifdec.h
 */

#ifndef LV_FAST_GIFDEC_H
#define LV_FAST_GIFDEC_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include "lvgl.h"

#ifndef LFG_CACHE_DECODE_DATA
#define LFG_CACHE_DECODE_DATA 1
#endif

typedef struct _lfg_Palette {
    int size;
    uint8_t colors[0x100 * 3];
    uint16_t colors565[0x100];
} lfg_Palette;

typedef struct _lfg_GCE {
    uint16_t delay;
    uint8_t tindex;
    uint8_t disposal;
    int input;
    int transparency;
} lfg_GCE;

typedef struct _lfg_GIF {
    lv_fs_file_t fd;
    const char * data;
    uint32_t data_size;
    uint8_t is_file;
    uint32_t f_rw_p;
    int32_t anim_start;
    uint16_t width, height;
    uint16_t depth;
    int32_t loop_count;
    lfg_GCE gce;
    lfg_Palette * palette;
    lfg_Palette lct, gct;
    void (*plain_text)(
        struct _lfg_GIF * gif, uint16_t tx, uint16_t ty,
        uint16_t tw, uint16_t th, uint8_t cw, uint8_t ch,
        uint8_t fg, uint8_t bg
    );
    void (*comment)(struct _lfg_GIF * gif);
    void (*application)(struct _lfg_GIF * gif, char id[8], char auth[3]);
    uint16_t fx, fy, fw, fh;
    uint8_t bgindex;
    uint8_t * canvas;
    uint8_t * frame;
#if LFG_CACHE_DECODE_DATA
    uint8_t * lzw_cache;
    uint8_t lzw_cache_owned;
    uint8_t lzw_cache_caps_alloc;
#endif
} lfg_GIF;

lfg_GIF * lfg_open_gif_file(const char * fname);
lfg_GIF * lfg_open_gif_data(const void * data);
lfg_GIF * lfg_open_gif_data_len(const void * data, size_t size);
int lfg_get_frame_into(lfg_GIF * gif, const uint8_t * prev_canvas, uint8_t * dst_canvas);
void lfg_render_frame(lfg_GIF * gif, uint8_t * buffer);
int lfg_get_frame(lfg_GIF * gif);
void lfg_rewind(lfg_GIF * gif);
void lfg_close_gif(lfg_GIF * gif);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* LV_FAST_GIFDEC_H */
