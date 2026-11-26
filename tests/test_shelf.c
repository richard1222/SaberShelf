/* Host tests for SaberShelf core + scanner.
 * Usage: test_shelf <fixture-root> <tmp-dir>
 * Fixtures are built by tests/make_fixtures.py. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "shelf.h"
#include "scan.h"
#include "sfo.h"

static int g_fail, g_pass;
#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, msg); } \
} while (0)
#define CHECK_STR(got, want, msg) do { \
    if (strcmp((got), (want)) == 0) { g_pass++; } \
    else { g_fail++; printf("FAIL %s:%d: %s\n  got:  [%s]\n  want: [%s]\n", \
                            __FILE__, __LINE__, msg, (got), (want)); } \
} while (0)

static char g_hdd[256];
static SsEntry g_list[SS_MAX_ENTRIES];
static int g_n;

static const SsEntry *find_by_path_suffix(const char *suffix) {
    int i;
    size_t ls = strlen(suffix);
    for (i = 0; i < g_n; i++) {
        size_t lp = strlen(g_list[i].path);
        if (lp >= ls && strcmp(g_list[i].path + lp - ls, suffix) == 0)
            return &g_list[i];
    }
    return NULL;
}

static int count_system(int sys) {
    int i, n = 0;
    for (i = 0; i < g_n; i++) if (g_list[i].system == sys) n++;
    return n;
}

static void test_sfo_direct(const char *tmp) {
    char path[512], tid[64], ver[32], title[256];
    snprintf(path, sizeof(path), "%s/game/BLUS30377/PARAM.SFO", g_hdd);
    CHECK(ss_sfo_read_file(path, tid, sizeof(tid), ver, sizeof(ver),
                           title, sizeof(title)) == 0, "sfo parses");
    CHECK_STR(tid, "BLUS30377", "sfo title id");
    CHECK_STR(ver, "01.00", "sfo app ver");
    CHECK_STR(title, "Call of Duty: Modern Warfare 2", "sfo title");
    snprintf(path, sizeof(path), "%s/game/CORRUPT01/PARAM.SFO", g_hdd);
    CHECK(ss_sfo_read_file(path, tid, sizeof(tid), ver, sizeof(ver),
                           title, sizeof(title)) != 0, "corrupt sfo rejected");
    snprintf(path, sizeof(path), "%s/game/TRUNC0001/PARAM.SFO", g_hdd);
    CHECK(ss_sfo_read_file(path, tid, sizeof(tid), ver, sizeof(ver),
                           title, sizeof(title)) != 0, "truncated sfo rejected");
    (void)tmp;
}

static void test_scan(void) {
    SsScanStats st;
    const SsEntry *e;
    g_n = ss_scan_all(g_hdd, NULL, g_list, SS_MAX_ENTRIES, &st);
    CHECK(g_n == 23, "total entry count is 23");
    if (g_n != 23) printf("  (got %d)\n", g_n);
    CHECK(st.skipped_sfo == 3, "3 SFO folders skipped");
    CHECK(count_system(SS_SYS_PS3) == 7, "7 PS3 entries (5 installed + 2 JB)");
    CHECK(count_system(SS_SYS_PS2) == 7, "7 PS2 entries");
    CHECK(count_system(SS_SYS_PS1) == 3, "3 PS1 entries");
    CHECK(count_system(SS_SYS_PSP) == 3, "3 PSP entries");
    CHECK(count_system(SS_SYS_N64) == 3, "3 N64 entries");

    e = find_by_path_suffix("/game/BLUS30377");
    CHECK(e != NULL, "MW2 installed present");
    if (e) {
        CHECK_STR(e->title, "Call of Duty: Modern Warfare 2", "MW2 title from SFO");
        CHECK_STR(e->id, "BLUS30377", "MW2 id");
        CHECK(e->kind == SS_KIND_INSTALLED, "MW2 kind installed");
        CHECK(e->has_eboot == 1, "MW2 has eboot");
        CHECK(strstr(e->art, "ICON0.PNG") != NULL, "MW2 art is ICON0");
    }
    e = find_by_path_suffix("/game/BLUS31197DATA");
    CHECK(e && e->has_eboot == 0, "data install has no eboot");
    e = find_by_path_suffix("/game/NOICON001");
    CHECK(e && e->art[0] == 0, "no-icon game has empty art");
    e = find_by_path_suffix("/game/NOTITLE01");
    CHECK(e != NULL, "title-less SFO still listed");
    if (e) CHECK_STR(e->title, "NOTITLE01", "title falls back to dir name");
    CHECK(find_by_path_suffix("/game/NOSFO0001") == NULL, "no-SFO folder absent");
    CHECK(find_by_path_suffix("/game/CORRUPT01") == NULL, "corrupt-SFO folder absent");

    e = find_by_path_suffix("/GAMES/Gran Turismo 6 (USA) (En,Ja,Fr)");
    CHECK(e != NULL, "GT6 folder present");
    if (e) {
        CHECK(e->kind == SS_KIND_FOLDER, "GT6 kind folder");
        CHECK(strncmp(e->title, "Gran Turismo", 12) == 0, "GT6 title from SFO");
        CHECK(strstr(e->art, "PS3_GAME/ICON0.PNG") != NULL, "GT6 art");
        CHECK(e->has_eboot == 1, "GT6 has eboot");
    }
    e = find_by_path_suffix("/GAMES/Deadly Premonition - The Director's Cut (USA)");
    CHECK(e != NULL, "Deadly Premonition present");
    if (e) CHECK_STR(e->title, "Deadly Premonition - The Director's Cut",
                      "folder title cleaned, prose kept");

    e = find_by_path_suffix("/PS2ISO/Manhunt 2 (USA) UNCENSORED.iso");
    CHECK(e != NULL, "Manhunt present");
    if (e) {
        CHECK_STR(e->title, "Manhunt 2 (USA) UNCENSORED", "Manhunt title");
        CHECK(strstr(e->art, ".jpg") != NULL, "Manhunt art is the jpg cover");
    }
    e = find_by_path_suffix("/PS2ISO/Ar tonelico II - Melody of Metafalica (USA) (En,Ja).iso");
    CHECK(e != NULL, "Ar tonelico present");
    if (e) {
        CHECK_STR(e->title, "Ar tonelico II - Melody of Metafalica", "tags stripped");
        CHECK(e->art[0] == 0, "Ar tonelico has no cover (7z is not art)");
    }
    CHECK(find_by_path_suffix(".7z") == NULL, "7z archive not an entry");
    CHECK(find_by_path_suffix(".cue") == NULL, "cue not an entry");
    CHECK(find_by_path_suffix(".m3u") == NULL, "m3u not an entry");
    CHECK(find_by_path_suffix(".CONFIG") == NULL, "CONFIG sidecar not an entry");
    e = find_by_path_suffix("/PS2ISO/Ys III - Wanderers from Ys (Japan).bin");
    CHECK(e != NULL, "Ys III bin present");
    if (e) CHECK_STR(e->title, "Ys III - Wanderers from Ys", "Ys title");
    e = find_by_path_suffix("/PS2ISO/Game (Disc 1).iso");
    CHECK(e != NULL, "disc 1 present");
    if (e) CHECK_STR(e->title, "Game (Disc 1)", "disc tag kept");
    e = find_by_path_suffix("/PS2ISO/Game (Disc 2).iso");
    if (e) CHECK_STR(e->title, "Game (Disc 2)", "disc 2 distinct");

    e = find_by_path_suffix("/PSXISO/Resident Evil - The Prison v1.2.bin");
    CHECK(e != NULL, "RE Prison present");
    if (e) {
        CHECK_STR(e->title, "Resident Evil - The Prison", "version token stripped");
        CHECK(strstr(e->art, ".jpg") != NULL, "RE Prison art");
    }
    CHECK(find_by_path_suffix("(Track 1).bin") != NULL, "track 1 present");
    CHECK(find_by_path_suffix("(Track 2).bin") != NULL, "track 2 present");

    e = find_by_path_suffix("/PSPISO/Hatsune Miku - Project Diva (English v1.01)[Emulator Only].iso");
    CHECK(e != NULL, "Project Diva present");
    if (e) {
        CHECK_STR(e->title, "Hatsune Miku - Project Diva", "diva title cleaned");
        CHECK(strstr(e->art, ".png") != NULL, "diva art is png cover");
    }
    e = find_by_path_suffix("/ROMS/N64/Super Mario 64 Internal Plexus (B3313)[UAA2 Anniversary Edition].z64");
    CHECK(e != NULL, "Plexus present");
    if (e) CHECK(strstr(e->title, "[UAA2 Anniversary Edition]") != NULL,
                      "non-tag group kept");

    /* entry cap */
    {
        SsEntry few[5];
        SsScanStats st2;
        int n = ss_scan_all(g_hdd, NULL, few, 5, &st2);
        CHECK(n == 5 && st2.capped == 1, "scan respects entry cap");
    }
}

