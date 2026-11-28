/* The atlas `window` scene of the original engine, 160 x 52. */
#ifndef WINDOW_CATALOG_ATLAS_H
#define WINDOW_CATALOG_ATLAS_H

#include <nocturne/frame.h>

/* Draw the scene at the given time into a 160 x 52 frame; zero on success. */
int atlas_render(NtFrame *screen, NtTimeUs now);

#endif
