/* The interface painter over a drawn frame. */
#ifndef WINDOW_CATALOG_UI_H
#define WINDOW_CATALOG_UI_H

#include <nocturne/frame.h>
#include <nocturne/panel_mesh.h>
#include <nocturne/shade.h>

typedef struct UiCell { uint32_t glyph, fg, bg; } UiCell;

uint32_t ui_flattened(uint32_t glyph, uint32_t fg, uint32_t bg);
/* Background fill at alpha; half blocks and braille tint their ink too. */
void ui_fill(UiCell *c, uint32_t color, double alpha);
/* A glyph over the color beneath, its ink mixed toward color by alpha. */
void ui_glyph(UiCell *c, uint32_t glyph, uint32_t color, double alpha);
uint32_t ui_decode(NtByteView glyph);
size_t ui_encode(uint32_t scalar, char out[4]);
/* The cells a text takes, its lines broken at width (0: not at all). */
NtCellSize ui_text_size(const char *text, int width);
int ui_text_lines(const char *text, int width);
int ui_longest_line(const char *text);
/* Glyphs a stock component drew into frame, laid over the screen at alpha. */
NtResult ui_glyphs(NtFrame *screen, NtCellPoint at, const NtFrame *frame, double alpha);
/* One dock tab per title, two rows above prompt_top. */
NtResult ui_dock(NtFrame *screen, const char *const *titles, size_t count, int prompt_top);

/* Where a drawing lands: a surface view of a frame, or a node's paint. */
typedef struct UiTarget { const NtSurfaceView *view; NtPaintContext *paint; NtTimeUs now; } UiTarget;
NtResult ui_shade(const UiTarget *target, NtCellRect rect, NtCellShade shade, void *context);
NtResult ui_meshes(const UiTarget *target, const NtPanelMesh *meshes, size_t count, NtMeshDepth *depth);
/* Lay a panel frame drawn by stock components over rect: its fill at
 * panel_opacity with a blank ink plane, then its glyphs at alpha; tools,
 * when given, on the top row with faces at .17 of alpha. */
NtResult ui_overlay(const UiTarget *target, NtCellRect rect, const NtFrame *panel, const NtFrame *tools, double panel_opacity,
                    double alpha);
NtResult ui_splats(const UiTarget *target, const NtPanelSplat *splats, size_t count);
/* The dock on a screen columns wide: tabs as wide as the longest title
 * (18 to 44), as many as fit in columns - 4, page selects which. */
NtResult ui_dock_on(const UiTarget *target, const char *const *titles, size_t count, int prompt_top, int columns, int page);

#endif
