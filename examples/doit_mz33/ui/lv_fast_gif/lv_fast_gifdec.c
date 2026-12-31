#include "lv_fast_gifdec.h"

#include <limits.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#ifndef SIMULATOR
#include "esp_heap_caps.h"
#endif

#define MIN(A, B) ((A) < (B) ? (A) : (B))
#define MAX(A, B) ((A) > (B) ? (A) : (B))

typedef struct Entry {
    uint16_t length;
    uint16_t prefix;
    uint8_t suffix;
} Entry;

typedef struct Table {
    int bulk;
    int nentries;
    Entry * entries;
} Table;

#if LFG_CACHE_DECODE_DATA
#define LZW_MAXBITS 12
#define LZW_TABLE_SIZE (1 << LZW_MAXBITS)
#define LZW_CACHE_SIZE (LZW_TABLE_SIZE * 4)
#endif

static lfg_GIF * gif_open(lfg_GIF * gif);
static bool f_gif_open(lfg_GIF * gif, const void * path, size_t size, bool is_file);
static bool f_gif_read(lfg_GIF * gif, void * buf, size_t len);
static int f_gif_seek(lfg_GIF * gif, size_t pos, int k);
static void f_gif_close(lfg_GIF * gif);
static void update_palette_rgb565(lfg_Palette * palette);
static void fill_canvas_bg(lfg_GIF * gif, uint8_t * buffer);
static void dispose_to_buffer(const lfg_GIF * gif, const lfg_GCE * prev_gce,
                              uint16_t prev_fx, uint16_t prev_fy,
                              uint16_t prev_fw, uint16_t prev_fh,
                              uint16_t prev_bg565, uint8_t * buffer);
static void copy_rect_from_canvas(const lfg_GIF * gif, const uint8_t * src_canvas,
                                  uint16_t fx, uint16_t fy,
                                  uint16_t fw, uint16_t fh,
                                  uint8_t * dst_canvas);

static uint16_t read_num(lfg_GIF * gif)
{
    if(!gif->is_file) {
        const uint8_t * data = (const uint8_t *)gif->data;
        uint32_t pos = gif->f_rw_p;
        if(gif->data_size != 0 && pos + 2 > gif->data_size) {
            LV_LOG_WARN("GIF data underflow while reading number");
            return 0;
        }
        gif->f_rw_p += 2;
        return data[pos] + (((uint16_t)data[pos + 1]) << 8);
    }

    uint8_t bytes[2];

    if(!f_gif_read(gif, bytes, 2)) {
        return 0;
    }
    return bytes[0] + (((uint16_t)bytes[1]) << 8);
}

lfg_GIF * lfg_open_gif_file(const char * fname)
{
    lfg_GIF gif_base;
    memset(&gif_base, 0, sizeof(gif_base));

    if(!f_gif_open(&gif_base, fname, 0, true)) {
        return NULL;
    }

    return gif_open(&gif_base);
}

lfg_GIF * lfg_open_gif_data(const void * data)
{
    return lfg_open_gif_data_len(data, 0);
}

lfg_GIF * lfg_open_gif_data_len(const void * data, size_t size)
{
    lfg_GIF gif_base;
    memset(&gif_base, 0, sizeof(gif_base));

    if(!f_gif_open(&gif_base, data, size, false)) {
        return NULL;
    }

    return gif_open(&gif_base);
}

