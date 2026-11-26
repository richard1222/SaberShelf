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

/* v1.01 Wii Menu reskin palette: soft light gray/white with the
 * Wii's blue-gray tint, white channel tiles, Wii blue accents and
 * dark gray text (readable on the light background). */
#define COL_BG        0xe9eff4
#define COL_PANEL     0xffffff
#define COL_PANEL2    0xf2f5f8
#define COL_EDGE      0xa7b4c0
#define COL_BTN       0xffffff
#define COL_TEXT      0x2e3a46
#define COL_DIM       0x5d6d7d
#define COL_FAINT     0x93a3b1
#define COL_ACCENT    0x2f7fc4
#define COL_ON_ACCENT 0xffffff
#define COL_BAD       0xd23c2a
#define COL_GOOD      0x1e8a4c
#define COL_WII_BLUE  0x3d8fd1
#define COL_WII_DARK  0x2b6cb0
#define COL_WII_PALE  0x79bcec
#define COL_GLOW_A    0xcfe8fa
#define COL_GLOW_B    0x8ec9f2
#define COL_SHADOW    0xb4c1cc
#define COL_FRAME     0xc3cedb
#define COL_BADGE_BG  0xe8eef4
#define COL_PLACEHOLD 0xe6ebf0
#define COL_BAR_TOP   0xf7fafc
#define COL_BAR_BOT   0xdbe4ec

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

#define TILE_W 296
#define TILE_H 168
#define GRID_X 24
#define GRID_Y 100
#define TILE_PITCH_X 308
#define TILE_PITCH_Y 178
#define BAR_Y 648

/* ---- Wii-style drawing helpers (SDL software renderer) ---- */

static Uint32 lerp_rgb(Uint32 a, Uint32 b, float t) {
    int r = (int)(((a >> 16) & 255) + (((b >> 16) & 255) - ((a >> 16) & 255)) * t);
    int g = (int)(((a >> 8) & 255) + (((b >> 8) & 255) - ((a >> 8) & 255)) * t);
    int bl = (int)((a & 255) + ((int)(b & 255) - (int)(a & 255)) * t);
    return (Uint32)((r << 16) | (g << 8) | bl);
}

/* Filled rounded rectangle built from ui_rect spans: one rect for
 * the middle band, per-row spans only inside the corner radius. */
static void rounded_rect(SDL_Surface *s, int x, int y, int w, int h,
                         int r, Uint32 rgb) {
    int i;
    if (w <= 0 || h <= 0) return;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r < 0) r = 0;
    ui_rect(s, x, y + r, w, h - 2 * r, rgb);
    for (i = 0; i < r; i++) {
        /* row i from the top (and its mirror at the bottom): inset
         * from the corner circle of radius r centered at (r, r) */
        int dy = r - i;
        int half = (int)(sqrtf((float)(r * r - (dy - 1) * (dy - 1))) + 0.5f);
        int inset = r - half;
        if (inset < 0) inset = 0;
        ui_rect(s, x + inset, y + i, w - 2 * inset, 1, rgb);
        ui_rect(s, x + inset, y + h - 1 - i, w - 2 * inset, 1, rgb);
    }
    /* side strips between the corner bands */
    ui_rect(s, x, y + r, r, h - 2 * r, rgb);
    ui_rect(s, x + w - r, y + r, r, h - 2 * r, rgb);
}

/* Rounded frame: border color outside, fill inside. */
static void rounded_frame(SDL_Surface *s, int x, int y, int w, int h,
                          int r, int thick, Uint32 border, Uint32 fill) {
    rounded_rect(s, x, y, w, h, r, border);
    rounded_rect(s, x + thick, y + thick, w - 2 * thick, h - 2 * thick,
                 r > thick ? r - thick : 1, fill);
}

/* The Wii Menu background: soft vertical gradient, near-white at
 * the top easing into the blue-gray tint at the bottom. Drawn in
 * bands so a frame is ~90 fills, not 720. */
