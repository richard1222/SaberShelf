#include "covers.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <png.h>
#include <jpeglib.h>
#include <setjmp.h>

/* Small LRU: a page shows 12 tiles; 24 slots keep the current and
 * previous page resident. Each slot holds a 200x112 ARGB surface
 * (~90 KB), so the whole cache is ~2 MB. */
#define SS_CACHE_SLOTS 24

typedef struct {
    char path[512];
    SDL_Surface *surf;
    unsigned last_used;
} CoverSlot;

static CoverSlot g_slots[SS_CACHE_SLOTS];
static unsigned g_tick;

static SDL_Surface *surface_from_rgba(unsigned char *rgba, int w, int h) {
    SDL_Surface *raw, *conv, *scaled;
    if (!rgba || w <= 0 || h <= 0 || w > 4096 || h > 4096) return NULL;
    raw = SDL_CreateRGBSurfaceWithFormatFrom(rgba, w, h, 32, w * 4,
                                             SDL_PIXELFORMAT_RGBA8888);
    if (!raw) return NULL;
    conv = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(raw);
    if (!conv) return NULL;
    scaled = SDL_CreateRGBSurfaceWithFormat(0, SS_COVER_W, SS_COVER_H, 32,
                                            SDL_PIXELFORMAT_ARGB8888);
    if (!scaled) { SDL_FreeSurface(conv); return NULL; }
    /* v1.02 PS2 theme: icons float frameless over the void, so the
     * letterbox matte is fully transparent - the baked background
     * shows through instead of a visible box. The blit that follows
     * uses BLENDMODE_NONE, so the cover's own pixels stay opaque. */
    SDL_FillRect(scaled, NULL, SDL_MapRGBA(scaled->format, 0, 0, 0, 0));
    /* Letterbox: fit inside the tile, keep aspect. */
    {
        SDL_Rect dst;
        int tw = SS_COVER_W, th = SS_COVER_W * h / w;
        if (th > SS_COVER_H) { th = SS_COVER_H; tw = SS_COVER_H * w / h; }
        if (tw < 1) tw = 1;
        if (th < 1) th = 1;
        dst.x = (SS_COVER_W - tw) / 2;
        dst.y = (SS_COVER_H - th) / 2;
        dst.w = tw;
        dst.h = th;
        SDL_SetSurfaceBlendMode(conv, SDL_BLENDMODE_NONE);
        SDL_BlitScaled(conv, NULL, scaled, &dst);
    }
    SDL_FreeSurface(conv);
    /* The cached surface must alpha-blend when the UI blits it, or
     * the transparent matte above would smear black over the void. */
    SDL_SetSurfaceBlendMode(scaled, SDL_BLENDMODE_BLEND);
    return scaled;
}

static SDL_Surface *decode_png(const char *path) {
    FILE *f = fopen(path, "rb");
    unsigned char header[8];
    png_structp png_ptr;
    png_infop info_ptr;
    unsigned char *rgba = NULL;
    SDL_Surface *out = NULL;
    int w, h, y;
    if (!f) return NULL;
    if (fread(header, 1, 8, f) != 8 || png_sig_cmp(header, 0, 8)) {
        fclose(f);
        return NULL;
    }
    png_ptr = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png_ptr) { fclose(f); return NULL; }
    info_ptr = png_create_info_struct(png_ptr);
    if (!info_ptr) { png_destroy_read_struct(&png_ptr, NULL, NULL); fclose(f); return NULL; }
    if (setjmp(png_jmpbuf(png_ptr))) {
        png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
        fclose(f);
        free(rgba);
        return NULL;
    }
    png_init_io(png_ptr, f);
    png_set_sig_bytes(png_ptr, 8);
    png_read_info(png_ptr, info_ptr);
    w = (int)png_get_image_width(png_ptr, info_ptr);
    h = (int)png_get_image_height(png_ptr, info_ptr);
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) {
        png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
        fclose(f);
        return NULL;
    }
    /* Normalize everything to 8-bit RGBA. */
    png_set_expand(png_ptr);
    png_set_strip_16(png_ptr);
    png_set_gray_to_rgb(png_ptr);
    png_set_add_alpha(png_ptr, 0xff, PNG_FILLER_AFTER);
    png_read_update_info(png_ptr, info_ptr);
    rgba = (unsigned char *)malloc((size_t)w * (size_t)h * 4);
    if (!rgba) {
        png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
        fclose(f);
        return NULL;
    }
    for (y = 0; y < h; y++)
        png_read_row(png_ptr, rgba + (size_t)y * (size_t)w * 4, NULL);
    png_destroy_read_struct(&png_ptr, &info_ptr, NULL);
    fclose(f);
    out = surface_from_rgba(rgba, w, h);
    free(rgba);
    return out;
}

