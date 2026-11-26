#include "scan.h"
#include "sfo.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* Per-folder name list cap: Rich's biggest folder (PSPISO) holds
 * ~45 files; 2048 leaves huge headroom while bounding memory on a
 * pathological folder. Hitting the cap is reported, not silent. */
#define SS_FOLDER_MAX 2048
#define SS_NAME_MAX 256

typedef struct {
    SsEntry *out;
    int max;
    int n;
    SsScanStats *stats;
} ScanCtx;

static int path_join(char *dst, size_t size, const char *a, const char *b) {
    return snprintf(dst, size, "%s/%s", a, b) >= (int)size ? -1 : 0;
}

static int is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static int file_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && !S_ISDIR(st.st_mode);
}

static int add_entry(ScanCtx *ctx, const SsEntry *e) {
    if (ctx->n >= ctx->max) {
        ctx->stats->capped = 1;
        return -1;
    }
    ctx->out[ctx->n++] = *e;
    return 0;
}

/* Read a directory's entry names (files and dirs, dotfiles
 * skipped) into a malloc'd array. Returns count or -1. */
static int list_names(const char *dir, char (*names)[SS_NAME_MAX], int max) {
    DIR *d = opendir(dir);
    struct dirent *de;
    int n = 0;
    if (!d) return -1;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') continue;
        if (strlen(de->d_name) >= SS_NAME_MAX) continue;
        if (n >= max) { closedir(d); return -2; } /* capped */
        strcpy(names[n], de->d_name);
        n++;
    }
    closedir(d);
    return n;
}

typedef char SsName[SS_NAME_MAX];
static SsName *alloc_names(int count) {
    return (SsName *)malloc(sizeof(SsName) * (size_t)count);
}

/* ---------- installed apps: <root>/game/<dir> ---------- */

static void scan_installed(ScanCtx *ctx, const char *game_root) {
    char (*names)[SS_NAME_MAX] = alloc_names(SS_FOLDER_MAX);
    int i, count;
    if (!names) return;
    count = list_names(game_root, names, SS_FOLDER_MAX);
    if (count == -2) { ctx->stats->capped = 1; count = SS_FOLDER_MAX; }
    if (count < 0) { free(names); return; }
    for (i = 0; i < count; i++) {
        char dir[SS_PATH_MAX], sfo[SS_PATH_MAX], icon[SS_PATH_MAX],
             eboot[SS_PATH_MAX];
        char tid[SS_ID_MAX], ver[16], title[SS_TITLE_MAX];
        SsEntry e;
        if (path_join(dir, sizeof(dir), game_root, names[i])) continue;
        if (!is_dir(dir)) continue;
        if (path_join(sfo, sizeof(sfo), dir, "PARAM.SFO")) continue;
        if (ss_sfo_read_file(sfo, tid, sizeof(tid), ver, sizeof(ver),
                             title, sizeof(title)) != 0) {
            ctx->stats->skipped_sfo++;
            continue; /* missing/corrupt SFO: skip, never crash */
        }
        memset(&e, 0, sizeof(e));
        if (title[0]) snprintf(e.title, sizeof(e.title), "%s", title);
        else ss_clean_title(names[i], e.title, sizeof(e.title));
        snprintf(e.path, sizeof(e.path), "%s", dir);
        if (tid[0]) snprintf(e.id, sizeof(e.id), "%s", tid);
        else snprintf(e.id, sizeof(e.id), "%s", names[i]);
        if (!path_join(icon, sizeof(icon), dir, "ICON0.PNG") &&
            file_exists(icon))
            snprintf(e.art, sizeof(e.art), "%s", icon);
        if (!path_join(eboot, sizeof(eboot), dir, "USRDIR/EBOOT.BIN") &&
            file_exists(eboot))
            e.has_eboot = 1;
        e.system = SS_SYS_PS3;
        e.kind = SS_KIND_INSTALLED;
        add_entry(ctx, &e);
    }
    free(names);
}

/* ---------- JB game folders: <root>/GAMES/<dir> ---------- */

