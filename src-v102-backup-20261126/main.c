/* SaberShelf - PS3 game library browser by Richard (Saber).
 *
 * Scans the console's games (installed apps, JB folders, ISO/BIN
 * images, ROMs) into a cover grid and launches the selected title:
 * installed apps via sysProcessExitSpawn2, everything else via
 * webMAN's mount + play endpoints on localhost.
 *
 * Rendering/input skeleton follows the Controller Tester (Neon
 * Lounge's display stack): SDL_Init first, plain-stdio log after,
 * native RSX flip of a 1280x720 SDL canvas.
 */
#include <SDL.h>
#include <io/pad.h>
#include <sysutil/sysutil.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

#include "display.h"
#include "ui.h"
#include "runtime_ps3.h"
#include "version.h"
#include "shelf.h"
#include "scan.h"
#include "covers.h"
#include "weblaunch.h"

#define ASSETS "/dev_hdd0/game/SHLF00001/USRDIR/"
#define CACHE_PATH ASSETS "library.txt"
#define STATE_PATH ASSETS "state.txt"

/* v1.02 PS2 Browser reskin palette: the deep blue void - near-black
 * blue at the edges, electric blue toward the center - with pale
 * glowing text and a cyan-white selection aura, like the PS2's
 * Browser / System Configuration screens. */
#define COL_VOID_EDGE 0x02040e
#define COL_VOID_MID  0x0a1e42
#define COL_VOID_CORE 0x1d3f7e
#define COL_TEXT      0xdfe9f7
#define COL_BRIGHT    0xffffff
#define COL_DIM       0x8fa5c4
#define COL_FAINT     0x5b7296
#define COL_ACCENT    0x7fd0ff
#define COL_SHADOW    0x02040c
#define COL_GLOWTXT   0x2a4a7a
#define COL_BAD       0xff7a6b
#define COL_GOOD      0x7fe8a8
#define COL_BAND      0x14335e
#define COL_BAND2     0x1b4479

static FILE *g_log;

static void ss_logf(const char *fmt, ...) {
    char line[512];
    va_list ap;
    if (!g_log) return;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    fputs(line, g_log);
    fputc('\n', g_log);
    fflush(g_log);
}

/* ---------------- library state ---------------- */

static SsEntry g_entries[SS_MAX_ENTRIES];
static int g_count;
static int g_map[SS_MAX_ENTRIES];
static int g_map_count;
static int g_filter = SS_FILTER_ALL;
static int g_sel;              /* index into g_map */
static int g_detail;           /* detail view open */
static int g_detail_exists;    /* stat() result, taken when opened */
static char g_detail_msg[160];
static int g_detail_msg_bad;
static Uint32 g_exit_hold_since;

static const int g_filters[6] = {
    SS_FILTER_ALL, SS_SYS_PS3, SS_SYS_PS2, SS_SYS_PS1, SS_SYS_PSP, SS_SYS_N64
};
static const char *const g_filter_names[6] = {
    "ALL", "PS3", "PS2", "PS1", "PSP", "N64"
};

static void rebuild_map(int keep_path) {
    char keep[SS_PATH_MAX];
    int i;
    keep[0] = 0;
    if (keep_path && g_map_count > 0 && g_sel < g_map_count)
        snprintf(keep, sizeof(keep), "%s", g_entries[g_map[g_sel]].path);
    g_map_count = ss_filter_map(g_entries, g_count, g_filter,
                                g_map, SS_MAX_ENTRIES);
    g_sel = 0;
    if (keep[0]) {
        for (i = 0; i < g_map_count; i++)
            if (strcmp(g_entries[g_map[i]].path, keep) == 0) { g_sel = i; break; }
    }
    if (g_sel >= g_map_count) g_sel = g_map_count > 0 ? g_map_count - 1 : 0;
}

static void save_state(void) {
    const char *sel_path = "";
    if (g_map_count > 0 && g_sel < g_map_count)
        sel_path = g_entries[g_map[g_sel]].path;
    ss_state_save(STATE_PATH, g_filter, sel_path);
}

static void do_scan(void) {
    SsScanStats stats;
    int n = ss_scan_all("/dev_hdd0", "/", g_entries, SS_MAX_ENTRIES, &stats);
    if (n < 0) n = 0;
    g_count = n;
    ss_sort_entries(g_entries, g_count);
    ss_cache_save(CACHE_PATH, g_entries, g_count);
    ss_logf("scan: %d entries, %d SFO folders skipped, capped=%d",
            g_count, stats.skipped_sfo, stats.capped);
    rebuild_map(0);
}

/* ---------------- pad input ---------------- */

typedef struct {
    int up, down, left, right;
    int cross, circle, square, triangle;
    int l1, r1, l2, r2, start, select;
    int lx, ly;
} PadNow;

static PadNow g_pad, g_pad_prev;
static PadNow g_pad_held;      /* for repeat timing */
static Uint32 g_repeat_next;
static int g_repeat_dir;       /* 0 none, 1..4 = up down left right */

static int axis_dir(int v, int negative) {
    if (negative) return v < -48;
    return v > 48;
}