static void test_clean_title(void) {
    char out[256];
    ss_clean_title("Call of Duty - World at War (USA) (En,Fr)", out, sizeof(out));
    CHECK_STR(out, "Call of Duty - World at War", "region+lang stripped");
    ss_clean_title("GTASA - A True Definitive v3.0 [NTSC]", out, sizeof(out));
    CHECK_STR(out, "GTASA - A True Definitive", "bracket tag + version stripped");
    ss_clean_title("Biohazard 1.5 (MZD Mod) Update 17-02-2023", out, sizeof(out));
    CHECK_STR(out, "Biohazard 1.5 (MZD Mod) Update 17-02-2023", "mid prose untouched");
    ss_clean_title("(USA)", out, sizeof(out));
    CHECK_STR(out, "(USA)", "all-tag falls back");
    ss_clean_title("air (English v0.9)", out, sizeof(out));
    CHECK_STR(out, "air", "english version group stripped");
    ss_clean_title("Planetarian_Chiisana_Hoshi_no_Yume (English)", out, sizeof(out));
    CHECK_STR(out, "Planetarian Chiisana Hoshi no Yume", "underscores + tag");
    ss_clean_title("Game (Director's Cut)", out, sizeof(out));
    CHECK_STR(out, "Game (Director's Cut)", "prose group kept");
    ss_clean_title("Ore no Imouto (English v1) Disc 1", out, sizeof(out));
    CHECK_STR(out, "Ore no Imouto (English v1) Disc 1", "mid group + disc kept");
    ss_clean_title("", out, sizeof(out));
    CHECK_STR(out, "", "empty stays empty");
}