static void scan_game_folders(ScanCtx *ctx, const char *games_root) {
    char (*names)[SS_NAME_MAX] = alloc_names(SS_FOLDER_MAX);
    int i, count;
    if (!names) return;
    count = list_names(games_root, names, SS_FOLDER_MAX);
    if (count == -2) { ctx->stats->capped = 1; count = SS_FOLDER_MAX; }
    if (count < 0) { free(names); return; }
    for (i = 0; i < count; i++) {
        char dir[SS_PATH_MAX], sub[SS_PATH_MAX], sfo[SS_PATH_MAX],
             icon[SS_PATH_MAX], eboot[SS_PATH_MAX];
        char tid[SS_ID_MAX], ver[16], title[SS_TITLE_MAX];
        SsEntry e;
        if (path_join(dir, sizeof(dir), games_root, names[i])) continue;
        if (!is_dir(dir)) continue;
        memset(&e, 0, sizeof(e));
        ss_clean_title(names[i], e.title, sizeof(e.title));
        /* A JB folder's real title/icon live in PS3_GAME/. */
        if (!path_join(sub, sizeof(sub), dir, "PS3_GAME")) {
            if (!path_join(sfo, sizeof(sfo), sub, "PARAM.SFO") &&
                ss_sfo_read_file(sfo, tid, sizeof(tid), ver, sizeof(ver),
                                 title, sizeof(title)) == 0 && title[0])
                snprintf(e.title, sizeof(e.title), "%s", title);
            if (!path_join(icon, sizeof(icon), sub, "ICON0.PNG") &&
                file_exists(icon))
                snprintf(e.art, sizeof(e.art), "%s", icon);
            if (!path_join(eboot, sizeof(eboot), sub, "USRDIR/EBOOT.BIN") &&
                file_exists(eboot))
                e.has_eboot = 1;
        }
        snprintf(e.path, sizeof(e.path), "%s", dir);
        e.system = SS_SYS_PS3;
        e.kind = SS_KIND_FOLDER;
        add_entry(ctx, &e);
    }
    free(names);
}

/* ---------- image folders: PS3ISO/PS2ISO/PSXISO/PSPISO ---------- */

/* Find cover art for a file entry: a .jpg/.png sharing the file's
 * exact stem in the same folder (the layout webMAN itself uses). */
static void find_art(const char *dir, const char *file_name,
                     char (*names)[SS_NAME_MAX], int count,
                     char *art, size_t art_size) {
    char stem[SS_NAME_MAX];
    int i;
    art[0] = 0;
    ss_strip_ext(file_name, stem, sizeof(stem));
    for (i = 0; i < count; i++) {
        char nstem[SS_NAME_MAX];
        if (!ss_ext_is(names[i], "jpg") && !ss_ext_is(names[i], "png"))
            continue;
        ss_strip_ext(names[i], nstem, sizeof(nstem));
        if (strcmp(nstem, stem) == 0) {
            char full[SS_PATH_MAX];
            if (!path_join(full, sizeof(full), dir, names[i]))
                snprintf(art, art_size, "%s", full);
            return;
        }
    }
}

static void scan_image_folder(ScanCtx *ctx, const char *dir, int system) {
    char (*names)[SS_NAME_MAX] = alloc_names(SS_FOLDER_MAX);
    int i, count;
    if (!names) return;
    count = list_names(dir, names, SS_FOLDER_MAX);
    if (count == -2) { ctx->stats->capped = 1; count = SS_FOLDER_MAX; }
    if (count < 0) { free(names); return; }
    for (i = 0; i < count; i++) {
        char full[SS_PATH_MAX], base[SS_NAME_MAX];
        SsEntry e;
        /* Mirror webMAN's gamelist: mountable files are .iso and
         * .bin. Covers (.jpg/.png), .cue/.m3u playlists, .7z
         * archives and .CONFIG sidecars are not entries. */
        if (!ss_ext_is(names[i], "iso") && !ss_ext_is(names[i], "bin"))
            continue;
        if (path_join(full, sizeof(full), dir, names[i])) continue;
        if (!file_exists(full)) continue;
        memset(&e, 0, sizeof(e));
        ss_strip_ext(names[i], base, sizeof(base));
        ss_clean_title(base, e.title, sizeof(e.title));
        snprintf(e.path, sizeof(e.path), "%s", full);
        find_art(dir, names[i], names, count, e.art, sizeof(e.art));
        e.system = system;
        e.kind = SS_KIND_IMAGE;
        add_entry(ctx, &e);
    }
    free(names);
}

/* ---------- ROM folders: <root>/ROMS[/<sub>] ---------- */

static int is_rom_file(const char *name) {
    return ss_ext_is(name, "z64") || ss_ext_is(name, "n64") ||
           ss_ext_is(name, "v64") || ss_ext_is(name, "smc") ||
           ss_ext_is(name, "sfc") || ss_ext_is(name, "nes") ||
           ss_ext_is(name, "gb") || ss_ext_is(name, "gbc") ||
           ss_ext_is(name, "gba") || ss_ext_is(name, "md") ||
           ss_ext_is(name, "gen") || ss_ext_is(name, "sms") ||
           ss_ext_is(name, "gg");
}