static void read_pad(void) {
    padInfo2 info2;
    int p;
    g_pad_prev = g_pad;
    memset(&g_pad, 0, sizeof(g_pad));
    if (ioPadGetInfo2(&info2) != 0) return;
    for (p = 0; p < 4; p++) {
        padData d;
        if (!(info2.port_status[p] & 1)) continue;
        memset(&d, 0, sizeof(d));
        if (ioPadGetData((u32)p, &d) != 0 || d.len <= 0) continue;
        g_pad.up |= !!d.BTN_UP;
        g_pad.down |= !!d.BTN_DOWN;
        g_pad.left |= !!d.BTN_LEFT;
        g_pad.right |= !!d.BTN_RIGHT;
        g_pad.cross |= !!d.BTN_CROSS;
        g_pad.circle |= !!d.BTN_CIRCLE;
        g_pad.square |= !!d.BTN_SQUARE;
        g_pad.triangle |= !!d.BTN_TRIANGLE;
        g_pad.l1 |= !!d.BTN_L1;
        g_pad.r1 |= !!d.BTN_R1;
        g_pad.l2 |= !!d.BTN_L2;
        g_pad.r2 |= !!d.BTN_R2;
        g_pad.start |= !!d.BTN_START;
        g_pad.select |= !!d.BTN_SELECT;
        if (d.len >= (PAD_BUTTON_OFFSET_ANALOG_LEFT_Y + 1) * 2) {
            int lx = (int)(d.ANA_L_H > 255 ? 255 : d.ANA_L_H) - 128;
            int ly = (int)(d.ANA_L_V > 255 ? 255 : d.ANA_L_V) - 128;
            if (axis_dir(lx, 1) || axis_dir(lx, 0)) g_pad.lx = lx;
            if (axis_dir(ly, 1) || axis_dir(ly, 0)) g_pad.ly = ly;
        }
    }
    /* Fold the stick into the d-pad directions. */
    if (axis_dir(g_pad.lx, 1)) g_pad.left = 1;
    if (axis_dir(g_pad.lx, 0)) g_pad.right = 1;
    if (axis_dir(g_pad.ly, 1)) g_pad.up = 1;
    if (axis_dir(g_pad.ly, 0)) g_pad.down = 1;
}

static int pressed(int now, int prev) { return now && !prev; }

/* Direction with key repeat: returns -1/0/+1 for each axis. */
static void nav_dir(Uint32 now, int *dx, int *dy) {
    int dir = 0;
    *dx = 0; *dy = 0;
    if (g_pad.up) dir = 1;
    else if (g_pad.down) dir = 2;
    else if (g_pad.left) dir = 3;
    else if (g_pad.right) dir = 4;
    if (dir == 0) { g_repeat_dir = 0; g_pad_held = g_pad; return; }
    if (dir != g_repeat_dir ||
        pressed(dir == 1 ? g_pad.up : dir == 2 ? g_pad.down :
                dir == 3 ? g_pad.left : g_pad.right,
                dir == 1 ? g_pad_held.up : dir == 2 ? g_pad_held.down :
                dir == 3 ? g_pad_held.left : g_pad_held.right)) {
        g_repeat_dir = dir;
        g_repeat_next = now + 340;
    } else if (now < g_repeat_next) {
        return; /* still in the repeat delay */
    } else {
        g_repeat_next = now + 85;
    }
    if (dir == 1) *dy = -1;
    else if (dir == 2) *dy = 1;
    else if (dir == 3) *dx = -1;
    else if (dir == 4) *dx = 1;
    g_pad_held = g_pad;
}

static int exit_gesture(Uint32 now) {
    if (g_pad.start && g_pad.select) {
        if (!g_exit_hold_since) g_exit_hold_since = now;
        return now - g_exit_hold_since >= 1500;
    }
    g_exit_hold_since = 0;
    return 0;
}

/* ---------------- text helpers ---------------- */

/* Word-wrap into lines of at most width chars. Returns line count. */
static int wrap_text(const char *text, int width, char lines[][96], int max_lines) {
    int n = 0;
    const char *p = text;
    if (!text) return 0;
    while (*p && n < max_lines) {
        int len = 0, last_space = -1, i;
        while (p[len] && len < width) {
            if (p[len] == ' ') last_space = len;
            len++;
        }
        if (p[len] == 0) {
            /* rest fits */
        } else if (last_space > 0) {
            len = last_space;
        }
        if (len > 95) len = 95;
        memcpy(lines[n], p, (size_t)len);
        lines[n][len] = 0;
        /* trim trailing spaces of the line */
        for (i = len - 1; i >= 0 && lines[n][i] == ' '; i--) lines[n][i] = 0;
        n++;
        p += len;
        while (*p == ' ') p++;
    }
    return n;
}

/* ---------------- drawing ---------------- */

/* v1.02 floating-icon grid: no tiles or frames - the cover itself
 * floats over the void with its title beneath, PS2 Browser style.
 * 4x3 page geometry (SS_COLS/SS_ROWS) is unchanged from v1.00. */
#define ICON_W 224
#define ICON_H 126
#define GRID_X 32
#define GRID_Y 100
/* Pitch/cell narrowed from 300/288 so the grid's right edge (1140)
 * clears the spinning-PS2 corner box (x >= 1150): on a full page the
 * bottom-right icon and its title stay fully visible. */