static void test_cache(const char *tmp) {
    char path[512];
    SsEntry in[3], out_list[8];
    int n, i;
    snprintf(path, sizeof(path), "%s/library.txt", tmp);
    memset(in, 0, sizeof(in));
    snprintf(in[0].title, sizeof(in[0].title), "Tab\tand \\ backslash 100%%");
    snprintf(in[0].path, sizeof(in[0].path), "/dev_hdd0/PS2ISO/100%% Orange #Juice?.iso");
    snprintf(in[0].art, sizeof(in[0].art), "/dev_hdd0/PS2ISO/100%% Orange #Juice?.jpg");
    in[0].system = SS_SYS_PS2; in[0].kind = SS_KIND_IMAGE;
    snprintf(in[1].title, sizeof(in[1].title), "Plain");
    snprintf(in[1].path, sizeof(in[1].path), "/dev_hdd0/game/BLUS30377");
    snprintf(in[1].id, sizeof(in[1].id), "BLUS30377");
    in[1].system = SS_SYS_PS3; in[1].kind = SS_KIND_INSTALLED; in[1].has_eboot = 1;
    snprintf(in[2].title, sizeof(in[2].title), "Third");
    snprintf(in[2].path, sizeof(in[2].path), "/dev_usb000/PSPISO/x.iso");
    in[2].system = SS_SYS_PSP; in[2].kind = SS_KIND_IMAGE;
    CHECK(ss_cache_save(path, in, 3) == 0, "cache save ok");
    n = ss_cache_load(path, out_list, 8);
    CHECK(n == 3, "cache load count");
    if (n == 3) {
        for (i = 0; i < 3; i++) {
            CHECK_STR(out_list[i].title, in[i].title, "roundtrip title");
            CHECK_STR(out_list[i].path, in[i].path, "roundtrip path");
            CHECK_STR(out_list[i].art, in[i].art, "roundtrip art");
            CHECK_STR(out_list[i].id, in[i].id, "roundtrip id");
            CHECK(out_list[i].system == in[i].system &&
                  out_list[i].kind == in[i].kind &&
                  out_list[i].has_eboot == in[i].has_eboot, "roundtrip ints");
        }
    }
    /* corrupt variants */
    {
        FILE *f;
        char p2[512];
        snprintf(p2, sizeof(p2), "%s/garbage.txt", tmp);
        f = fopen(p2, "wb"); fputs("NOT A CACHE\n1\t2\t3\n", f); fclose(f);
        CHECK(ss_cache_load(p2, out_list, 8) == -1, "garbage header rejected");
        snprintf(p2, sizeof(p2), "%s/empty.txt", tmp);
        f = fopen(p2, "wb"); fclose(f);
        CHECK(ss_cache_load(p2, out_list, 8) == -1, "empty cache rejected");
        snprintf(p2, sizeof(p2), "%s/hdr.txt", tmp);
        f = fopen(p2, "wb");
        fputs("SSLIB\t1\t99999\n", f);            /* lying count */
        fputs("0\t0\t1\tGood\t/dev_hdd0/game/AAAA00000\t\tAAAA00000\n", f);
        fputs("9\t9\t9\tBad\t/x\t\t\n", f);        /* out-of-range ints */
        fputs("1\t2\tbad escape \\q here\t/x\t\t\n", f); /* bad escape, too few fields */
        fputs("2\t2\t0\tAlso Good\t/dev_hdd0/PS2ISO/y.bin\t\t\n", f);
        fputs("truncated line with no tabs\n", f);
        fclose(f);
        n = ss_cache_load(p2, out_list, 8);
        CHECK(n == 2, "corrupt lines skipped, good ones kept");
        if (n == 2) {
            CHECK_STR(out_list[0].title, "Good", "first good line");
            CHECK_STR(out_list[1].title, "Also Good", "second good line");
        }
        CHECK(ss_cache_load("/nonexistent/dir/library.txt", out_list, 8) == -1,
              "missing cache rejected");
    }
    /* state round-trip */
    {
        char p3[512];
        int filter = -99;
        char sel[SS_PATH_MAX];
        snprintf(p3, sizeof(p3), "%s/state.txt", tmp);
        CHECK(ss_state_save(p3, SS_SYS_PS2, "/dev_hdd0/PS2ISO/a\tb.iso") == 0,
              "state save ok");
        CHECK(ss_state_load(p3, &filter, sel, sizeof(sel)) == 0, "state load ok");
        CHECK(filter == SS_SYS_PS2, "state filter roundtrip");
        CHECK_STR(sel, "/dev_hdd0/PS2ISO/a\tb.iso", "state sel roundtrip with tab");
    }
}

