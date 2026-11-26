#ifndef SS_COVERS_H
#define SS_COVERS_H
#include <SDL.h>

/* Cover art: decode PNG (ICON0, PSP covers) and JPEG (PS2/PSX
 * covers) files to small SDL surfaces, cached LRU. Decoding is
 * lazy - only tiles on screen are ever decoded - and every failure
 * path returns NULL so the UI draws its placeholder tile instead.
 * PS3-only (libpng/libjpeg from the portlibs). */

#define SS_COVER_W 200
#define SS_COVER_H 112

void ss_covers_init(void);
void ss_covers_shutdown(void);
/* Scaled cover for path, or NULL when undecodable/missing. The
 * surface is owned by the cache - do not free it. */
SDL_Surface *ss_cover_get(const char *path);

#endif