#define CELL_W 268
#define CELL_PITCH_X 280
#define CELL_PITCH_Y 170

/* ---- PS2-style drawing helpers (SDL software renderer) ---- */

static Uint32 lerp_rgb(Uint32 a, Uint32 b, float t) {
    int r = (int)(((a >> 16) & 255) + (((b >> 16) & 255) - ((a >> 16) & 255)) * t);
    int g = (int)(((a >> 8) & 255) + (((b >> 8) & 255) - ((a >> 8) & 255)) * t);
    int bl = (int)((a & 255) + ((int)(b & 255) - (int)(a & 255)) * t);
    return (Uint32)((r << 16) | (g << 8) | bl);
}

/* The void background is pre-rendered once into a surface (radial
 * falloff + distant glow pillars + static motes baked in), so a
 * frame costs one full-screen blit; a handful of soft glow orbs
 * drift over it per frame, like the PS2 browser's floating lights. */
static SDL_Surface *g_bg;
static SDL_Surface *g_orb;

static void build_orb(void) {
    int x, y;
    g_orb = SDL_CreateRGBSurfaceWithFormat(0, 96, 96, 32,
                                           SDL_PIXELFORMAT_ARGB8888);
    if (!g_orb) return;
    if (SDL_LockSurface(g_orb) != 0) { SDL_FreeSurface(g_orb); g_orb = NULL; return; }
    for (y = 0; y < 96; y++) {
        for (x = 0; x < 96; x++) {
            float dx = (x - 47.5f) / 47.5f, dy = (y - 47.5f) / 47.5f;
            float r2 = dx * dx + dy * dy;
            int a = 0;
            if (r2 < 1.0f) {
                float f = 1.0f - sqrtf(r2);
                a = (int)(110.0f * f * f);
            }
            ((Uint32 *)((Uint8 *)g_orb->pixels + y * g_orb->pitch))[x] =
                ((Uint32)a << 24) | (120 << 16) | (180 << 8) | 255;
        }
    }
    SDL_UnlockSurface(g_orb);
    SDL_SetSurfaceBlendMode(g_orb, SDL_BLENDMODE_BLEND);
}

static void build_bg(SDL_Surface *screen) {
    static const int pillar_x[4] = { 180, 430, 850, 1105 };
    static const int pillar_w[4] = { 30, 18, 40, 22 };
    int x, y, i;
    g_bg = SDL_CreateRGBSurfaceWithFormat(0, screen->w, screen->h, 32,
                                          SDL_PIXELFORMAT_ARGB8888);
    if (!g_bg) return;
    if (SDL_LockSurface(g_bg) != 0) { SDL_FreeSurface(g_bg); g_bg = NULL; return; }
    for (y = 0; y < screen->h; y++) {
        for (x = 0; x < screen->w; x++) {
            float dx = (x - 620.0f) / 700.0f, dy = (y - 285.0f) / 700.0f;
            float t = sqrtf(dx * dx + dy * dy);
            Uint32 rgb;
            if (t > 1.0f) t = 1.0f;
            t = powf(t, 1.25f);
            rgb = lerp_rgb(COL_VOID_CORE, COL_VOID_EDGE, t);
            /* distant light pillars: soft vertical glows */
            for (i = 0; i < 4; i++) {
                float px = (x - pillar_x[i]) / (float)pillar_w[i];
                float vf = 1.0f - fabsf((y - 330.0f) / 380.0f);
                float add;
                if (vf < 0.0f) vf = 0.0f;
                add = expf(-px * px) * vf * vf * 22.0f;
                rgb = lerp_rgb(rgb, 0x39639f, add / 255.0f * 8.0f);
            }
            ((Uint32 *)((Uint8 *)g_bg->pixels + y * g_bg->pitch))[x] =
                0xff000000u | rgb;
        }
    }
    SDL_UnlockSurface(g_bg);
    /* static motes: deterministic speckle of faint light dust */
    for (i = 0; i < 130; i++) {
        unsigned v = (unsigned)(i * 83492791u) ^ 0x9e3779b9u;
        int px = (int)(v % 1270u) + 5;
        int py = (int)((v >> 11) % 700u) + 8;
        ui_rect(g_bg, px, py, (i & 3) == 0 ? 3 : 2, (i & 3) == 0 ? 3 : 2,
                (i & 1) ? 0x51749f : 0x33507e);
    }
    build_orb();
}

/* Drifting light orbs over the void (the PS2's floating motes,
 * larger and slower). Deterministic paths from the tick count, so
 * nothing accumulates or smears: the bg is repainted every frame. */
