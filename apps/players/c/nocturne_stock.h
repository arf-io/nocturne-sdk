/* nocturne_stock.h: the named formulas a Studio document may use.
 *
 * Documents are data; anything drawn by code is a callback the program
 * registers by name. These are the ones the Studio offers, so a document
 * made there plays the same in its preview and in the exported program:
 *
 *   nocturne-weave   panel-content   a slow interference field, for `content`
 *   nocturne-sway    panel-mesh      a texture hung like cloth in a breeze, for `panel-mesh`
 *   nocturne-tide    subcell-sample  slow bands between the shade's ink and paper, for `shade`
 *
 *   #define NOCTURNE_STOCK_IMPLEMENTATION
 *   #include "nocturne_stock.h"
 *   nocturne_stock_register(scene);    before the document's commands
 *
 * nocturne_app.h includes and registers it. Plain C99 on the public SDK. */
#ifndef NOCTURNE_STOCK_H
#define NOCTURNE_STOCK_H

#include <nocturne/scene.h>

/* Register every stock callback. Returns the first failure. */
NtResult nocturne_stock_register(NtScene *scene);

#endif

#ifdef NOCTURNE_STOCK_IMPLEMENTATION
#ifndef NOCTURNE_STOCK_DONE
#define NOCTURNE_STOCK_DONE

#include <nocturne/panel_mesh.h>
#include <nocturne/shade.h>
#include <nocturne/window.h>

#include <math.h>
#include <stdlib.h>

/* ---- nocturne-weave: a field of braille that drifts ---------------------- */

static NtResult nocturne_weave_paint(const void *context, NtPaintContext *paint, NtCellSize assigned)
{
    (void)context;
    const double t = (double)nt_paint_time(paint) / 1e6;
    for (uint32_t y = 0; y < assigned.rows; ++y)
        for (uint32_t x = 0; x < assigned.columns; ++x) {
            unsigned bits = 0;
            double light = 0.0;
            for (int dot = 0; dot < 8; ++dot) {
                /* Braille dots: column dx, row dy within the cell. */
                static const int dx[8] = {0, 0, 0, 1, 1, 1, 0, 1}, dy[8] = {0, 1, 2, 0, 1, 2, 3, 3};
                const double px = (double)x * 2.0 + dx[dot], py = (double)y * 4.0 + dy[dot];
                const double v = sin(px * 0.21 + t * 0.9) + sin(py * 0.13 - t * 0.7) + sin((px + py) * 0.09 + t * 0.4);
                if (v > 0.6) { bits |= 1u << dot; light += v; }
            }
            if (!bits) continue;
            const double k = light / 8.0 > 1.0 ? 1.0 : light / 8.0;
            char glyph[4];
            const unsigned scalar = 0x2800u + bits;
            glyph[0] = (char)(0xe0 | (scalar >> 12));
            glyph[1] = (char)(0x80 | ((scalar >> 6) & 0x3f));
            glyph[2] = (char)(0x80 | (scalar & 0x3f));
            const NtCellStyle style = {{(uint8_t)(70 + 60 * k), (uint8_t)(120 + 70 * k), (uint8_t)(140 + 50 * k), 255}, {0, 0, 0, 0}};
            (void)nt_paint_glyph(paint, (NtCellPoint){(int32_t)x, (int32_t)y}, (NtByteView){glyph, 3}, 1, style);
        }
    return NT_RESULT_OK;
}

static NtResult nocturne_weave_update(void *context, NtUpdateInfo info, NtUpdateReply *reply)
{
    (void)context;
    reply->invalidate = NT_INVALIDATE_PAINT;
    reply->next = (NtDeadline){true, info.now + 50000};
    return NT_RESULT_OK;
}

static NtResult nocturne_weave_event(void *context, NtEventContext *event_context, const NtEvent *event, NtEventReply *reply)
{
    (void)context; (void)event_context; (void)event; (void)reply;
    return NT_RESULT_OK;
}

static const NtPanelContentProvider *nocturne_weave(void *user, const char *element)
{
    (void)user; (void)element;
    static NtPanelContentProvider provider;
    provider = (NtPanelContentProvider){.context = NULL, .paint = nocturne_weave_paint, .update = nocturne_weave_update,
                                        .event = nocturne_weave_event};
    return &provider;
}

/* ---- nocturne-sway: a panel hung like cloth ------------------------------ */