static void draw_bg(SDL_Surface *s) {
    int y;
    for (y = 0; y < 720; y += 8) {
        float t = (float)y / 720.0f;
        ui_rect(s, 0, y, 1280, 8, lerp_rgb(0xf8fafc, 0xdde5ec, t));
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

/* Wii Menu bottom strip, shared by grid and detail: light band,
 * "SaberShelf" pill on the left like the Wii Menu button, control
 * hints in the middle, page text, and the clock on the right. */
static void draw_bottom_bar(SDL_Surface *s, const char *hints,
                            const char *page_text) {
    char tb[32], db[32];
    int y;
    for (y = BAR_Y; y < 720; y += 8) {
        float t = (float)(y - BAR_Y) / (720.0f - BAR_Y);
        ui_rect(s, 0, y, 1280, 8, lerp_rgb(COL_BAR_TOP, COL_BAR_BOT, t));
    }
    ui_rect(s, 0, BAR_Y, 1280, 2, 0xb9c8d6);
    ui_rect(s, 0, BAR_Y + 2, 1280, 1, 0xeaf3fa);
    /* left pill */
    rounded_frame(s, 24, BAR_Y + 12, 168, 48, 24, 2, COL_EDGE, COL_PANEL);
    ui_text(s, 52, BAR_Y + 25, 18, COL_TEXT, "SaberShelf");
    if (hints) ui_text(s, 216, BAR_Y + 27, 18, COL_DIM, hints);
    if (page_text)
        ui_text(s, 1002 - (int)strlen(page_text) * 7, BAR_Y + 27, 18,
                COL_DIM, page_text);
    /* clock block, right-aligned to x=1256 */
    clock_strings(tb, sizeof(tb), db, sizeof(db));
    if (tb[0]) {
        ui_text(s, 1256 - (int)strlen(tb) * 11, BAR_Y + 24, 26, COL_TEXT, tb);
        ui_text(s, 1256 - (int)strlen(db) * 7, BAR_Y + 6, 18, COL_DIM, db);
    }
}

/* Placeholder for art-less entries: light channel tile with a
 * deterministic "static" speckle (same pattern every frame - no
 * flicker or smearing) plus the system name. */
static void speckle(SDL_Surface *s, int x, int y, int w, int h) {
    int i;
    for (i = 0; i < 220; i++) {
        unsigned v = (unsigned)(x * 73856093) ^ (unsigned)(y * 19349663) ^
                     (unsigned)(i * 83492791);
        int px = (int)(v % (unsigned)(w - 4));
        int py = (int)((v >> 9) % (unsigned)(h - 4));
        ui_rect(s, x + px, y + py, 3, 3, (i & 1) ? 0xd7dee5 : 0xc9d3dc);
    }
}

static void draw_placeholder(SDL_Surface *s, int x, int y, const SsEntry *e) {
    const char *sys = ss_system_name(e->system);
    ui_rect(s, x, y, SS_COVER_W, SS_COVER_H, COL_PLACEHOLD);
    speckle(s, x, y, SS_COVER_W, SS_COVER_H);
    ui_text(s, x + SS_COVER_W / 2 - (int)strlen(sys) * 10, y + 34, 26,
            COL_DIM, sys);
    ui_text(s, x + SS_COVER_W / 2 - 40, y + 74, 18, COL_FAINT, "NO COVER");
}

static void draw_tile(SDL_Surface *s, int slot, const SsEntry *e, int selected) {
    int col = slot % SS_COLS, row = slot / SS_COLS;
    int x = GRID_X + col * TILE_PITCH_X;
    int y = GRID_Y + row * TILE_PITCH_Y;
    char lines[3][96];
    int nl, i;
    int cx = x + (TILE_W - SS_COVER_W) / 2;
    int cy = y + 10;
    SDL_Surface *cover = NULL;
    /* soft drop shadow */
    rounded_rect(s, x + 3, y + 5, TILE_W, TILE_H, 16, COL_SHADOW);
    if (selected) {
        /* Wii hover: pale blue glow that gently pulses + blue frame */
        Uint32 now = SDL_GetTicks();
        float ph = (float)(now % 1400) / 1400.0f;
        float tri = ph < 0.5f ? ph * 2.0f : 2.0f - 2.0f * ph;
        int grow = 4 + (int)(tri * 3.0f);
        rounded_rect(s, x - grow, y - grow, TILE_W + 2 * grow,
                     TILE_H + 2 * grow, 18 + grow,
                     lerp_rgb(COL_GLOW_A, COL_GLOW_B, tri));
        rounded_frame(s, x - 2, y - 2, TILE_W + 4, TILE_H + 4, 17, 3,
                      COL_WII_BLUE, COL_PANEL);
    } else {
        rounded_frame(s, x, y, TILE_W, TILE_H, 15, 2, COL_EDGE, COL_PANEL);
    }
    /* cover inside its own thin frame; covers.c letterboxes odd
     * aspect ratios onto a light matte, so nothing distorts or
     * bleeds outside this frame */
    rounded_rect(s, cx - 2, cy - 2, SS_COVER_W + 4, SS_COVER_H + 4, 8,
                 COL_FRAME);
    if (e->art[0]) cover = ss_cover_get(e->art);
    if (cover) {
        SDL_Rect dst = { cx, cy, SS_COVER_W, SS_COVER_H };
        SDL_BlitSurface(cover, NULL, s, &dst);
    } else {
        draw_placeholder(s, cx, cy, e);
    }
    /* system badge pill */
    {
        const char *sys = ss_system_name(e->system);
        int bw = (int)strlen(sys) * 8 + 14;
        rounded_rect(s, x + 8, y + 8, bw, 22, 8, COL_BADGE_BG);
        ui_text(s, x + 15, y + 10, 18, COL_DIM, sys);
    }
    /* title, up to 2 wrapped lines, clipped to the tile width */
    nl = wrap_text(e->title, 34, lines, 2);
    for (i = 0; i < nl; i++)
        ui_text(s, x + 10, y + 128 + i * 19, 18,
                selected ? COL_TEXT : COL_DIM, lines[i]);
}

static void draw_grid(SDL_Surface *s) {
    char buf[128];
    char page_text[64];
    int i, page, pages, start;
    draw_bg(s);
    ui_text(s, 36, 14, 42, COL_TEXT, "SaberShelf");
    snprintf(buf, sizeof(buf), "by %s  -  v%s", SS_AUTHOR, SS_VERSION);
    ui_text(s, 330, 26, 18, COL_DIM, buf);
    snprintf(buf, sizeof(buf), "%d GAMES", g_count);
    ui_text(s, 1210 - (int)strlen(buf) * 7, 22, 26, COL_TEXT, buf);

    /* filter tabs as Wii-style rounded pills */
    for (i = 0; i < 6; i++) {
        int x = 36 + i * 128;
        int active = g_filter == g_filters[i];
        if (active) {
            rounded_rect(s, x, 58, 118, 30, 15, COL_WII_BLUE);
            ui_text(s, x + 12, 64, 18, COL_ON_ACCENT, g_filter_names[i]);
        } else {
            rounded_frame(s, x, 58, 118, 30, 15, 2, COL_EDGE, COL_BTN);
            ui_text(s, x + 12, 64, 18, COL_TEXT, g_filter_names[i]);
        }
    }

    if (g_map_count == 0) {
        ui_text(s, 440, 320, 26, COL_TEXT, "No games in this view");
        ui_text(s, 400, 360, 18, COL_DIM,
                "Press Triangle to rescan the console");
    }

    page = ss_page_of(g_sel);
    pages = ss_page_count(g_map_count);
    start = page * ss_page_size();
    for (i = 0; i < ss_page_size() && start + i < g_map_count; i++)
        draw_tile(s, i, &g_entries[g_map[start + i]], start + i == g_sel);

    page_text[0] = 0;
    if (pages > 0) {
        snprintf(page_text, sizeof(page_text), "PAGE %d/%d  -  %d/%d",
                 page + 1, pages, g_sel + 1, g_map_count);
    }
    draw_bottom_bar(s,
                    "X: Details  L1/R1: Page  L2/R2: Filter  Triangle: Rescan",
                    page_text);
    if (g_exit_hold_since) {
        ui_text(s, 470, 624, 18, COL_ACCENT,
                "Keep holding START+SELECT to exit");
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
    draw_bg(s);
    /* Wii channel preview: one big white rounded panel */
    rounded_rect(s, 44, 108, 1200, 504, 20, COL_SHADOW);
    rounded_frame(s, 40, 104, 1200, 504, 20, 2, COL_EDGE, COL_PANEL);

    nl = wrap_text(e->title, 52, lines, 2);
    for (i = 0; i < nl; i++)
        ui_text(s, 72, 126 + i * 32, 26, COL_TEXT, lines[i]);

    /* big channel art, framed; placeholder matches the same box */
    rounded_rect(s, 70, 198, SS_COVER_W * 2 + 4, SS_COVER_H * 2 + 4, 10,
                 COL_FRAME);
    if (e->art[0]) cover = ss_cover_get(e->art);
    if (cover) {
        SDL_Rect dst = { 72, 200, SS_COVER_W * 2, SS_COVER_H * 2 };
        SDL_BlitScaled(cover, NULL, s, &dst);
    } else {
        const char *sys = ss_system_name(e->system);
        ui_rect(s, 72, 200, SS_COVER_W * 2, SS_COVER_H * 2, COL_PLACEHOLD);
        speckle(s, 72, 200, SS_COVER_W * 2, SS_COVER_H * 2);
        ui_text(s, 72 + SS_COVER_W - (int)strlen(sys) * 10, 268, 26,
                COL_DIM, sys);
        ui_text(s, 72 + SS_COVER_W - 40, 308, 18, COL_FAINT, "NO COVER");
    }

    y = 200;
    snprintf(buf, sizeof(buf), "SYSTEM   %s", ss_system_name(e->system));
    ui_text(s, 520, y, 18, COL_TEXT, buf); y += 30;
    snprintf(buf, sizeof(buf), "TYPE     %s", kind_name(e->kind));
    ui_text(s, 520, y, 18, COL_TEXT, buf); y += 30;
    if (e->id[0]) {
        snprintf(buf, sizeof(buf), "TITLE ID %s", e->id);
        ui_text(s, 520, y, 18, COL_TEXT, buf); y += 30;
    }
    if (e->kind == SS_KIND_INSTALLED) {
        snprintf(buf, sizeof(buf), "EBOOT    %s",
                 e->has_eboot ? "present" : "MISSING - data-only install");
        ui_text(s, 520, y, 18, e->has_eboot ? COL_TEXT : COL_BAD, buf); y += 30;
    }
    y += 6;
    ui_text(s, 520, y, 18, COL_DIM, "PATH"); y += 24;
    nl = wrap_text(e->path, 62, lines, 4);
    for (i = 0; i < nl; i++) {
        ui_text(s, 520, y, 18, COL_TEXT, lines[i]);
        y += 24;
    }
    y += 10;
    if (!exists) {
        ui_text(s, 520, y, 18, COL_BAD,
                "NOT FOUND ON DISK - the library changed; rescan with Triangle");
    } else {
        ui_text(s, 520, y, 18, COL_GOOD, "READY");
    }

    /* Wii-ish Start button affordance (X still does the launch) */
    if (exists) {
        rounded_rect(s, 523, 499, 234, 58, 29, COL_WII_DARK);
        rounded_rect(s, 520, 496, 234, 58, 29, COL_WII_BLUE);
        rounded_rect(s, 526, 501, 222, 24, 12, COL_WII_PALE);
        ui_text(s, 520 + 117 - 30, 514, 26, COL_ON_ACCENT, "Start");
        ui_text(s, 772, 516, 18, COL_DIM, "(X)");
    }

    if (g_detail_msg[0]) {
        ui_text(s, 72, 574, 18, g_detail_msg_bad ? COL_BAD : COL_GOOD,
                g_detail_msg);
    }
    draw_bottom_bar(s, exists ? "X: Launch  O: Back" : "O: Back", NULL);
}

static void draw_message(SDL_Surface *s, const char *big, const char *small) {
    draw_bg(s);
    rounded_rect(s, 343, 268, 600, 168, 20, COL_SHADOW);
    rounded_frame(s, 340, 264, 600, 168, 20, 2, COL_EDGE, COL_PANEL);
    ui_text(s, 640 - (int)strlen(big) * 10, 306, 42, COL_TEXT, big);
    if (small)
        ui_text(s, 640 - (int)strlen(small) * 7 / 2, 366, 18, COL_DIM, small);
    rounded_rect(s, 590, 402, 100, 8, 4, COL_WII_BLUE);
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
    ss_covers_shutdown();
    ioPadEnd();
    ui_font_close();
    display_close();
    runtime_shutdown();
    SDL_Quit();
    if (g_log) fclose(g_log);
    return 0;
}