static void draw_orbs(SDL_Surface *s, Uint32 ticks) {
    static const float sp[6] = { 0.021f, 0.013f, 0.017f, 0.009f, 0.025f, 0.011f };
    static const float ph[6] = { 0.0f, 1.7f, 3.4f, 5.1f, 2.3f, 4.2f };
    static const int sz[6] = { 150, 90, 190, 70, 120, 55 };
    int i;
    if (!g_orb) return;
    for (i = 0; i < 6; i++) {
        float t = ticks * 0.001f;
        int cx = 640 + (int)(520.0f * sinf(t * sp[i] * 6.283f + ph[i]));
        int cy = 330 + (int)(235.0f * cosf(t * sp[i] * 4.4f + ph[i] * 1.3f));
        int a = 34 + (int)(26.0f * (0.5f + 0.5f * sinf(t * 0.7f + ph[i])));
        SDL_Rect dst = { cx - sz[i] / 2, cy - sz[i] / 2, sz[i], sz[i] };
        SDL_SetSurfaceAlphaMod(g_orb, (Uint8)a);
        SDL_BlitScaled(g_orb, NULL, s, &dst);
    }
    SDL_SetSurfaceAlphaMod(g_orb, 255);
}

static void draw_bg(SDL_Surface *s, Uint32 ticks) {
    if (g_bg) {
        SDL_BlitSurface(g_bg, NULL, s, NULL);
    } else {
        ui_rect(s, 0, 0, 1280, 720, COL_VOID_EDGE);
    }
    draw_orbs(s, ticks);
}

/* Pale glowing text, PS2 style: a soft blue halo pass under a dark
 * drop shadow, then the face color. Glyphs are cached in ui.c, so
 * the extra passes are cheap. */
static void text_glow(SDL_Surface *s, int x, int y, int size,
                      Uint32 rgb, const char *text, int glow) {
    if (glow) {
        ui_text(s, x - 1, y, size, COL_GLOWTXT, text);
        ui_text(s, x + 1, y, size, COL_GLOWTXT, text);
        ui_text(s, x, y - 1, size, COL_GLOWTXT, text);
        ui_text(s, x, y + 1, size, COL_GLOWTXT, text);
    }
    ui_text(s, x, y + 2, size, COL_SHADOW, text);
    ui_text(s, x, y, size, rgb, text);
}

/* Rough advance estimate for centering (the codebase's ui_text has
 * no metrics call; ~0.46em average matches its other alignments). */
static int text_est_w(const char *text, int size) {
    return (int)strlen(text) * size * 46 / 100;
}

static void text_centered(SDL_Surface *s, int cx, int y, int size,
                          Uint32 rgb, const char *text, int glow) {
    text_glow(s, cx - text_est_w(text, size) / 2, y, size, rgb, text, glow);
}

/* Filled disc from horizontal spans (for placeholders / glow). */
static void disc(SDL_Surface *s, int cx, int cy, int r, Uint32 rgb) {
    int i;
    if (r <= 0) return;
    for (i = -r; i <= r; i++) {
        int half = (int)(sqrtf((float)(r * r - i * i)) + 0.5f);
        ui_rect(s, cx - half, cy + i, 2 * half, 1, rgb);
    }
}

/* Console clock, same source Neon uses (time/localtime/strftime),
 * formatted the Wii way: "3:45 PM" over "Thu 11/26". */
static void clock_strings(char *tb, size_t tsz, char *db, size_t dsz) {
    time_t t = time(NULL);
    struct tm *tmv = localtime(&t);
    tb[0] = 0; db[0] = 0;
    if (!tmv) return;
    strftime(tb, tsz, "%I:%M %p", tmv);
    if (tb[0] == '0') memmove(tb, tb + 1, strlen(tb)); /* "03:45" -> "3:45" */
    strftime(db, dsz, "%a %m/%d", tmv);
}

/* PS2-style bottom prompt line, shared by grid and detail: pale
 * button prompts along the bottom edge of the void ("X Enter /
 * Triangle Back" is the PS2 browser's own idiom), page text to the
 * right of the prompts. No bar, no boxes - the void runs to the
 * edge of the screen. */
#define PROMPT_Y 688

static void draw_prompts(SDL_Surface *s, const char *hints,
                         const char *page_text) {
    if (hints) text_glow(s, 36, PROMPT_Y, 18, COL_DIM, hints, 0);
    if (page_text)
        text_glow(s, 36 + text_est_w(hints ? hints : "", 18) + 36,
                  PROMPT_Y, 18, COL_FAINT, page_text, 0);
}

/* ---- Spinning PS2 (Rich's ask, Neon Xbox pattern) ----------------
 * A pre-rendered BMP turntable of the fat PS2 standing vertically
 * lives in USRDIR/art/ps2/ (frame_00.bmp ...). Frames load once at
 * startup and are pre-scaled to the draw box, so a frame costs one
 * plain blit inside the normal repaint. Missing art is tolerated:
 * with zero frames the corner simply stays empty void. */
#define PS2_FRAMES_MAX 36
#define PS2_BOX_W 116
#define PS2_BOX_H 186
#define PS2_BOX_X (1280 - PS2_BOX_W - 14)
#define PS2_BOX_Y (PROMPT_Y - PS2_BOX_H - 2)

static SDL_Surface *g_ps2_frames[PS2_FRAMES_MAX];
static int g_ps2_count;