typedef struct NocturneSway { double seconds; NtCellRect viewport; } NocturneSway;

static NtResult nocturne_sway_place(void *context, NtPoint uv, NtMeshVertex *out, bool *visible)
{
    const NocturneSway *sway = context;
    const double w = sway->viewport.size.columns ? (double)sway->viewport.size.columns : 1.0;
    const double h = sway->viewport.size.rows ? (double)sway->viewport.size.rows : 1.0;
    /* Pinned along the top; the free edge swings more. */
    const double swing = sin(sway->seconds * 1.3 + uv.x * 3.0) * uv.y;
    out->position = (NtPoint){sway->viewport.origin.x + uv.x * (w - 1.0) + swing * 2.0,
                              sway->viewport.origin.y + uv.y * (h - 1.0) * (0.92 + 0.08 * cos(sway->seconds * 0.9))};
    out->depth = 1.0 + 0.25 * swing;
    out->opacity = 1.0;
    *visible = true;
    return NT_RESULT_OK;
}

static NtResult nocturne_sway_make(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t at, void **instance)
{
    (void)user; (void)params; (void)at;
    NocturneSway *sway = calloc(1, sizeof *sway);
    if (!sway) return NT_RESULT_ALLOCATION_FAILED;
    sway->seconds = nt_scene_number(nt_scene_get(element, "clock"));
    *instance = sway;
    return NT_RESULT_OK;
}

static void nocturne_sway_release(void *user, void *instance)
{
    (void)user;
    free(instance);
}

static NtResult nocturne_sway(void *instance, NtPanelMesh *record)
{
    NocturneSway *sway = instance;
    sway->viewport = record->viewport;
    record->place = nocturne_sway_place;
    record->place_context = sway;
    return NT_RESULT_OK;
}

/* ---- nocturne-tide: bands that drift between two colours ---------------- */

typedef struct NocturneTide { NtRgba ink, paper; } NocturneTide;

static NtResult nocturne_tide_sample(void *context, const NtSubcellQuery *query, NtRgba *color, double *level)
{
    const NocturneTide *tide = context;
    const double t = (double)query->now / 1e6;
    const double v = 0.5 + 0.25 * sin(query->position.x * 0.35 + t * 0.8) + 0.25 * sin(query->position.y * 0.9 - t * 0.5);
    const double k = v < 0.0 ? 0.0 : v > 1.0 ? 1.0 : v;
    *color = (NtRgba){(uint8_t)(tide->paper.red + (tide->ink.red - tide->paper.red) * k),
                      (uint8_t)(tide->paper.green + (tide->ink.green - tide->paper.green) * k),
                      (uint8_t)(tide->paper.blue + (tide->ink.blue - tide->paper.blue) * k), 255};
    *level = k;
    return NT_RESULT_OK;
}

static NtResult nocturne_tide_make(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t at, void **instance)
{
    (void)user; (void)params; (void)at;
    NocturneTide *tide = calloc(1, sizeof *tide);
    if (!tide) return NT_RESULT_ALLOCATION_FAILED;
    const NtSceneArg subcells = nt_scene_get(element, "subcells");
    tide->ink = nt_scene_color(nt_scene_member(subcells, "ink"));
    tide->paper = nt_scene_color(nt_scene_member(subcells, "paper"));
    *instance = tide;
    return NT_RESULT_OK;
}

static void nocturne_free(void *user, void *instance)
{
    (void)user;
    free(instance);
}

NtResult nocturne_stock_register(NtScene *scene)
{
    const NtSceneCallback callbacks[] = {
        {.name = "nocturne-weave", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))nocturne_weave,
         .signature = "panel-content", .help = "A slow interference field in braille."},
        {.name = "nocturne-sway", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))nocturne_sway,
         .signature = "panel-mesh", .help = "A texture hung from its top edge, swinging with the element's clock.",
         .make = nocturne_sway_make, .release = nocturne_sway_release},
        {.name = "nocturne-tide", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))nocturne_tide_sample,
         .signature = "subcell-sample", .help = "Slow bands between the shade's subcell ink and paper.",
         .make = nocturne_tide_make, .release = nocturne_free},
    };
    for (size_t i = 0; i < sizeof callbacks / sizeof callbacks[0]; ++i) {
        const NtResult r = nt_scene_register_callback(scene, &callbacks[i]);
        if (r != NT_RESULT_OK) return r;
    }
    return NT_RESULT_OK;
}

#endif
#endif
