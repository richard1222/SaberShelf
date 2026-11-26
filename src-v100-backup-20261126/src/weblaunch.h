#ifndef SS_WEBLAUNCH_H
#define SS_WEBLAUNCH_H
#include "shelf.h"

/* Launching, PS3-only.
 *
 * Installed apps (/dev_hdd0/game) are chain-loaded with
 * sysProcessExitSpawn2 (the lv2/process.h API in this PSL1GHT) -
 * it returns only on error.
 *
 * JB folders and image files go through webMAN MOD on localhost,
 * mirroring
 * exactly what webMAN's own web UI does (verified against the
 * gamelist.js and link set served by Rich's installed build):
 *   GET /mount.ps3<encoded path>   then   GET /play.ps3
 * after which this app exits so the mounted title takes over. */

int ss_net_init(void);      /* 0 ok; safe to call more than once */
void ss_net_shutdown(void);

/* One plain-HTTP GET against webMAN; 0 when the server answered
 * with a 2xx/3xx status. Response body is discarded. */
int ss_webman_get(const char *url);

/* Launch the entry. Returns 0 when the launch was handed off
 * (for spawn: never returns on success; for webMAN: mount+play
 * accepted and the caller should exit). Negative on failure:
 * -1 net unavailable, -2 mount refused, -3 play refused,
 * -4 spawn failed, -5 entry not launchable (no EBOOT / missing),
 * -6 path too long to encode into a webMAN URL. */
int ss_launch(const SsEntry *e);

#endif