static void ps2_frames_load(SDL_Surface *screen) {
    int i;
    int tw = PS2_BOX_W * screen->w / 1280, th = PS2_BOX_H * screen->h / 720;
    g_ps2_count = 0;
    if (tw < 8 || th < 8) return;
    for (i = 0; i < PS2_FRAMES_MAX; i++) {
        char path[128];
        SDL_Surface *raw, *scaled;
        snprintf(path, sizeof(path), ASSETS "art/ps2/frame_%02d.bmp", i);
        raw = SDL_LoadBMP(path);
        if (!raw) break;
        if (raw->format->Amask) SDL_SetSurfaceBlendMode(raw, SDL_BLENDMODE_BLEND);
        else SDL_SetColorKey(raw, SDL_TRUE, SDL_MapRGB(raw->format, 255, 0, 255));
        scaled = SDL_CreateRGBSurfaceWithFormat(0, tw, th, 32,
                                                SDL_PIXELFORMAT_ARGB8888);
        if (!scaled) { SDL_FreeSurface(raw); break; }
        SDL_BlitScaled(raw, NULL, scaled, NULL);
        SDL_FreeSurface(raw);
        if (scaled->format->Amask) SDL_SetSurfaceBlendMode(scaled, SDL_BLENDMODE_BLEND);
        g_ps2_frames[g_ps2_count++] = scaled;
    }
    ss_logf("ps2 spinner: %d frames", g_ps2_count);
}

static void ps2_frames_close(void) {
    int i;
    for (i = 0; i < g_ps2_count; i++) SDL_FreeSurface(g_ps2_frames[i]);
    g_ps2_count = 0;
}

static void draw_ps2(SDL_Surface *s, Uint32 ticks) {
    SDL_Rect dst;
    if (g_ps2_count <= 0) return;
    /* ~9 fps turntable: a slow, stately rotation (4 s per turn) */
    dst.x = PS2_BOX_X * s->w / 1280;
    dst.y = PS2_BOX_Y * s->h / 720;
    dst.w = 0; dst.h = 0;
    SDL_BlitSurface(g_ps2_frames[(ticks / 110) % (Uint32)g_ps2_count],
                    NULL, s, &dst);
}

/* Placeholder for art-less entries, PS2 style: a glowing disc
 * (the browser's save icons float the same way) with the system
 * name under it. Deterministic - identical every frame. */
static void draw_placeholder(SDL_Surface *s, int cx, int cy, int r,
                             const SsEntry *e) {
    const char *sys = ss_system_name(e->system);
    disc(s, cx, cy, r + 7, 0x1d3a63);
    disc(s, cx, cy, r, 0x10203c);
    disc(s, cx, cy, r * 2 / 3, 0x0a1428);
    disc(s, cx, cy, r / 6 + 2, 0x3d6ea8);
    text_centered(s, cx, cy + r + 12, 18, COL_FAINT, sys, 0);
}

static void draw_icon(SDL_Surface *s, int slot, const SsEntry *e,
                      int selected, Uint32 ticks) {
    int col = slot % SS_COLS, row = slot / SS_COLS;
    int cell_x = GRID_X + col * CELL_PITCH_X;
    int y = GRID_Y + row * CELL_PITCH_Y;
    int cx = cell_x + CELL_W / 2;
    int iw = selected ? ICON_W + 14 : ICON_W;
    int ih = selected ? ICON_H + 8 : ICON_H;
    int ix = cx - iw / 2;
    int iy = y + (ICON_H - ih) / 2;
    char lines[3][96];
    int nl, i;
    SDL_Surface *cover = NULL;
    if (e->art[0]) cover = ss_cover_get(e->art);
    if (selected && g_orb) {
        /* the PS2 selection aura: a soft cyan glow that breathes */
        float ph = (float)(ticks % 1600) / 1600.0f;
        float tri = ph < 0.5f ? ph * 2.0f : 2.0f - 2.0f * ph;
        SDL_Rect dst = { cx - 165, y - 28, 330, 200 };
        SDL_SetSurfaceColorMod(g_orb, 255, 255, 255);
        SDL_SetSurfaceAlphaMod(g_orb, (Uint8)(70 + (int)(45.0f * tri)));
        SDL_BlitScaled(g_orb, NULL, s, &dst);
        SDL_SetSurfaceAlphaMod(g_orb, 255);
    }
    /* soft contact shadow under the floating icon */
    if (g_orb) {
        SDL_Rect dst = { cx - 105, y + ICON_H - 8, 210, 30 };
        SDL_SetSurfaceColorMod(g_orb, 0, 0, 0);
        SDL_SetSurfaceAlphaMod(g_orb, 70);
        SDL_BlitScaled(g_orb, NULL, s, &dst);
        SDL_SetSurfaceColorMod(g_orb, 255, 255, 255);
        SDL_SetSurfaceAlphaMod(g_orb, 255);
    }
    if (cover) {
        SDL_Rect dst = { ix, iy, iw, ih };
        SDL_BlitScaled(cover, NULL, s, &dst);
    } else {
        draw_placeholder(s, cx, y + ICON_H / 2 - 8, 34, e);
    }
    /* system tag, understated, at the icon's lower-left (the
     * placeholder disc already names its system, so skip it there) */
    if (cover)
        text_glow(s, cx - ICON_W / 2 + 2, y + ICON_H - 16, 18,
                  selected ? COL_ACCENT : COL_FAINT,
                  ss_system_name(e->system), 0);
    /* title beneath the icon, centered, up to 2 wrapped lines;
     * the wrap width keeps both lines inside the cell, clear of
     * the row below (pitch 170 = icon 126 + 6 + 2*19) */
    nl = wrap_text(e->title, 30, lines, 2);
    for (i = 0; i < nl; i++)
        text_centered(s, cx, y + ICON_H + 6 + i * 19, 18,
                      selected ? COL_BRIGHT : COL_TEXT, lines[i],
                      selected);
}