static void test_grid(void) {
    /* v1.01 Wii layout: the classic 4x3 channel grid. */
    CHECK(SS_COLS == 4 && SS_ROWS == 3, "wii grid is 4 cols x 3 rows");
    CHECK(ss_page_size() == SS_COLS * SS_ROWS, "page size equals cols*rows");
    {
        int n, sel, ok = 1;
        for (n = 0; n <= 40; n++) {
            int expect = n == 0 ? 0 : (n + ss_page_size() - 1) / ss_page_size();
            if (ss_page_count(n) != expect) ok = 0;
            for (sel = 0; sel < n; sel++)
                if (ss_page_of(sel) != sel / ss_page_size()) ok = 0;
        }
        CHECK(ok, "paging consistent for 0..40 entries under wii grid");
    }
    CHECK(ss_page_size() == 12, "page size 12");
    CHECK(ss_page_count(0) == 0, "pages of 0");
    CHECK(ss_page_count(1) == 1, "pages of 1");
    CHECK(ss_page_count(12) == 1, "pages of exactly one page");
    CHECK(ss_page_count(13) == 2, "pages of 13");
    CHECK(ss_page_count(24) == 2, "pages of 24");
    CHECK(ss_page_count(25) == 3, "pages of 25");
    CHECK(ss_page_of(0) == 0 && ss_page_of(11) == 0 && ss_page_of(12) == 1,
          "page_of");
    CHECK(ss_move(0, 0, 0, 0) == -1, "move in empty list");
    CHECK(ss_move(0, 1, 0, 1) == 0, "single entry stays");
    CHECK(ss_move(0, -1, 0, 25) == 0, "left edge stays");
    CHECK(ss_move(3, 1, 0, 25) == 3, "row edge: no wrap");
    CHECK(ss_move(4, -1, 0, 25) == 4, "row start: no wrap left");
    CHECK(ss_move(0, 0, 1, 25) == 4, "down one row");
    CHECK(ss_move(4, 0, -1, 25) == 0, "up one row");
    CHECK(ss_move(22, 0, 1, 25) == 24, "down clamps to last entry");
    CHECK(ss_move(23, 0, 1, 25) == 24, "down from partial row start");
    CHECK(ss_move(24, 0, 1, 25) == 24, "down on last entry stays");
    CHECK(ss_move(24, 0, -1, 25) == 20, "up from last entry");
    CHECK(ss_move(1, 0, 1, 5) == 4, "small list down clamps");
    CHECK(ss_move(2, 1, 0, 3) == 2, "right on final entry stays");
}