struct JpegErr {
    struct jpeg_error_mgr pub;
    jmp_buf jb;
};
static void jpeg_fail(j_common_ptr cinfo) {
    struct JpegErr *e = (struct JpegErr *)cinfo->err;
    longjmp(e->jb, 1);
}

static SDL_Surface *decode_jpeg(const char *path) {
    FILE *f = fopen(path, "rb");
    struct jpeg_decompress_struct cinfo;
    struct JpegErr err;
    unsigned char *rgba = NULL;
    SDL_Surface *out = NULL;
    int w, h;
    if (!f) return NULL;
    cinfo.err = jpeg_std_error(&err.pub);
    err.pub.error_exit = jpeg_fail;
    if (setjmp(err.jb)) {
        jpeg_destroy_decompress(&cinfo);
        fclose(f);
        free(rgba);
        return NULL;
    }
    jpeg_create_decompress(&cinfo);
    jpeg_stdio_src(&cinfo, f);
    jpeg_read_header(&cinfo, TRUE);
    w = (int)cinfo.image_width;
    h = (int)cinfo.image_height;
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096)
        longjmp(err.jb, 1);
    cinfo.out_color_space = JCS_RGB;
    jpeg_start_decompress(&cinfo);
    rgba = (unsigned char *)malloc((size_t)w * (size_t)h * 4);
    if (!rgba) longjmp(err.jb, 1);
    while (cinfo.output_scanline < cinfo.output_height) {
        unsigned char *row = rgba + (size_t)cinfo.output_scanline * (size_t)w * 4;
        unsigned char *rgb = row; /* expand in place from the end is
                                   * unsafe; use a scratch row */
        static unsigned char scratch[4096 * 3];
        JSAMPROW rp = scratch;
        int x;
        jpeg_read_scanlines(&cinfo, &rp, 1);
        for (x = w - 1; x >= 0; x--) {
            rgb[x * 4 + 0] = scratch[x * 3 + 0];
            rgb[x * 4 + 1] = scratch[x * 3 + 1];
            rgb[x * 4 + 2] = scratch[x * 3 + 2];
            rgb[x * 4 + 3] = 0xff;
        }
    }
    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    fclose(f);
    out = surface_from_rgba(rgba, w, h);
    free(rgba);
    return out;
}

void ss_covers_init(void) {
    memset(g_slots, 0, sizeof(g_slots));
    g_tick = 0;
}

void ss_covers_shutdown(void) {
    int i;
    for (i = 0; i < SS_CACHE_SLOTS; i++) {
        if (g_slots[i].surf) SDL_FreeSurface(g_slots[i].surf);
        g_slots[i].surf = NULL;
        g_slots[i].path[0] = 0;
    }
}

SDL_Surface *ss_cover_get(const char *path) {
    int i, victim = 0;
    SDL_Surface *surf;
    if (!path || !path[0]) return NULL;
    g_tick++;
    for (i = 0; i < SS_CACHE_SLOTS; i++) {
        if (g_slots[i].surf && strcmp(g_slots[i].path, path) == 0) {
            g_slots[i].last_used = g_tick;
            return g_slots[i].surf;
        }
        if (g_slots[i].last_used < g_slots[victim].last_used) victim = i;
    }
    /* Decode by content, not by name: try PNG, then JPEG. */
    surf = decode_png(path);
    if (!surf) surf = decode_jpeg(path);
    if (!surf) return NULL;
    if (g_slots[victim].surf) SDL_FreeSurface(g_slots[victim].surf);
    snprintf(g_slots[victim].path, sizeof(g_slots[victim].path), "%s", path);
    g_slots[victim].surf = surf;
    g_slots[victim].last_used = g_tick;
    return surf;
}