static void draw_grid(SDL_Surface *s) {
    char buf[128];
    char page_text[64];
    char tb[32], db[32];
    int i, page, pages, start;
    Uint32 ticks = SDL_GetTicks();
    draw_bg(s, ticks);
    text_glow(s, 36, 10, 42, COL_TEXT, "SaberShelf", 1);
    snprintf(buf, sizeof(buf), "by %s  -  v%s", SS_AUTHOR, SS_VERSION);
    text_glow(s, 316, 24, 18, COL_DIM, buf, 0);

    /* clock, top-right corner, PS2 system-config style */
    clock_strings(tb, sizeof(tb), db, sizeof(db));
    if (tb[0]) {
        text_glow(s, 1244 - text_est_w(tb, 26), 12, 26, COL_TEXT, tb, 0);
        text_glow(s, 1244 - text_est_w(db, 18), 42, 18, COL_DIM, db, 0);
    }
    snprintf(buf, sizeof(buf), "%d GAMES", g_count);
    text_glow(s, 1244 - text_est_w(buf, 18), 64, 18, COL_FAINT, buf, 0);

    /* filter row: plain glowing text, the active one bright -
     * the PS2 menus are text, not buttons */
    for (i = 0; i < 6; i++) {
        int x = 36 + i * 104;
        int active = g_filter == g_filters[i];
        text_glow(s, x, 64, 18, active ? COL_BRIGHT : COL_DIM,
                  g_filter_names[i], active);
    }

    if (g_map_count == 0) {
        text_centered(s, 640, 320, 26, COL_TEXT, "No games in this view", 1);
        text_centered(s, 640, 360, 18, COL_DIM,
                      "Press Triangle to rescan the console", 0);
    }

    page = ss_page_of(g_sel);
    pages = ss_page_count(g_map_count);
    start = page * ss_page_size();
    for (i = 0; i < ss_page_size() && start + i < g_map_count; i++)
        draw_icon(s, i, &g_entries[g_map[start + i]], start + i == g_sel,
                  ticks);

    page_text[0] = 0;
    if (pages > 0) {
        snprintf(page_text, sizeof(page_text), "PAGE %d/%d  -  %d/%d",
                 page + 1, pages, g_sel + 1, g_map_count);
    }
    draw_ps2(s, ticks);
    draw_prompts(s,
                 "X: Details   Triangle: Rescan   L1/R1: Page   L2/R2: Filter",
                 page_text);
    if (g_exit_hold_since) {
        text_centered(s, 640, 648, 18, COL_ACCENT,
                      "Keep holding START+SELECT to exit", 0);
    }
}

static const char *kind_name(int kind) {
    switch (kind) {
    case SS_KIND_INSTALLED: return "Installed app";
    case SS_KIND_FOLDER: return "JB folder (webMAN)";
    default: return "Image file (webMAN)";
    }
}

static void draw_detail(SDL_Surface *s, const SsEntry *e) {
    char buf[256];
    char lines[4][96];
    int nl, i, y;
    int exists = g_detail_exists;
    SDL_Surface *cover = NULL;
    Uint32 ticks = SDL_GetTicks();
    draw_bg(s, ticks);

    /* PS2 info screen: title glowing at the top, the art floating
     * large on the void, details in pale text - no panel. */
    nl = wrap_text(e->title, 44, lines, 2);
    for (i = 0; i < nl; i++)
        text_glow(s, 48, 30 + i * 46, 42, COL_BRIGHT, lines[i], 1);

    if (g_orb) {
        SDL_Rect dst = { 264 - 250, 300 - 165, 500, 330 };
        SDL_SetSurfaceColorMod(g_orb, 255, 255, 255);
        SDL_SetSurfaceAlphaMod(g_orb, 46);
        SDL_BlitScaled(g_orb, NULL, s, &dst);
        SDL_SetSurfaceAlphaMod(g_orb, 255);
    }
    if (e->art[0]) cover = ss_cover_get(e->art);
    if (cover) {
        SDL_Rect dst = { 64, 188, SS_COVER_W * 2, SS_COVER_H * 2 };
        SDL_BlitScaled(cover, NULL, s, &dst);
    } else {
        draw_placeholder(s, 264, 292, 76, e);
    }

    y = 196;
    text_glow(s, 520, y, 18, COL_DIM, "SYSTEM", 0);
    text_glow(s, 640, y, 18, COL_TEXT, ss_system_name(e->system), 0); y += 30;
    text_glow(s, 520, y, 18, COL_DIM, "TYPE", 0);
    text_glow(s, 640, y, 18, COL_TEXT, kind_name(e->kind), 0); y += 30;
    if (e->id[0]) {
        text_glow(s, 520, y, 18, COL_DIM, "TITLE ID", 0);
        text_glow(s, 640, y, 18, COL_TEXT, e->id, 0); y += 30;
    }
    if (e->kind == SS_KIND_INSTALLED) {
        text_glow(s, 520, y, 18, COL_DIM, "EBOOT", 0);
        text_glow(s, 640, y, 18, e->has_eboot ? COL_TEXT : COL_BAD,
                  e->has_eboot ? "present" : "MISSING - data-only install",
                  0);
        y += 30;
    }
    y += 6;
    text_glow(s, 520, y, 18, COL_DIM, "PATH", 0); y += 24;
    nl = wrap_text(e->path, 62, lines, 4);
    for (i = 0; i < nl; i++) {
        text_glow(s, 520, y, 18, COL_TEXT, lines[i], 0);
        y += 24;
    }
    y += 10;
    if (!exists) {
        text_glow(s, 520, y, 18, COL_BAD,
                  "NOT FOUND ON DISK - the library changed; rescan with Triangle",
                  0);
    } else {
        text_glow(s, 520, y, 18, COL_GOOD, "READY", 1);
    }

    /* launch as a highlighted menu line, PS2 selection style:
     * a deep blue band that breathes, bright text (X launches) */
    if (exists) {
        float ph = (float)(ticks % 1600) / 1600.0f;
        float tri = ph < 0.5f ? ph * 2.0f : 2.0f - 2.0f * ph;
        ui_rect(s, 516, 496, 260, 38, lerp_rgb(COL_BAND, COL_BAND2, tri));
        text_glow(s, 536, 503, 26, COL_BRIGHT, "Start", 1);
        text_glow(s, 796, 507, 18, COL_DIM, "(X)", 0);
    }

    if (g_detail_msg[0]) {
        text_glow(s, 48, 624, 18, g_detail_msg_bad ? COL_BAD : COL_GOOD,
                  g_detail_msg, 0);
    }
    draw_ps2(s, ticks);
    draw_prompts(s, exists ? "X: Launch   O: Back" : "O: Back", NULL);
}

