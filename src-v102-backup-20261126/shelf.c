#include "shelf.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

const char *ss_system_name(int system) {
    switch (system) {
    case SS_SYS_PS3: return "PS3";
    case SS_SYS_PS2: return "PS2";
    case SS_SYS_PS1: return "PS1";
    case SS_SYS_PSP: return "PSP";
    case SS_SYS_N64: return "N64";
    default: return "?";
    }
}

static int ci_equal_n(const char *a, const char *b, size_t n) {
    size_t i;
    for (i = 0; i < n; i++)
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return 0;
    return 1;
}

int ss_ext_is(const char *name, const char *ext) {
    size_t nl, el;
    if (!name || !ext) return 0;
    nl = strlen(name);
    el = strlen(ext);
    if (nl < el + 1) return 0;
    if (name[nl - el - 1] != '.') return 0;
    return ci_equal_n(name + nl - el, ext, el);
}

void ss_strip_ext(const char *name, char *out, size_t out_size) {
    const char *dot;
    size_t n;
    if (!out || out_size == 0) return;
    out[0] = 0;
    if (!name) return;
    dot = strrchr(name, '.');
    n = dot ? (size_t)(dot - name) : strlen(name);
    if (n >= out_size) n = out_size - 1;
    memcpy(out, name, n);
    out[n] = 0;
}

/* ---------- title cleanup ---------- */

static int ci_starts(const char *s, const char *prefix) {
    return ci_equal_n(s, prefix, strlen(prefix));
}

/* Is the inside of a trailing (...) or [...] group a release tag?
 * Tags are region codes, language lists, video standards, version
 * or patch notes in tag form. Anything with lowercase prose in it
 * (e.g. "Director's Cut") is a real part of the name - keep it.
 * Rule: the content must look like tokens - letters/digits and
 * , . - + separators, starting with a known tag token - or be a
 * comma-separated list of short codes. */
static int group_is_tag(const char *s, size_t len) {
    char buf[96];
    size_t i;
    if (len == 0 || len >= sizeof(buf)) return 0;
    memcpy(buf, s, len);
    buf[len] = 0;
    /* Known leading tokens. */
    static const char *const tags[] = {
        "usa", "us", "eur", "europe", "japan", "jpn", "ntsc", "pal",
        "en", "ja", "fr", "de", "es", "it", "english", "eng",
        "v", "rev", "beta", "alpha", "emulator only", "uncensored",
        "patched", "hack", "mod", "en,ja", "english patched",
        NULL
    };
    for (i = 0; tags[i]; i++) {
        size_t tl = strlen(tags[i]);
        if (len >= tl && ci_equal_n(buf, tags[i], tl)) {
            char c = buf[tl];
            if (c == 0 || c == ',' || c == ' ' || c == '-' ||
                (tags[i][0] == 'v' && isdigit((unsigned char)c)))
                return 1;
        }
    }
    /* Comma-separated short codes, e.g. "En,Fr,De,Es,It,Nl". */
    if (strchr(buf, ',')) {
        int ok = 1, tok = 0;
        for (i = 0; ; i++) {
            char c = buf[i];
            if (c == ',' || c == 0) {
                if (tok == 0 || tok > 3) { ok = 0; break; }
                tok = 0;
                if (c == 0) break;
            } else if (isalpha((unsigned char)c)) {
                tok++;
            } else { ok = 0; break; }
        }
        if (ok) return 1;
    }
    return 0;
}