static lfg_GIF * gif_open(lfg_GIF * gif_base)
{
    uint8_t sigver[3];
    uint16_t width, height, depth;
    uint8_t fdsz, bgidx, aspect;
    int gct_sz;
    lfg_GIF * gif = NULL;
    uint16_t bg565 = 0;
    uint32_t px_cnt;
    uint32_t i;

    if(!f_gif_read(gif_base, sigver, 3)) {
        LV_LOG_WARN("failed to read signature");
        goto fail;
    }
    if(memcmp(sigver, "GIF", 3) != 0) {
        LV_LOG_WARN("invalid signature");
        goto fail;
    }

    if(!f_gif_read(gif_base, sigver, 3)) {
        LV_LOG_WARN("failed to read version");
        goto fail;
    }
    if(memcmp(sigver, "89a", 3) != 0 && memcmp(sigver, "87a", 3) != 0) {
        LV_LOG_WARN("invalid version");
        goto fail;
    }

    width = read_num(gif_base);
    height = read_num(gif_base);
    if(!f_gif_read(gif_base, &fdsz, 1)) {
        LV_LOG_WARN("failed to read packed field");
        goto fail;
    }
    if(!(fdsz & 0x80)) {
        LV_LOG_WARN("no global color table");
        goto fail;
    }

    depth = ((fdsz >> 4) & 7) + 1;
    gct_sz = 1 << ((fdsz & 0x07) + 1);
    if(!f_gif_read(gif_base, &bgidx, 1) || !f_gif_read(gif_base, &aspect, 1)) {
        LV_LOG_WARN("failed to read logical screen descriptor");
        goto fail;
    }

    if(width == 0 || height == 0) {
        LV_LOG_WARN("Zero size image");
        goto fail;
    }

#if LFG_CACHE_DECODE_DATA
    if(0 == (INT_MAX - (int)sizeof(lfg_GIF) - LZW_CACHE_SIZE) / width / height / 3) {
        LV_LOG_WARN("Image dimensions are too large");
        goto fail;
    }
    gif = lv_malloc(sizeof(lfg_GIF) + 3 * width * height);
#else
    if(0 == (INT_MAX - (int)sizeof(lfg_GIF)) / width / height / 3) {
        LV_LOG_WARN("Image dimensions are too large");
        goto fail;
    }
    gif = lv_malloc(sizeof(lfg_GIF) + 3 * width * height);
#endif
    if(!gif) {
        goto fail;
    }

    memcpy(gif, gif_base, sizeof(lfg_GIF));
    gif->width = width;
    gif->height = height;
    gif->depth = depth;
    gif->gct.size = gct_sz;
    if(!f_gif_read(gif, gif->gct.colors, 3 * gif->gct.size)) {
        LV_LOG_WARN("failed to read global color table");
        goto fail;
    }
    update_palette_rgb565(&gif->gct);

    gif->palette = &gif->gct;
    gif->bgindex = bgidx;
    gif->canvas = (uint8_t *)&gif[1];
    gif->frame = &gif->canvas[2 * width * height];
    if(gif->bgindex) {
        memset(gif->frame, gif->bgindex, gif->width * gif->height);
    }

#if LFG_CACHE_DECODE_DATA
    gif->lzw_cache_owned = 0;
    gif->lzw_cache_caps_alloc = 0;
#ifndef SIMULATOR
    gif->lzw_cache = heap_caps_malloc(LZW_CACHE_SIZE, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if(gif->lzw_cache == NULL) {
        gif->lzw_cache = heap_caps_malloc(LZW_CACHE_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
#else
    gif->lzw_cache = NULL;
#endif
    if(gif->lzw_cache == NULL) {
        gif->lzw_cache = lv_malloc(LZW_CACHE_SIZE);
    }
    if(gif->lzw_cache == NULL) {
        LV_LOG_WARN("alloc lzw cache failed");
        goto fail;
    }
    gif->lzw_cache_owned = 1;
#ifndef SIMULATOR
    gif->lzw_cache_caps_alloc = 1;
#endif
#endif

    px_cnt = (uint32_t)gif->width * gif->height;
    bg565 = gif->palette->colors565[gif->bgindex];
    for(i = 0; i < px_cnt; i++) {
        ((uint16_t *)gif->canvas)[i] = bg565;
    }

    gif->anim_start = f_gif_seek(gif, 0, LV_FS_SEEK_CUR);
    gif->loop_count = -1;
    return gif;

fail:
    if(gif) {
#if LFG_CACHE_DECODE_DATA
        if(gif->lzw_cache_owned && gif->lzw_cache) {
            if(gif->lzw_cache_caps_alloc) {
#ifndef SIMULATOR
                heap_caps_free(gif->lzw_cache);
#endif
            }
            else {
                lv_free(gif->lzw_cache);
            }
            gif->lzw_cache = NULL;
        }
#endif
        lv_free(gif);
    }
    f_gif_close(gif_base);
    return NULL;
}

static void update_palette_rgb565(lfg_Palette * palette)
{
    int i;
    lv_color_t color;

    for(i = 0; i < palette->size; i++) {
        color = lv_color_make(palette->colors[i * 3 + 0], palette->colors[i * 3 + 1], palette->colors[i * 3 + 2]);
        palette->colors565[i] = lv_color_to_u16(color);
    }
}

static void discard_sub_blocks(lfg_GIF * gif)
{
    uint8_t size;

    do {
        if(!f_gif_read(gif, &size, 1)) {
            break;
        }
        f_gif_seek(gif, size, LV_FS_SEEK_CUR);
    } while(size);
}

static void read_plain_text_ext(lfg_GIF * gif)
{
    if(gif->plain_text) {
        uint16_t tx, ty, tw, th;
        uint8_t cw, ch, fg, bg;
        size_t sub_block;
        f_gif_seek(gif, 1, LV_FS_SEEK_CUR);
        tx = read_num(gif);
        ty = read_num(gif);
        tw = read_num(gif);
        th = read_num(gif);
        f_gif_read(gif, &cw, 1);
        f_gif_read(gif, &ch, 1);
        f_gif_read(gif, &fg, 1);
        f_gif_read(gif, &bg, 1);
        sub_block = f_gif_seek(gif, 0, LV_FS_SEEK_CUR);
        gif->plain_text(gif, tx, ty, tw, th, cw, ch, fg, bg);
        f_gif_seek(gif, sub_block, LV_FS_SEEK_SET);
    }
    else {
        f_gif_seek(gif, 13, LV_FS_SEEK_CUR);
    }
    discard_sub_blocks(gif);
}

static void read_graphic_control_ext(lfg_GIF * gif)
{
    uint8_t rdit;

    f_gif_seek(gif, 1, LV_FS_SEEK_CUR);
    f_gif_read(gif, &rdit, 1);
    gif->gce.disposal = (rdit >> 2) & 3;
    gif->gce.input = rdit & 2;
    gif->gce.transparency = rdit & 1;
    gif->gce.delay = read_num(gif);
    f_gif_read(gif, &gif->gce.tindex, 1);
    f_gif_seek(gif, 1, LV_FS_SEEK_CUR);
}

static void read_comment_ext(lfg_GIF * gif)
{
    if(gif->comment) {
        size_t sub_block = f_gif_seek(gif, 0, LV_FS_SEEK_CUR);
        gif->comment(gif);
        f_gif_seek(gif, sub_block, LV_FS_SEEK_SET);
    }
    discard_sub_blocks(gif);
}

static void read_application_ext(lfg_GIF * gif)
{
    char app_id[8];
    char app_auth_code[3];
    uint16_t loop_count;

    f_gif_seek(gif, 1, LV_FS_SEEK_CUR);
    f_gif_read(gif, app_id, 8);
    f_gif_read(gif, app_auth_code, 3);
    if(!strncmp(app_id, "NETSCAPE", sizeof(app_id))) {
        f_gif_seek(gif, 2, LV_FS_SEEK_CUR);
        loop_count = read_num(gif);
        if(gif->loop_count < 0) {
            gif->loop_count = loop_count == 0 ? 0 : loop_count + 1;
        }
        f_gif_seek(gif, 1, LV_FS_SEEK_CUR);
    }
    else if(gif->application) {
        size_t sub_block = f_gif_seek(gif, 0, LV_FS_SEEK_CUR);
        gif->application(gif, app_id, app_auth_code);
        f_gif_seek(gif, sub_block, LV_FS_SEEK_SET);
        discard_sub_blocks(gif);
    }
    else {
        discard_sub_blocks(gif);
    }
}

static void read_ext(lfg_GIF * gif)
{
    uint8_t label;

    f_gif_read(gif, &label, 1);
    switch(label) {
        case 0x01:
            read_plain_text_ext(gif);
            break;
        case 0xF9:
            read_graphic_control_ext(gif);
            break;
        case 0xFE:
            read_comment_ext(gif);
            break;
        case 0xFF:
            read_application_ext(gif);
            break;
        default:
            LV_LOG_WARN("unknown extension: %02X\n", label);
            break;
    }
}

static uint16_t get_key(lfg_GIF * gif, int key_size, uint8_t * sub_len, uint8_t * shift, uint8_t * byte)
{
    if(!gif->is_file) {
        const uint8_t * data = (const uint8_t *)gif->data;
        int bits_read;
        int rpad;
        int frag_size;
        uint16_t key = 0;

        for(bits_read = 0; bits_read < key_size; bits_read += frag_size) {
            rpad = (*shift + bits_read) % 8;
            if(rpad == 0) {
                if(*sub_len == 0) {
                    *sub_len = data[gif->f_rw_p++];
                    if(*sub_len == 0) {
                        return 0x1000;
                    }
                }
                *byte = data[gif->f_rw_p++];
                (*sub_len)--;
            }
            frag_size = MIN(key_size - bits_read, 8 - rpad);
            key |= ((uint16_t)((*byte) >> rpad)) << bits_read;
        }

        key &= (1 << key_size) - 1;
        *shift = (*shift + key_size) % 8;
        return key;
    }

    int bits_read;
    int rpad;
    int frag_size;
    uint16_t key = 0;

    for(bits_read = 0; bits_read < key_size; bits_read += frag_size) {
        rpad = (*shift + bits_read) % 8;
        if(rpad == 0) {
            if(*sub_len == 0) {
                f_gif_read(gif, sub_len, 1);
                if(*sub_len == 0) {
                    return 0x1000;
                }
            }
            f_gif_read(gif, byte, 1);
            (*sub_len)--;
        }
        frag_size = MIN(key_size - bits_read, 8 - rpad);
        key |= ((uint16_t)((*byte) >> rpad)) << bits_read;
    }

    key &= (1 << key_size) - 1;
    *shift = (*shift + key_size) % 8;
    return key;
}

#if LFG_CACHE_DECODE_DATA
static int read_image_data(lfg_GIF * gif, int interlace)
{
    uint8_t sub_len, shift, byte;
    int key_size;
    int y, pass, linesize;
    uint8_t * ptr = NULL;
    uint8_t * ptr_row_start = NULL;
    uint8_t * ptr_base = NULL;
    size_t start, end;
    uint16_t key = 0, clear_code, stop_code, curr_code;
    int frm_off, frm_size, curr_size, top_slot, new_codes, slot;
    int first_value;
    int last_key;
    uint8_t * sp = NULL;
    uint8_t * p_stack = NULL;
    uint8_t * p_suffix = NULL;
    uint16_t * p_prefix = NULL;

    f_gif_read(gif, &byte, 1);
    key_size = (int)byte;
    clear_code = 1 << key_size;
    stop_code = clear_code + 1;

    start = f_gif_seek(gif, 0, LV_FS_SEEK_CUR);
    discard_sub_blocks(gif);
    end = f_gif_seek(gif, 0, LV_FS_SEEK_CUR);
    f_gif_seek(gif, start, LV_FS_SEEK_SET);

    linesize = gif->width;
    ptr_base = &gif->frame[gif->fy * linesize + gif->fx];
    ptr_row_start = ptr_base;
    ptr = ptr_row_start;
    sub_len = 0;
    shift = 0;
    pass = 0;
    y = 0;
    p_stack = gif->lzw_cache;
    p_suffix = gif->lzw_cache + LZW_TABLE_SIZE;
    p_prefix = (uint16_t *)(gif->lzw_cache + LZW_TABLE_SIZE * 2);
    frm_off = 0;
    frm_size = gif->fw * gif->fh;
    curr_size = key_size + 1;
    top_slot = 1 << curr_size;
    new_codes = clear_code + 2;
    slot = new_codes;
    first_value = -1;
    last_key = -1;
    sp = p_stack;

    while(frm_off < frm_size) {
        while(sp > p_stack) {
            if(frm_off >= frm_size) {
                LV_LOG_WARN("LZW table token overflows the frame buffer");
                return -1;
            }
            *ptr++ = *(--sp);
            frm_off += 1;
            if((ptr - ptr_row_start) == gif->fw) {
                if(interlace) {
                    switch(pass) {
                        case 0:
                        case 1:
                            y += 8;
                            ptr_row_start += linesize * 8;
                            break;
                        case 2:
                            y += 4;
                            ptr_row_start += linesize * 4;
                            break;
                        case 3:
                            y += 2;
                            ptr_row_start += linesize * 2;
                            break;
                        default:
                            break;
                    }
                    while(y >= gif->fh) {
                        y = 4 >> pass;
                        ptr_row_start = ptr_base + linesize * y;
                        pass++;
                    }
                }
                else {
                    ptr_row_start += linesize;
                }
                ptr = ptr_row_start;
            }
        }

        key = get_key(gif, curr_size, &sub_len, &shift, &byte);
        if(key == stop_code || key >= LZW_TABLE_SIZE) {
            break;
        }

        if(key == clear_code) {
            curr_size = key_size + 1;
            slot = new_codes;
            top_slot = 1 << curr_size;
            first_value = -1;
            last_key = -1;
            sp = p_stack;
            continue;
        }

        curr_code = key;
        if(curr_code == slot && first_value >= 0) {
            *sp++ = (uint8_t)first_value;
            curr_code = (uint16_t)last_key;
        }
        else if(curr_code >= slot) {
            break;
        }

        while(curr_code >= new_codes) {
            *sp++ = p_suffix[curr_code];
            curr_code = p_prefix[curr_code];
        }
        *sp++ = (uint8_t)curr_code;

        if(slot < top_slot && last_key >= 0) {
            p_suffix[slot] = (uint8_t)curr_code;
            p_prefix[slot++] = (uint16_t)last_key;
        }
        first_value = curr_code;
        last_key = key;
        if(slot >= top_slot && curr_size < LZW_MAXBITS) {
            top_slot <<= 1;
            curr_size += 1;
        }
    }

    if(key == stop_code) {
        f_gif_read(gif, &sub_len, 1);
    }
    f_gif_seek(gif, end, LV_FS_SEEK_SET);
    return 0;
}
#else
static Table * new_table(int key_size)
{
    int key;
    int init_bulk = MAX(1 << (key_size + 1), 0x100);
    Table * table = lv_malloc(sizeof(*table) + sizeof(Entry) * init_bulk);

    if(table) {
        table->bulk = init_bulk;
        table->nentries = (1 << key_size) + 2;
        table->entries = (Entry *)&table[1];
        for(key = 0; key < (1 << key_size); key++) {
            table->entries[key] = (Entry){1, 0xFFF, (uint8_t)key};
        }
    }

    return table;
}

static int add_entry(Table ** tablep, uint16_t length, uint16_t prefix, uint8_t suffix)
{
    Table * table = *tablep;

    if(table->nentries == table->bulk) {
        table->bulk *= 2;
        table = lv_realloc(table, sizeof(*table) + sizeof(Entry) * table->bulk);
        if(!table) {
            return -1;
        }
        table->entries = (Entry *)&table[1];
        *tablep = table;
    }

    table->entries[table->nentries] = (Entry){length, prefix, suffix};
    table->nentries++;
    if((table->nentries & (table->nentries - 1)) == 0) {
        return 1;
    }
    return 0;
}

static int interlaced_line_index(int h, int y)
{
    int p;

    p = (h - 1) / 8 + 1;
    if(y < p) return y * 8;
    y -= p;
    p = (h - 5) / 8 + 1;
    if(y < p) return y * 8 + 4;
    y -= p;
    p = (h - 3) / 4 + 1;
    if(y < p) return y * 4 + 2;
    y -= p;
    return y * 2 + 1;
}

static int read_image_data(lfg_GIF * gif, int interlace)
{
    uint8_t sub_len, shift, byte;
    int init_key_size, key_size, table_is_full = 0;
    int frm_off, frm_size, str_len = 0, i, p, x, y;
    uint16_t key, clear, stop;
    int ret;
    Table * table;
    Entry entry = {0};
    size_t start, end;

    f_gif_read(gif, &byte, 1);
    key_size = (int)byte;
    start = f_gif_seek(gif, 0, LV_FS_SEEK_CUR);
    discard_sub_blocks(gif);
    end = f_gif_seek(gif, 0, LV_FS_SEEK_CUR);
    f_gif_seek(gif, start, LV_FS_SEEK_SET);
    clear = 1 << key_size;
    stop = clear + 1;
    table = new_table(key_size);
    key_size++;
    init_key_size = key_size;
    sub_len = 0;
    shift = 0;
    key = get_key(gif, key_size, &sub_len, &shift, &byte);
    frm_off = 0;
    ret = 0;
    frm_size = gif->fw * gif->fh;

    while(frm_off < frm_size) {
        if(key == clear) {
            key_size = init_key_size;
            table->nentries = (1 << (key_size - 1)) + 2;
            table_is_full = 0;
        }
        else if(!table_is_full) {
            ret = add_entry(&table, str_len + 1, key, entry.suffix);
            if(ret == -1) {
                lv_free(table);
                return -1;
            }
            if(table->nentries == 0x1000) {
                ret = 0;
                table_is_full = 1;
            }
        }

        key = get_key(gif, key_size, &sub_len, &shift, &byte);
        if(key == clear) continue;
        if(key == stop || key == 0x1000) break;
        if(ret == 1) key_size++;
        entry = table->entries[key];
        str_len = entry.length;
        if(frm_off + str_len > frm_size) {
            LV_LOG_WARN("LZW table token overflows the frame buffer");
            lv_free(table);
            return -1;
        }
        for(i = 0; i < str_len; i++) {
            p = frm_off + entry.length - 1;
            x = p % gif->fw;
            y = p / gif->fw;
            if(interlace) {
                y = interlaced_line_index((int)gif->fh, y);
            }
            gif->frame[(gif->fy + y) * gif->width + gif->fx + x] = entry.suffix;
            if(entry.prefix == 0xFFF) {
                break;
            }
            entry = table->entries[entry.prefix];
        }
        frm_off += str_len;
        if(key < table->nentries - 1 && !table_is_full) {
            table->entries[table->nentries - 1].suffix = entry.suffix;
        }
    }

    lv_free(table);
    if(key == stop) {
        f_gif_read(gif, &sub_len, 1);
    }
    f_gif_seek(gif, end, LV_FS_SEEK_SET);
    return 0;
}
#endif

static int read_image(lfg_GIF * gif)
{
    uint8_t fisrz;
    int interlace;

    gif->fx = read_num(gif);
    gif->fy = read_num(gif);
    gif->fw = read_num(gif);
    gif->fh = read_num(gif);
    if(gif->fx + (uint32_t)gif->fw > gif->width || gif->fy + (uint32_t)gif->fh > gif->height) {
        LV_LOG_WARN("Frame coordinates out of image bounds");
        return -1;
    }

    f_gif_read(gif, &fisrz, 1);
    interlace = fisrz & 0x40;
    if(fisrz & 0x80) {
        gif->lct.size = 1 << ((fisrz & 0x07) + 1);
        if(!f_gif_read(gif, gif->lct.colors, 3 * gif->lct.size)) {
            LV_LOG_WARN("failed to read local color table");
            return -1;
        }
        update_palette_rgb565(&gif->lct);
        gif->palette = &gif->lct;
    }
    else {
        gif->palette = &gif->gct;
    }

    return read_image_data(gif, interlace);
}

static bool render_frame_rect(lfg_GIF * gif, uint8_t * buffer)
{
    if(gif == NULL || buffer == NULL || gif->palette == NULL || gif->palette->size <= 0) {
        LV_LOG_WARN("invalid frame render state");
        return false;
    }

    uint16_t * buf16 = (uint16_t *)buffer;
    const uint16_t * palette565 = gif->palette->colors565;
    const int palette_size = gif->palette->size;
    const int width = gif->width;
    const int fx = gif->fx;
    const int fy = gif->fy;
    const int fw = gif->fw;
    const int fh = gif->fh;
    int j;

    if(fw <= 0 || fh <= 0 || fx + fw > gif->width || fy + fh > gif->height) {
        LV_LOG_WARN("invalid frame rect");
        return false;
    }

    if(!gif->gce.transparency) {
        for(j = 0; j < fh; j++) {
            const uint8_t * src = &gif->frame[(fy + j) * width + fx];
            uint16_t * dst = &buf16[(fy + j) * width + fx];
            for(int k = 0; k < fw; k++) {
                uint8_t index = src[k];
                if(index >= palette_size) {
                    LV_LOG_WARN("palette index out of range");
                    return false;
                }
                dst[k] = palette565[index];
            }
        }
        return true;
    }

    for(j = 0; j < fh; j++) {
        const uint8_t * src = &gif->frame[(fy + j) * width + fx];
        uint16_t * dst = &buf16[(fy + j) * width + fx];
        for(int k = 0; k < fw; k++) {
            uint8_t index = src[k];
            if(index >= palette_size) {
                LV_LOG_WARN("palette index out of range");
                return false;
            }
            if(index != gif->gce.tindex) {
                dst[k] = palette565[index];
            }
        }
    }

    return true;
}

static void fill_canvas_bg(lfg_GIF * gif, uint8_t * buffer)
{
    uint32_t px_cnt = (uint32_t)gif->width * gif->height;
    uint16_t bg565 = gif->gct.colors565[gif->bgindex];
    uint16_t * dst = (uint16_t *)buffer;

    for(uint32_t i = 0; i < px_cnt; i++) {
        dst[i] = bg565;
    }
}

static void dispose_to_buffer(const lfg_GIF * gif, const lfg_GCE * prev_gce,
                              uint16_t prev_fx, uint16_t prev_fy,
                              uint16_t prev_fw, uint16_t prev_fh,
                              uint16_t prev_bg565, uint8_t * buffer)
{
    if(gif == NULL || prev_gce == NULL || buffer == NULL) {
        return;
    }

    if(prev_gce->disposal != 2) {
        return;
    }

    uint16_t * canvas16 = (uint16_t *)buffer;
    int row_start = prev_fy * gif->width + prev_fx;
    for(int j = 0; j < prev_fh; j++) {
        for(int k = 0; k < prev_fw; k++) {
            canvas16[row_start + k] = prev_bg565;
        }
        row_start += gif->width;
    }
}

static void copy_rect_from_canvas(const lfg_GIF * gif, const uint8_t * src_canvas,
                                  uint16_t fx, uint16_t fy,
                                  uint16_t fw, uint16_t fh,
                                  uint8_t * dst_canvas)
{
    if(gif == NULL || src_canvas == NULL || dst_canvas == NULL || fw == 0 || fh == 0) {
        return;
    }

    size_t row_bytes = (size_t)fw * 2U;
    size_t stride_bytes = (size_t)gif->width * 2U;
    const uint8_t * src_row = src_canvas + ((size_t)fy * gif->width + fx) * 2U;
    uint8_t * dst_row = dst_canvas + ((size_t)fy * gif->width + fx) * 2U;

    for(uint16_t row = 0; row < fh; row++) {
        memcpy(dst_row, src_row, row_bytes);
        src_row += stride_bytes;
        dst_row += stride_bytes;
    }
}

static void dispose(lfg_GIF * gif)
{
    int i;
    int j, k;
    uint16_t * canvas16 = (uint16_t *)gif->canvas;

    switch(gif->gce.disposal) {
        case 2: {
            uint16_t bg565 = gif->palette->colors565[gif->bgindex];
            i = gif->fy * gif->width + gif->fx;
            for(j = 0; j < gif->fh; j++) {
                for(k = 0; k < gif->fw; k++) {
                    canvas16[i + k] = bg565;
                }
                i += gif->width;
            }
            break;
        }
        case 3:
            break;
        default:
            break;
    }
}

int lfg_get_frame(lfg_GIF * gif)
{
    char sep;

    dispose(gif);
    f_gif_read(gif, &sep, 1);
    while(sep != ',') {
        if(sep == ';') {
            f_gif_seek(gif, gif->anim_start, LV_FS_SEEK_SET);
            if(gif->loop_count == 1 || gif->loop_count < 0) {
                return 0;
            }
            else if(gif->loop_count > 1) {
                gif->loop_count--;
            }
        }
        else if(sep == '!') {
            read_ext(gif);
        }
        else {
            return -1;
        }
        f_gif_read(gif, &sep, 1);
    }

    if(read_image(gif) == -1) {
        return -1;
    }

    render_frame_rect(gif, gif->canvas);
    return 1;
}

int lfg_get_frame_into(lfg_GIF * gif, const uint8_t * prev_canvas, uint8_t * dst_canvas)
{
    char sep;
    lfg_GCE prev_gce;
    uint16_t prev_fx;
    uint16_t prev_fy;
    uint16_t prev_fw;
    uint16_t prev_fh;
    uint16_t prev_bg565;
    bool full_cover;

    if(gif == NULL || dst_canvas == NULL) {
        return -1;
    }

    prev_gce = gif->gce;
    prev_fx = gif->fx;
    prev_fy = gif->fy;
    prev_fw = gif->fw;
    prev_fh = gif->fh;
    prev_bg565 = gif->palette ? gif->palette->colors565[gif->bgindex] : 0;

    f_gif_read(gif, &sep, 1);
    while(sep != ',') {
        if(sep == ';') {
            f_gif_seek(gif, gif->anim_start, LV_FS_SEEK_SET);
            if(gif->loop_count == 1 || gif->loop_count < 0) {
                return 0;
            }
            else if(gif->loop_count > 1) {
                gif->loop_count--;
            }
        }
        else if(sep == '!') {
            read_ext(gif);
        }
        else {
            return -1;
        }
        f_gif_read(gif, &sep, 1);
    }

    if(read_image(gif) == -1) {
        return -1;
    }

    full_cover = !gif->gce.transparency && gif->fx == 0 && gif->fy == 0 &&
                 gif->fw == gif->width && gif->fh == gif->height;

    if(gif->palette == NULL || gif->palette->size <= 0 || gif->bgindex >= gif->palette->size) {
        LV_LOG_WARN("invalid palette state");
        return -1;
    }

    if(full_cover) {
        if(!render_frame_rect(gif, dst_canvas)) {
            return -1;
        }
    }
    else {
        if(prev_canvas == NULL) {
            fill_canvas_bg(gif, dst_canvas);
        }

        switch(prev_gce.disposal) {
            case 2:
                dispose_to_buffer(gif, &prev_gce, prev_fx, prev_fy, prev_fw, prev_fh, prev_bg565, dst_canvas);
                break;
            case 3:
                if(prev_canvas) {
                    memcpy(dst_canvas, prev_canvas, (size_t)gif->width * (size_t)gif->height * 2U);
                }
                else {
                    fill_canvas_bg(gif, dst_canvas);
                }
                break;
            default:
                if(prev_canvas) {
                    copy_rect_from_canvas(gif, prev_canvas, prev_fx, prev_fy, prev_fw, prev_fh, dst_canvas);
                }
                break;
        }

        if(!render_frame_rect(gif, dst_canvas)) {
            return -1;
        }
    }

    gif->canvas = dst_canvas;
    return 1;
}

void lfg_render_frame(lfg_GIF * gif, uint8_t * buffer)
{
    if(gif == NULL || buffer == NULL) {
        return;
    }

    if(buffer == gif->canvas) {
        return;
    }

    memcpy(buffer, gif->canvas, (size_t)gif->width * (size_t)gif->height * 2U);
}

void lfg_rewind(lfg_GIF * gif)
{
    gif->loop_count = -1;
    f_gif_seek(gif, gif->anim_start, LV_FS_SEEK_SET);
}

void lfg_close_gif(lfg_GIF * gif)
{
    f_gif_close(gif);
#if LFG_CACHE_DECODE_DATA
    if(gif->lzw_cache_owned && gif->lzw_cache) {
        if(gif->lzw_cache_caps_alloc) {
#ifndef SIMULATOR
            heap_caps_free(gif->lzw_cache);
#endif
        }
        else {
            lv_free(gif->lzw_cache);
        }
        gif->lzw_cache = NULL;
    }
#endif
    lv_free(gif);
}

static bool f_gif_open(lfg_GIF * gif, const void * path, size_t size, bool is_file)
{
    gif->f_rw_p = 0;
    gif->data = NULL;
    gif->data_size = 0;
    gif->is_file = (uint8_t)is_file;

    if(is_file) {
        lv_fs_res_t res = lv_fs_open(&gif->fd, path, LV_FS_MODE_RD);
        return res == LV_FS_RES_OK;
    }

    gif->data = path;
    gif->data_size = (uint32_t)size;
    return true;
}

static bool f_gif_read(lfg_GIF * gif, void * buf, size_t len)
{
    if(gif->is_file) {
        uint32_t read_len = 0;
        if(lv_fs_read(&gif->fd, buf, len, &read_len) != LV_FS_RES_OK || read_len != len) {
            return false;
        }
    }
    else {
        if(gif->data == NULL) {
            return false;
        }
        if(gif->data_size != 0 && gif->f_rw_p + len > gif->data_size) {
            return false;
        }
        const uint8_t * src = (const uint8_t *)gif->data + gif->f_rw_p;
        switch(len) {
            case 1:
                ((uint8_t *)buf)[0] = src[0];
                break;
            case 2:
                ((uint8_t *)buf)[0] = src[0];
                ((uint8_t *)buf)[1] = src[1];
                break;
            case 3:
                ((uint8_t *)buf)[0] = src[0];
                ((uint8_t *)buf)[1] = src[1];
                ((uint8_t *)buf)[2] = src[2];
                break;
            default:
                memcpy(buf, src, len);
                break;
        }
        gif->f_rw_p += len;
    }

    return true;
}

static int f_gif_seek(lfg_GIF * gif, size_t pos, int k)
{
    if(gif->is_file) {
        uint32_t x;
        lv_fs_seek(&gif->fd, pos, k);
        lv_fs_tell(&gif->fd, &x);
        return (int)x;
    }

    if(k == LV_FS_SEEK_CUR) gif->f_rw_p += pos;
    else if(k == LV_FS_SEEK_SET) gif->f_rw_p = pos;
    else if(k == LV_FS_SEEK_END) {
        if(gif->data_size == 0 || pos > gif->data_size) {
            return -1;
        }
        gif->f_rw_p = gif->data_size - pos;
    }

    if(gif->data_size != 0 && gif->f_rw_p > gif->data_size) {
        return -1;
    }

    return (int)gif->f_rw_p;
}

static void f_gif_close(lfg_GIF * gif)
{
    if(gif->is_file) {
        lv_fs_close(&gif->fd);
    }
}