static void draw_message(SDL_Surface *s, const char *big, const char *small) {
    Uint32 ticks = SDL_GetTicks();
    draw_bg(s, ticks);
    text_centered(s, 640, 300, 42, COL_BRIGHT, big, 1);
    if (small)
        text_centered(s, 640, 366, 18, COL_DIM, small, 0);
    draw_ps2(s, ticks);
}

/* ---------------- launch ---------------- */

/* Returns 1 when the app should exit (handoff succeeded). */
static int try_launch(SDL_Surface *screen, const SsEntry *e) {
    int rc;
    draw_message(screen, "LAUNCHING", e->title);
    display_present();
    if (e->kind != SS_KIND_INSTALLED) {
        if (ss_net_init() != 0) {
            snprintf(g_detail_msg, sizeof(g_detail_msg),
                     "Network stack failed to start - webMAN unreachable");
            g_detail_msg_bad = 1;
            return 0;
        }
    }
    rc = ss_launch(e);
    if (rc == 0) {
        ss_logf("launch handed off: %s (%s)", e->title, e->path);
        save_state();
        return 1;
    }
    ss_logf("launch failed rc=%d: %s (%s)", rc, e->title, e->path);
    switch (rc) {
    case -2:
        snprintf(g_detail_msg, sizeof(g_detail_msg),
                 "webMAN did not accept the mount - is webMAN running?");
        break;
    case -3:
        snprintf(g_detail_msg, sizeof(g_detail_msg),
                 "Mounted, but webMAN play failed");
        break;
    case -4:
        snprintf(g_detail_msg, sizeof(g_detail_msg),
                 "Chain-load failed - the EBOOT could not be started");
        break;
    case -5:
        snprintf(g_detail_msg, sizeof(g_detail_msg),
                 "Not launchable - missing or no EBOOT");
        break;
    case -6:
        snprintf(g_detail_msg, sizeof(g_detail_msg),
                 "Path is too long to hand to webMAN");
        break;
    default:
        snprintf(g_detail_msg, sizeof(g_detail_msg),
                 "Launch failed (network not ready?)");
        break;
    }
    g_detail_msg_bad = 1;
    return 0;
}

/* ---------------- main ---------------- */

