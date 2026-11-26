#ifndef SS_SHELF_H
#define SS_SHELF_H
#include <stddef.h>

/* SaberShelf core logic: pure, host-testable. No SDL, no PS3 calls.
 * The scanner (scan.c) fills SsEntry lists using these helpers; the
 * UI (main.c) navigates them with the grid math below; weblaunch.c
 * turns an entry into webMAN URLs with the encoder here. */

#define SS_MAX_ENTRIES 1024
#define SS_TITLE_MAX   192
#define SS_PATH_MAX    512
#define SS_ID_MAX      40

enum SsSystem {
    SS_SYS_PS3 = 0,
    SS_SYS_PS2,
    SS_SYS_PS1,
    SS_SYS_PSP,
    SS_SYS_N64,
    SS_SYS_COUNT
};

enum SsKind {
    SS_KIND_INSTALLED = 0, /* /dev_hdd0/game/<dir>: launch its EBOOT */
    SS_KIND_FOLDER,        /* JB folder (GAMES/GAMEZ): webMAN mount */
    SS_KIND_IMAGE          /* .iso/.bin/rom file: webMAN mount */
};

typedef struct {
    char title[SS_TITLE_MAX]; /* display title (cleaned) */
    char path[SS_PATH_MAX];   /* folder (installed/JB) or file (image) */
    char art[SS_PATH_MAX];    /* cover/icon file path, "" when none */
    char id[SS_ID_MAX];       /* TITLE_ID for installed, else "" */
    int system;               /* enum SsSystem */
    int kind;                 /* enum SsKind */
    int has_eboot;            /* installed/JB: USRDIR/EBOOT.BIN seen */
} SsEntry;

const char *ss_system_name(int system); /* "PS3", "PS2", ... */

/* Case-insensitive "name ends with .ext" (ext given without dot). */
int ss_ext_is(const char *name, const char *ext);

/* Turn a raw file/folder base name (no extension handling - the
 * caller strips it) into a display title: underscores become
 * spaces, whitespace collapses, trailing release-tag groups like
 * "(USA)", "(En,Ja)", "[NTSC]", "(English v1.01)" and a trailing
 * " v1.2" version token are stripped. Conservative: anything not
 * clearly a tag is kept, and an all-tag name falls back to the
 * input. Always NUL-terminates when out_size > 0. */
void ss_clean_title(const char *raw, char *out, size_t out_size);

/* Split "name.ext" -> "name" (drops the last extension). */
void ss_strip_ext(const char *name, char *out, size_t out_size);

/* ---- cache (USRDIR/library.txt) ---- */
/* Tab-separated, backslash-escaped, one entry per line behind a
 * versioned header. Save returns 0 on success. Load returns the
 * entry count (>= 0) or -1 when the file is missing/unreadable or
 * the header does not match; malformed lines are skipped, never
 * fatal, and embedded counts are clamped to max. */
int ss_cache_save(const char *path, const SsEntry *e, int n);
int ss_cache_load(const char *path, SsEntry *e, int max);

/* ---- UI state (USRDIR/state.txt) ---- */
int ss_state_save(const char *path, int filter, const char *sel_path);
int ss_state_load(const char *path, int *filter, char *sel_path, size_t sel_size);

/* ---- grid math (4 columns x 3 rows per page) ---- */
#define SS_COLS 4
#define SS_ROWS 3
int ss_page_size(void);
int ss_page_count(int n);          /* 0 entries -> 0 pages */
int ss_page_of(int sel);           /* page holding index sel */
/* Move a selection by dx/dy cells within n entries. Returns the
 * new index, or -1 when n <= 0. Horizontal moves never wrap to
 * another row; vertical moves clamp onto the last entry. */
int ss_move(int sel, int dx, int dy, int n);

/* ---- filtering / sorting ---- */
#define SS_FILTER_ALL (-1)
int ss_filter_match(const SsEntry *e, int filter);
/* Fill map[] with the indices of entries matching filter, in list
 * order; returns how many (capped at map_max). */
int ss_filter_map(const SsEntry *list, int n, int filter, int *map, int map_max);
/* Sort by title (ASCII case-insensitive), ties broken by path. */
void ss_sort_entries(SsEntry *e, int n);

/* ---- webMAN URLs ---- */
/* Form-style path encoding exactly as webMAN's own gamelist.js
 * emits it: space -> '+', '+' -> %2B, '\'' -> %27, '%' -> %25,
 * other unsafe bytes -> %XX; '/', alphanumerics and -._~()[] stay
 * literal. Returns 0 on success, -1 when out is too small. */
int ss_url_encode_path(const char *in, char *out, size_t out_size);
/* "http://127.0.0.1/mount.ps3" + encoded path. */
int ss_webman_mount_url(const char *path, char *out, size_t out_size);
#define SS_WEBMAN_PLAY_URL "http://127.0.0.1/play.ps3"

/* stat()-based existence check used before launching a possibly
 * stale (cached) entry: the path itself must still be there, and
 * for installed/JB entries with has_eboot set, the EBOOT must be
 * there too. Returns 1 when launchable-looking, 0 otherwise. */
int ss_entry_exists(const SsEntry *e);

#endif
