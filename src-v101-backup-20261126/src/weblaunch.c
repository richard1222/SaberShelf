#include "weblaunch.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <curl/curl.h>
#include <net/net.h>
#include <net/netctl.h>
#include <sys/process.h>
#include <sysutil/sysutil.h>

static int g_net_ready;

int ss_net_init(void) {
    int i;
    if (g_net_ready) return 0;
    if (netInitialize() != 0) return -1;
    if (netCtlInit() != 0) { netFinalizeNetwork(); return -1; }
    /* Best-effort DHCP wait (Neon pattern): on a just-booted
     * console the stack may not have an address yet. Localhost
     * does not need one, so this stays short. */
    for (i = 0; i < 20; i++) {
        s32 state = 0;
        if (netCtlGetState(&state) != 0) break;
        if (state == NET_CTL_STATE_IPObtained ||
            state == NET_CTL_STATE_Disconnected) break;
        usleep(100000);
    }
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        netCtlTerm();
        netFinalizeNetwork();
        return -1;
    }
    g_net_ready = 1;
    return 0;
}

void ss_net_shutdown(void) {
    if (!g_net_ready) return;
    curl_global_cleanup();
    netCtlTerm();
    netFinalizeNetwork();
    g_net_ready = 0;
}

static size_t sink_write(void *ptr, size_t size, size_t nmemb, void *userdata) {
    (void)ptr; (void)userdata;
    return size * nmemb; /* discard */
}

static int progress_idle(void *clientp, double dltotal, double dlnow,
                         double ultotal, double ulnow) {
    (void)clientp; (void)dltotal; (void)dlnow; (void)ultotal; (void)ulnow;
    sysUtilCheckCallback();
    return 0;
}

int ss_webman_get(const char *url) {
    CURL *c;
    CURLcode rc;
    long code = 0;
    if (!g_net_ready || !url) return -1;
    c = curl_easy_init();
    if (!c) return -1;
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, sink_write);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_PROGRESSFUNCTION, progress_idle);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(c, CURLOPT_FAILONERROR, 0L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 3L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_PROXY, "");
    curl_easy_setopt(c, CURLOPT_PROTOCOLS, (long)CURLPROTO_HTTP);
    rc = curl_easy_perform(c);
    if (rc == CURLE_OK)
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(c);
    if (rc != CURLE_OK) return -1;
    return (code >= 200 && code < 400) ? 0 : -1;
}

static int spawn_eboot(const char *eboot_path) {
    const char *argv[2];
    argv[0] = eboot_path;
    argv[1] = NULL;
    /* Returns only on error. Priority 1001 and a 1 MB stack match
     * the process parameters homebrew launchers use. */
    sysProcessExitSpawn2(eboot_path, argv, NULL, NULL, 0, 1001,
                         SYS_PROCESS_SPAWN_STACK_SIZE_1M);
    return -4;
}

int ss_launch(const SsEntry *e) {
    char eboot[SS_PATH_MAX + 32];
    char url[2048]; /* worst case: every path byte %XX-encoded */
    if (!e || !ss_entry_exists(e)) return -5;
    if (e->kind == SS_KIND_INSTALLED) {
        if (!e->has_eboot) return -5;
        if (snprintf(eboot, sizeof(eboot), "%s/USRDIR/EBOOT.BIN", e->path) >=
            (int)sizeof(eboot))
            return -5;
        return spawn_eboot(eboot);
    }
    /* JB folders and image files: webMAN mount + play, the same
     * two requests its own web UI issues. */
    if (ss_webman_mount_url(e->path, url, sizeof(url)) != 0) return -6;
    if (ss_webman_get(url) != 0) return -2;
    usleep(1200000); /* let the mount settle before play */
    sysUtilCheckCallback();
    if (ss_webman_get(SS_WEBMAN_PLAY_URL) != 0) return -3;
    return 0;
}
