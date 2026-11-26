#ifndef SS_SCAN_H
#define SS_SCAN_H
#include "shelf.h"

/* Directory scanning. All roots are parameters so the same code
 * runs on the console ("/dev_hdd0", "/") and on the host against
 * fixture trees. Nothing here writes to the scanned filesystem. */

typedef struct {
    int skipped_sfo;   /* game folders dropped: SFO missing/corrupt */
    int capped;        /* nonzero when a folder or the list hit a cap */
    int folders_seen;  /* per-folder entry counts for the log */
} SsScanStats;

/* Scan everything under hdd_root (the device root that contains
 * game/, GAMES/, PS3ISO/, ... - "/dev_hdd0" on the console) and,
 * when usb_parent is non-NULL, every /dev_usbNNN under it that
 * opens. Fills out[] (unsorted; caller sorts), returns the entry
 * count or -1 on bad arguments. */
int ss_scan_all(const char *hdd_root, const char *usb_parent,
                SsEntry *out, int max, SsScanStats *stats);

#endif