void ss_clean_title(const char *raw, char *out, size_t out_size) {
    char buf[SS_TITLE_MAX * 2];
    size_t i, n = 0;
    if (!out || out_size == 0) return;
    out[0] = 0;
    if (!raw) return;
    /* Underscores to spaces, collapse whitespace, trim. */
    for (i = 0; raw[i] && n + 1 < sizeof(buf); i++) {
        char c = raw[i] == '_' ? ' ' : raw[i];
        if (c == ' ' || c == '\t') {
            if (n == 0 || buf[n - 1] == ' ') continue;
        }
        buf[n++] = c;
    }
    while (n > 0 && buf[n - 1] == ' ') n--;
    buf[n] = 0;
    /* Repeatedly strip trailing tag groups: "... (USA) [NTSC]". */
    for (;;) {
        size_t end = strlen(buf), open = (size_t)-1, j;
        char closer;
        if (end == 0) break;
        closer = buf[end - 1];
        if (closer != ')' && closer != ']') break;
        for (j = end - 1; j-- > 0;) {
            if (buf[j] == (closer == ')' ? '(' : '[')) { open = j; break; }
            if (buf[j] == ')' || buf[j] == ']') break; /* unbalanced */
        }
        if (open == (size_t)-1) break;
        if (!group_is_tag(buf + open + 1, end - open - 2)) break;
        n = open;
        while (n > 0 && buf[n - 1] == ' ') n--;
        buf[n] = 0;
        if (n == 0) break; /* never strip to nothing */
    }
    /* Strip a trailing version token: " v1.2", " v1.021", " V2". */
    {
        size_t len = strlen(buf), sp = len;
        while (sp > 0 && buf[sp - 1] != ' ') sp--;
        if (sp > 0 && sp < len) {
            const char *tok = buf + sp;
            if ((tok[0] == 'v' || tok[0] == 'V') &&
                isdigit((unsigned char)tok[1])) {
                size_t k;
                int ok = 1;
                for (k = 1; tok[k]; k++)
                    if (!isdigit((unsigned char)tok[k]) && tok[k] != '.') { ok = 0; break; }
                if (ok && sp > 1) { /* keep something before it */
                    buf[sp - 1] = 0;
                }
            }
        }
        (void)ci_starts;
    }
    if (buf[0] == 0) { /* all-tag name: fall back to the raw text */
        snprintf(buf, sizeof(buf), "%s", raw);
    }
    snprintf(out, out_size, "%s", buf);
}

/* ---------- cache ---------- */

static int escape_into(const char *in, char *out, size_t out_size, size_t *used) {
    size_t n = *used, i;
    for (i = 0; in[i]; i++) {
        char c = in[i], e0 = 0, e1 = 0;
        if (c == '\\') { e0 = '\\'; e1 = '\\'; }
        else if (c == '\t') { e0 = '\\'; e1 = 't'; }
        else if (c == '\n') { e0 = '\\'; e1 = 'n'; }
        else if (c == '\r') { e0 = '\\'; e1 = 'r'; }
        if (e0) {
            if (n + 2 >= out_size) return -1;
            out[n++] = e0; out[n++] = e1;
        } else {
            if (n + 1 >= out_size) return -1;
            out[n++] = c;
        }
    }
    *used = n;
    return 0;
}

int ss_cache_save(const char *path, const SsEntry *e, int n) {
    FILE *f;
    int i;
    if (!path || !e || n < 0) return -1;
    f = fopen(path, "wb");
    if (!f) return -1;
    fprintf(f, "SSLIB\t1\t%d\n", n);
    for (i = 0; i < n; i++) {
        char line[4096];
        size_t used = 0;
        int ok = 1;
        line[0] = 0;
        if (snprintf(line, sizeof(line), "%d\t%d\t%d\t", e[i].system,
                     e[i].kind, e[i].has_eboot) >= (int)sizeof(line))
            ok = 0;
        used = strlen(line);
        if (ok && escape_into(e[i].title, line, sizeof(line), &used)) ok = 0;
        if (ok) { if (used + 1 >= sizeof(line)) ok = 0; else line[used++] = '\t'; }
        if (ok && escape_into(e[i].path, line, sizeof(line), &used)) ok = 0;
        if (ok) { if (used + 1 >= sizeof(line)) ok = 0; else line[used++] = '\t'; }
        if (ok && escape_into(e[i].art, line, sizeof(line), &used)) ok = 0;
        if (ok) { if (used + 1 >= sizeof(line)) ok = 0; else line[used++] = '\t'; }
        if (ok && escape_into(e[i].id, line, sizeof(line), &used)) ok = 0;
        if (!ok) { fclose(f); return -1; }
        line[used] = 0;
        fprintf(f, "%s\n", line);
    }
    if (fclose(f) != 0) return -1;
    return 0;
}

/* Unescape one field in place; -1 on a bad escape sequence. */
static int unescape_field(char *s) {
    char *r = s, *w = s;
    while (*r) {
        if (*r == '\\') {
            r++;
            if (*r == '\\') *w++ = '\\';
            else if (*r == 't') *w++ = '\t';
            else if (*r == 'n') *w++ = '\n';
            else if (*r == 'r') *w++ = '\r';
            else return -1;
            r++;
        } else {
            *w++ = *r++;
        }
    }
    *w = 0;
    return 0;
}