int main(int argc, char **argv) {
    SDL_Surface *screen;
    int running = 1;
    int have_cache = 0;
    (void)argc;
    (void)argv;

    if (SDL_Init(display_init_flags() | SDL_INIT_TIMER)) return 1;
    if (runtime_init()) { SDL_Quit(); return 4; }

    g_log = fopen(ASSETS "ss.log", "a");
    ss_logf("--- %s v%s start ---", SS_APP_NAME, SS_VERSION);

    screen = display_open();
    if (!screen) {
        ss_logf("display_open failed");
        display_close(); runtime_shutdown(); SDL_Quit();
        return 2;
    }
    build_bg(screen);
    if (ui_font_open(ASSETS "fonts/NotoSans-Regular.ttf")) {
        ss_logf("font open failed");
        display_close(); runtime_shutdown(); SDL_Quit();
        return 3;
    }
    if (ioPadInit(7) != 0) {
        ss_logf("ioPadInit failed");
        ui_font_close(); display_close(); runtime_shutdown(); SDL_Quit();
        return 5;
    }
    ss_covers_init();
    ps2_frames_load(screen);

    /* Fast start from the cache; scan only when there is none. */
    {
        int n = ss_cache_load(CACHE_PATH, g_entries, SS_MAX_ENTRIES);
        if (n > 0) {
            g_count = n;
            have_cache = 1;
            ss_logf("cache: %d entries", n);
        }
    }
    if (!have_cache) {
        draw_message(screen, "SCANNING", "Reading the console library");
        display_present();
        do_scan();
    } else {
        rebuild_map(0);
    }
    /* Restore filter + selection. */
    {
        int f = SS_FILTER_ALL;
        char sel_path[SS_PATH_MAX];
        if (ss_state_load(STATE_PATH, &f, sel_path, sizeof(sel_path)) == 0) {
            int i;
            g_filter = f;
            rebuild_map(0);
            if (sel_path[0]) {
                for (i = 0; i < g_map_count; i++)
                    if (strcmp(g_entries[g_map[i]].path, sel_path) == 0) {
                        g_sel = i;
                        break;
                    }
            }
        }
    }

    while (running) {
        Uint32 frame_start = SDL_GetTicks();
        Uint32 elapsed;
        int dx = 0, dy = 0;
        sysUtilCheckCallback();
        if (runtime_exit_requested()) break;
        read_pad();
        if (exit_gesture(frame_start)) break;

        if (!g_detail) {
            nav_dir(frame_start, &dx, &dy);
            if (dx || dy) {
                int ns = ss_move(g_sel, dx, dy, g_map_count);
                g_sel = ns < 0 ? 0 : ns;
            }
            if (pressed(g_pad.l1, g_pad_prev.l1)) {
                int page = ss_page_of(g_sel) - 1;
                if (page < 0) page = 0;
                g_sel = page * ss_page_size();
                if (g_sel >= g_map_count) g_sel = g_map_count - 1;
                if (g_sel < 0) g_sel = 0;
            }
            if (pressed(g_pad.r1, g_pad_prev.r1)) {
                int page = ss_page_of(g_sel) + 1;
                int pages = ss_page_count(g_map_count);
                if (page >= pages) page = pages - 1;
                if (page < 0) page = 0;
                g_sel = page * ss_page_size();
                if (g_sel >= g_map_count) g_sel = g_map_count - 1;
                if (g_sel < 0) g_sel = 0;
            }
            if (pressed(g_pad.l2, g_pad_prev.l2) ||
                pressed(g_pad.r2, g_pad_prev.r2)) {
                int idx = 0, i;
                for (i = 0; i < 6; i++)
                    if (g_filters[i] == g_filter) idx = i;
                idx += pressed(g_pad.r2, g_pad_prev.r2) ? 1 : -1;
                if (idx < 0) idx = 5;
                if (idx > 5) idx = 0;
                g_filter = g_filters[idx];
                rebuild_map(1);
            }
            if (pressed(g_pad.square, g_pad_prev.square)) {
                int idx = 0, i;
                for (i = 0; i < 6; i++)
                    if (g_filters[i] == g_filter) idx = i;
                idx = (idx + 1) % 6;
                g_filter = g_filters[idx];
                rebuild_map(1);
            }
            if (pressed(g_pad.triangle, g_pad_prev.triangle)) {
                draw_message(screen, "SCANNING", "Reading the console library");
                display_present();
                do_scan();
            }
            if (pressed(g_pad.cross, g_pad_prev.cross) && g_map_count > 0) {
                g_detail = 1;
                g_detail_msg[0] = 0;
                g_detail_exists = ss_entry_exists(&g_entries[g_map[g_sel]]);
            }
            draw_grid(screen);
        } else {
            const SsEntry *e = &g_entries[g_map[g_sel]];
            if (pressed(g_pad.circle, g_pad_prev.circle)) {
                g_detail = 0;
                g_detail_msg[0] = 0;
            } else if (pressed(g_pad.cross, g_pad_prev.cross)) {
                if (ss_entry_exists(e)) {
                    if (try_launch(screen, e)) running = 0;
                    g_detail_exists = ss_entry_exists(e);
                } else {
                    snprintf(g_detail_msg, sizeof(g_detail_msg),
                             "That game is gone - rescan with Triangle from the grid");
                    g_detail_msg_bad = 1;
                }
            } else if (pressed(g_pad.triangle, g_pad_prev.triangle)) {
                g_detail = 0;
                draw_message(screen, "SCANNING", "Reading the console library");
                display_present();
                do_scan();
            }
            if (g_detail) draw_detail(screen, e);
        }

        if (display_present()) break;
        elapsed = SDL_GetTicks() - frame_start;
        if (elapsed < 16) SDL_Delay(16 - elapsed);
    }

    save_state();
    ss_logf("exit");
    ps2_frames_close();
    if (g_bg) { SDL_FreeSurface(g_bg); g_bg = NULL; }
    if (g_orb) { SDL_FreeSurface(g_orb); g_orb = NULL; }
    ss_covers_shutdown();
    ioPadEnd();
    ui_font_close();
    display_close();
    runtime_shutdown();
    SDL_Quit();
    if (g_log) fclose(g_log);
    return 0;
}
