/* The graph-3d example's formulas: its numeric kernels, the depth-faded
 * cards (params {"source": bool} selects compact cards), the stars under
 * the graph, and the chrome's caret and header fill. */
#include "streams.h"

#include "../../graph-3d/graph3d_art.h"

#include <stdlib.h>

static NtResult math(void *instance, void *record)
{
    (void)instance;
    *(NtMath *)record = (NtMath){.sine = graph3d_table_sin, .cosine = graph3d_table_cos, .square_root = graph3d_newton_sqrt};
    return NT_RESULT_OK;
}

static NtResult make_cards(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t at, void **instance)
{
    (void)user; (void)element;
    bool *source = malloc(sizeof *source);
    if (!source) return NT_RESULT_ALLOCATION_FAILED;
    const uint32_t field = params ? nt_json_field(params, at, "source") : NT_JSON_NONE;
    *source = field != NT_JSON_NONE && nt_json_token(params, field)->type == NT_JSON_TRUE;
    *instance = source;
    return NT_RESULT_OK;
}

static void release(void *user, void *instance) { (void)user; free(instance); }

NtResult register_graph_stream(NtScene *scene)
{
    static bool flat = false;
    const NtSceneCallback callbacks[] = {
        {.name = "graph3d-math", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))math, .signature = "graph-math",
         .help = "The example's table sine and cosine and Newton square root."},
        {.name = "graph3d-cards", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))graph3d_fade_card,
         .signature = "graph-card", .user = &flat, .make = make_cards, .release = release,
         .help = "Cards fade with depth; params {source} gives the compact source cards."},
        {.name = "graph3d-sky", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))graph3d_draw_sky,
         .signature = "graph-underlay", .help = "The environment's stars around the recipe's camera."},
        {.name = "graph3d-breathe", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))graph3d_breathe,
         .signature = "caret-style", .help = "The compact caret's breathing tint, table sine."},
        {.name = "graph3d-header", .kind = NT_SCENE_CALLBACK_PAINT_HOOK, .paint = {.before = graph3d_header_fill},
         .help = "0x0b1118 mixed in at 0.9 with tinted ink, beneath a node."},
    };
    NtResult r = NT_RESULT_OK;
    for (size_t i = 0; !r && i < sizeof callbacks / sizeof *callbacks; i++) r = nt_scene_register_callback(scene, &callbacks[i]);
    return r;
}