static int parse_int_field(const char *s, long lo, long hi, int *out) {
    char *end;
    long v;
    if (!s || !*s) return -1;
    v = strtol(s, &end, 10);
    if (*end != 0 || v < lo || v > hi) return -1;
    *out = (int)v;
    return 0;
}

int ss_cache_load(const char *path, SsEntry *e, int max) {
    FILE *f;
    char line[4096];
    int n = 0;
    if (!path || !e || max <= 0) return -1;
    f = fopen(path, "rb");
    if (!f) return -1;
    if (!fgets(line, sizeof(line), f)) { fclose(f); return -1; }
    {
        /* Header: SSLIB <TAB> 1 <TAB> <count>. The count is
         * advisory only - entries are read until EOF regardless,
         * so a lying count cannot overflow or truncate the list. */
        char *t1 = strchr(line, '\t');
        char *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (!t1 || !t2 || strncmp(line, "SSLIB", 5) != 0 ||
            (size_t)(t1 - line) != 5 || atoi(t1 + 1) != 1) {
            fclose(f);
            return -1;
        }
    }
    while (n < max && fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        char *fields[7];
        int nf = 0;
        char *p = line, *tab;
        SsEntry *cur;
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = 0;
        if (len == 0) continue;
        if (len >= sizeof(line) - 1) { /* overlong line: skip rest */
            int c;
            while ((c = fgetc(f)) != EOF && c != '\n') { }
            continue;
        }
        while (nf < 6 && (tab = strchr(p, '\t')) != NULL) {
            *tab = 0;
            fields[nf++] = p;
            p = tab + 1;
        }
        fields[nf++] = p; /* 7th field: the remainder of the line */
        if (nf != 7) continue;
        cur = &e[n];
        memset(cur, 0, sizeof(*cur));
        if (parse_int_field(fields[0], 0, SS_SYS_COUNT - 1, &cur->system)) continue;
        if (parse_int_field(fields[1], 0, 2, &cur->kind)) continue;
        if (parse_int_field(fields[2], 0, 1, &cur->has_eboot)) continue;
        if (unescape_field(fields[3]) || unescape_field(fields[4]) ||
            unescape_field(fields[5]) || unescape_field(fields[6]))
            continue;
        snprintf(cur->title, sizeof(cur->title), "%s", fields[3]);
        snprintf(cur->path, sizeof(cur->path), "%s", fields[4]);
        snprintf(cur->art, sizeof(cur->art), "%s", fields[5]);
        snprintf(cur->id, sizeof(cur->id), "%s", fields[6]);
        if (cur->path[0] == 0) continue;
        n++;
    }
    fclose(f);
    return n;
}

/* ---------- state ---------- */

int ss_state_save(const char *path, int filter, const char *sel_path) {
    FILE *f;
    if (!path) return -1;
    f = fopen(path, "wb");
    if (!f) return -1;
    fprintf(f, "filter\t%d\n", filter);
    if (sel_path && sel_path[0]) {
        char esc[SS_PATH_MAX * 2];
        size_t used = 0;
        esc[0] = 0;
        if (escape_into(sel_path, esc, sizeof(esc), &used) == 0) {
            esc[used] = 0;
            fprintf(f, "sel\t%s\n", esc);
        }
    }
    if (fclose(f) != 0) return -1;
    return 0;
}

int ss_state_load(const char *path, int *filter, char *sel_path, size_t sel_size) {
    FILE *f;
    char line[1200];
    int found = 0;
    if (!path || !filter) return -1;
    if (sel_path && sel_size) sel_path[0] = 0;
    f = fopen(path, "rb");
    if (!f) return -1;
    while (fgets(line, sizeof(line), f)) {
        char *tab = strchr(line, '\t');
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = 0;
        if (!tab) continue;
        *tab = 0;
        if (strcmp(line, "filter") == 0) {
            int v;
            if (parse_int_field(tab + 1, SS_FILTER_ALL, SS_SYS_COUNT - 1, &v) == 0) {
                *filter = v;
                found = 1;
            }
        } else if (strcmp(line, "sel") == 0 && sel_path && sel_size) {
            char tmp[SS_PATH_MAX * 2];
            snprintf(tmp, sizeof(tmp), "%s", tab + 1);
            if (unescape_field(tmp) == 0)
                snprintf(sel_path, sel_size, "%s", tmp);
        }
    }
    fclose(f);
    return found ? 0 : -1;
}

/* ---------- grid math ---------- */

int ss_page_size(void) { return SS_COLS * SS_ROWS; }