static void test_urls(void) {
    char out[1024];
    CHECK(ss_url_encode_path("/dev_hdd0/PS2ISO/Manhunt 2 (USA) UNCENSORED.iso",
                             out, sizeof(out)) == 0, "encode ok");
    CHECK_STR(out, "/dev_hdd0/PS2ISO/Manhunt+2+(USA)+UNCENSORED.iso",
              "webMAN-style encoding");
    /* Cross-checked against webMAN's own gamelist.js on Rich's console. */
    CHECK(ss_url_encode_path("/dev_hdd0/PSXISO/Breath of Fire IV Uncensored v1.12a + Dengeki v1.0 + Subbed FMV v1.1.bin",
                             out, sizeof(out)) == 0, "encode bof ok");
    CHECK_STR(out, "/dev_hdd0/PSXISO/Breath+of+Fire+IV+Uncensored+v1.12a+%2B+Dengeki+v1.0+%2B+Subbed+FMV+v1.1.bin",
              "plus signs percent-encoded like webMAN");
    CHECK(ss_url_encode_path("/dev_hdd0/ROMS/N64/Conker's Bad Fur Day (Uncensored).z64",
                             out, sizeof(out)) == 0, "encode conker ok");
    CHECK_STR(out, "/dev_hdd0/ROMS/N64/Conker%27s+Bad+Fur+Day+(Uncensored).z64",
              "apostrophe encoded");
    CHECK(ss_url_encode_path("/dev_hdd0/PS2ISO/100% Orange #Juice?.iso",
                             out, sizeof(out)) == 0, "encode hostile ok");
    CHECK_STR(out, "/dev_hdd0/PS2ISO/100%25+Orange+%23Juice%3F.iso",
              "percent/hash/question encoded");
    CHECK(ss_url_encode_path("/dev_hdd0/PS2ISO/x.iso", out, 10) == -1,
          "small buffer rejected");
    CHECK(ss_webman_mount_url("/dev_hdd0/PSPISO/air (English v0.9).iso",
                              out, sizeof(out)) == 0, "mount url ok");
    CHECK_STR(out, "http://127.0.0.1/mount.ps3/dev_hdd0/PSPISO/air+(English+v0.9).iso",
              "mount url shape");
}

static void test_filter_sort_exists(void) {
    int map[SS_MAX_ENTRIES];
    int m;
    const SsEntry *e;
    m = ss_filter_map(g_list, g_n, SS_FILTER_ALL, map, SS_MAX_ENTRIES);
    CHECK(m == g_n, "filter ALL maps everything");
    m = ss_filter_map(g_list, g_n, SS_SYS_PS2, map, SS_MAX_ENTRIES);
    CHECK(m == 7, "filter PS2 maps 7");
    m = ss_filter_map(g_list, g_n, SS_SYS_N64, map, SS_MAX_ENTRIES);
    CHECK(m == 3, "filter N64 maps 3");

    ss_sort_entries(g_list, g_n);
    {
        int i, ordered = 1;
        for (i = 1; i < g_n; i++) {
            /* case-insensitive title order */
            const char *a = g_list[i - 1].title, *b = g_list[i].title;
            int j = 0, cmp = 0;
            while (a[j] && b[j]) {
                int ca = a[j] >= 'A' && a[j] <= 'Z' ? a[j] + 32 : a[j];
                int cb = b[j] >= 'A' && b[j] <= 'Z' ? b[j] + 32 : b[j];
                if (ca != cb) { cmp = ca - cb; break; }
                j++;
            }
            if (cmp > 0) ordered = 0;
        }
        CHECK(ordered, "sorted case-insensitively by title");
    }

    e = find_by_path_suffix("/game/BLUS30377");
    CHECK(e && ss_entry_exists(e) == 1, "installed with eboot exists");
    e = find_by_path_suffix("/game/BLUS31197DATA");
    CHECK(e && ss_entry_exists(e) == 1, "data install path exists");
    {
        SsEntry fake;
        memset(&fake, 0, sizeof(fake));
        snprintf(fake.path, sizeof(fake.path), "%s/game/BLUS31197DATA", g_hdd);
        fake.kind = SS_KIND_INSTALLED;
        fake.has_eboot = 1; /* claims an eboot the folder lacks */
        CHECK(ss_entry_exists(&fake) == 0, "missing eboot detected");
        snprintf(fake.path, sizeof(fake.path), "%s/game/NOPE00000", g_hdd);
        fake.has_eboot = 0;
        CHECK(ss_entry_exists(&fake) == 0, "missing folder detected");
    }
}

int main(int argc, char **argv) {
    char hdd[256];
    if (argc < 3) {
        printf("usage: test_shelf <fixture-root> <tmp-dir>\n");
        return 2;
    }
    snprintf(hdd, sizeof(hdd), "%s/hdd0", argv[1]);
    snprintf(g_hdd, sizeof(g_hdd), "%s", hdd);
    test_sfo_direct(argv[2]);
    test_scan();
    test_clean_title();
    test_cache(argv[2]);
    test_grid();
    test_urls();
    test_filter_sort_exists();
    printf("test_shelf: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