static void scan_rom_dir_depth(ScanCtx *ctx, const char *dir, int depth) {
    char (*names)[SS_NAME_MAX] = alloc_names(SS_FOLDER_MAX);
    int i, count;
    if (!names) return;
    count = list_names(dir, names, SS_FOLDER_MAX);
    if (count == -2) { ctx->stats->capped = 1; count = SS_FOLDER_MAX; }
    if (count < 0) { free(names); return; }
    for (i = 0; i < count; i++) {
        char full[SS_PATH_MAX], base[SS_NAME_MAX];
        SsEntry e;
        if (path_join(full, sizeof(full), dir, names[i])) continue;
        if (is_dir(full)) {
            if (depth < 4) scan_rom_dir_depth(ctx, full, depth + 1);
            continue;
        }
        if (!is_rom_file(names[i])) continue;
        memset(&e, 0, sizeof(e));
        ss_strip_ext(names[i], base, sizeof(base));
        ss_clean_title(base, e.title, sizeof(e.title));
        snprintf(e.path, sizeof(e.path), "%s", full);
        e.system = SS_SYS_N64;
        e.kind = SS_KIND_IMAGE;
        add_entry(ctx, &e);
    }
    free(names);
}

/* ---------- one device root ---------- */

static void scan_root(ScanCtx *ctx, const char *root) {
    char p[SS_PATH_MAX];
    if (!path_join(p, sizeof(p), root, "game")) scan_installed(ctx, p);
    if (!path_join(p, sizeof(p), root, "GAMES")) scan_game_folders(ctx, p);
    if (!path_join(p, sizeof(p), root, "GAMEZ")) scan_game_folders(ctx, p);
    if (!path_join(p, sizeof(p), root, "PS3ISO")) scan_image_folder(ctx, p, SS_SYS_PS3);
    if (!path_join(p, sizeof(p), root, "PS2ISO")) scan_image_folder(ctx, p, SS_SYS_PS2);
    if (!path_join(p, sizeof(p), root, "PSXISO")) scan_image_folder(ctx, p, SS_SYS_PS1);
    if (!path_join(p, sizeof(p), root, "PSPISO")) scan_image_folder(ctx, p, SS_SYS_PSP);
    if (!path_join(p, sizeof(p), root, "ROMS")) scan_rom_dir_depth(ctx, p, 0);
}

int ss_scan_all(const char *hdd_root, const char *usb_parent,
                SsEntry *out, int max, SsScanStats *stats) {
    ScanCtx ctx;
    SsScanStats local_stats;
    int i;
    if (!hdd_root || !out || max <= 0) return -1;
    if (!stats) stats = &local_stats;
    memset(stats, 0, sizeof(*stats));
    ctx.out = out;
    ctx.max = max;
    ctx.n = 0;
    ctx.stats = stats;
    scan_root(&ctx, hdd_root);
    if (usb_parent) {
        /* dev_usb000..dev_usb007: only roots that open contribute.
         * USB game/ installs are not a thing; ISO/ROM folders are. */
        for (i = 0; i < 8; i++) {
            char dev[64], p[SS_PATH_MAX];
            DIR *probe;
            snprintf(dev, sizeof(dev), "%s/dev_usb00%d", usb_parent, i);
            probe = opendir(dev);
            if (!probe) continue;
            closedir(probe);
            if (!path_join(p, sizeof(p), dev, "PS3ISO")) scan_image_folder(&ctx, p, SS_SYS_PS3);
            if (!path_join(p, sizeof(p), dev, "PS2ISO")) scan_image_folder(&ctx, p, SS_SYS_PS2);
            if (!path_join(p, sizeof(p), dev, "PSXISO")) scan_image_folder(&ctx, p, SS_SYS_PS1);
            if (!path_join(p, sizeof(p), dev, "PSPISO")) scan_image_folder(&ctx, p, SS_SYS_PSP);
            if (!path_join(p, sizeof(p), dev, "GAMES")) scan_game_folders(&ctx, p);
            if (!path_join(p, sizeof(p), dev, "ROMS")) scan_rom_dir_depth(&ctx, p, 0);
        }
    }
    stats->folders_seen = ctx.n;
    return ctx.n;
}