int ss_page_count(int n) {
    if (n <= 0) return 0;
    return (n + ss_page_size() - 1) / ss_page_size();
}

int ss_page_of(int sel) {
    if (sel < 0) return 0;
    return sel / ss_page_size();
}

int ss_move(int sel, int dx, int dy, int n) {
    int col, cand;
    if (n <= 0) return -1;
    if (sel < 0) return 0;
    if (sel >= n) sel = n - 1;
    col = sel % SS_COLS;
    if (dx < 0 && col > 0) return sel - 1;
    if (dx > 0 && col < SS_COLS - 1 && sel + 1 < n) return sel + 1;
    if (dy < 0 && sel - SS_COLS >= 0) return sel - SS_COLS;
    if (dy > 0) {
        cand = sel + SS_COLS;
        if (cand < n) return cand;
        /* Partial last row: drop onto the final entry, but only
         * when we are not already on the last row. */
        if (sel / SS_COLS != (n - 1) / SS_COLS) return n - 1;
    }
    return sel;
}

/* ---------- filter / sort ---------- */

int ss_filter_match(const SsEntry *e, int filter) {
    if (!e) return 0;
    if (filter == SS_FILTER_ALL) return 1;
    return e->system == filter;
}

int ss_filter_map(const SsEntry *list, int n, int filter, int *map, int map_max) {
    int i, m = 0;
    if (!list || !map || map_max <= 0) return 0;
    for (i = 0; i < n && m < map_max; i++)
        if (ss_filter_match(&list[i], filter)) map[m++] = i;
    return m;
}

static int ci_cmp(const char *a, const char *b) {
    for (;;) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        if (ca == 0) return 0;
        a++; b++;
    }
}

static int entry_cmp(const void *pa, const void *pb) {
    const SsEntry *a = (const SsEntry *)pa;
    const SsEntry *b = (const SsEntry *)pb;
    int c = ci_cmp(a->title, b->title);
    if (c) return c;
    return strcmp(a->path, b->path);
}

void ss_sort_entries(SsEntry *e, int n) {
    if (!e || n < 2) return;
    qsort(e, (size_t)n, sizeof(SsEntry), entry_cmp);
}

/* ---------- webMAN URLs ---------- */

int ss_url_encode_path(const char *in, char *out, size_t out_size) {
    size_t n = 0;
    const unsigned char *p;
    if (!in || !out || out_size == 0) return -1;
    for (p = (const unsigned char *)in; *p; p++) {
        unsigned char c = *p;
        int literal = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                      (c >= '0' && c <= '9') || c == '/' || c == '-' ||
                      c == '.' || c == '_' || c == '~' || c == '(' ||
                      c == ')' || c == '[' || c == ']';
        if (literal) {
            if (n + 1 >= out_size) return -1;
            out[n++] = (char)c;
        } else if (c == ' ') {
            if (n + 1 >= out_size) return -1;
            out[n++] = '+';
        } else {
            static const char hexd[] = "0123456789ABCDEF";
            if (n + 3 >= out_size) return -1;
            out[n++] = '%';
            out[n++] = hexd[c >> 4];
            out[n++] = hexd[c & 15];
        }
    }
    out[n] = 0;
    return 0;
}

int ss_webman_mount_url(const char *path, char *out, size_t out_size) {
    static const char prefix[] = "http://127.0.0.1/mount.ps3";
    size_t plen = strlen(prefix);
    if (!out || out_size <= plen) return -1;
    memcpy(out, prefix, plen);
    if (ss_url_encode_path(path, out + plen, out_size - plen)) return -1;
    return 0;
}

/* ---------- existence ---------- */

int ss_entry_exists(const SsEntry *e) {
    struct stat st;
    if (!e || e->path[0] == 0) return 0;
    if (stat(e->path, &st) != 0) return 0;
    if ((e->kind == SS_KIND_INSTALLED || e->kind == SS_KIND_FOLDER) &&
        e->has_eboot) {
        char eboot[SS_PATH_MAX + 32];
        const char *mid = e->kind == SS_KIND_INSTALLED ? "/USRDIR/EBOOT.BIN"
                                                       : "/PS3_GAME/USRDIR/EBOOT.BIN";
        if (snprintf(eboot, sizeof(eboot), "%s%s", e->path, mid) >= (int)sizeof(eboot))
            return 0;
        if (stat(eboot, &st) != 0) return 0;
    }
    return 1;
}
