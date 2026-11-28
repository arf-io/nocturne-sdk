/* Entry scenes. The runner's source is compiled here with its entry point
 * renamed, as gallery/wasm/gallery.c does, so the callbacks, stream
 * registration and input delivery are the runner's own. */
#define main scene_json_main
#include "../../examples/scene-json/main.c"
#undef main

#include "catalog.h"
#include "player.h"

bool player_catalog_document(const NtJson *doc)
{
    const uint32_t v = nt_json_token(doc, 0)->type == NT_JSON_OBJECT ? nt_json_field(doc, 0, "vocabulary") : NT_JSON_NONE;
    return v != NT_JSON_NONE && nt_json_string_equal(doc, v, "catalog");
}

static void fail(Player *p, const char *why)
{
    if (!p->failures++) snprintf(p->error, sizeof p->error, "%s", why);
}

static NtResult create(Player *p)
{
    const NtSceneCallback hue = {.name = "rule-hue", .kind = NT_SCENE_CALLBACK_PAINT_HOOK,
                                 .paint = {.glyph = rule_hue, .repaint_us = 20000},
                                 .help = "OKLCH hue advancing 7 degrees per column and one per 20 ms."};
    const NtSceneCallback ink = {.name = "segment-hue", .kind = NT_SCENE_CALLBACK_DIGITS_INK,
                                 .ink = {.color = segment_hue, .user = NULL, .repaint_us = 20000},
                                 .help = "OKLCH hue per segment and digit slot, turning with time."};
    const NtJson *doc = p->doc;
    const bool object = nt_json_token(doc, 0)->type == NT_JSON_OBJECT;
    NtResult r;
    if (p->catalog) {
        const NtSceneOptions options = catalog_scene_options();
        const uint32_t seed = nt_json_field(doc, 0, "seed");
        r = nt_scene_create(NULL, &options, &p->scene);
        if (!r) r = nt_scene_register_stock(p->scene);
        if (!r) r = register_streams(p->scene);
        if (!r) r = catalog_register_vocabulary(p->scene);
        if (!r) r = catalog_start(p->scene, seed != NT_JSON_NONE ? nt_json_token(doc, seed)->number : 2030);
        if (!r) r = catalog_scene_size(p->scene, &p->size);
    } else {
        const NtSceneOptions options = {.json = {.bytes = 0, .tokens = 1u << 20, .depth = 0}};
        r = nt_scene_create(NULL, &options, &p->scene);
        if (!r) r = nt_scene_register_stock(p->scene);
        if (!r) r = register_streams(p->scene);
        if (!r) r = nt_scene_register_callback(p->scene, &hue);
        if (!r) r = nt_scene_register_callback(p->scene, &ink);
        p->size = (NtCellSize){80, 24};
        const uint32_t size = object ? nt_json_field(doc, 0, "size") : NT_JSON_NONE;
        if (size != NT_JSON_NONE && nt_json_token(doc, size)->count == 2)
            p->size = (NtCellSize){(uint32_t)nt_json_token(doc, size + 1)->number, (uint32_t)nt_json_token(doc, size + 2)->number};
    }
    if (r && p->scene) {
        nt_scene_destroy(p->scene);
        p->scene = NULL;
    }
    return r;
}

static NtResult step(Player *p, uint32_t s)
{
    const NtJson *doc = p->doc;
    const bool plain = nt_json_token(doc, s)->type == NT_JSON_OBJECT && nt_json_field(doc, s, "op") == NT_JSON_NONE;
    const uint32_t advance = nt_json_field(doc, s, "advance");
    if (advance != NT_JSON_NONE) return nt_scene_advance(p->scene, (NtTimeUs)nt_json_token(doc, advance)->number, NT_MOTION_FULL);
    static const char *const inputs[] = {"move", "press", "release", "text", "paste", "key"};
    for (int k = 0; plain && k < 6; k++) {
        const uint32_t input = nt_json_field(doc, s, inputs[k]);
        if (input != NT_JSON_NONE) return deliver(p->scene, p->size, doc, s, k, input, &p->held);
    }
    const NtFrame *ignored;
    if (plain && nt_json_field(doc, s, "render") != NT_JSON_NONE) return nt_scene_render(p->scene, p->size, &ignored);
    const uint32_t click = plain ? nt_json_field(doc, s, "click") : NT_JSON_NONE;
    if (click != NT_JSON_NONE) {
        const NtCellPoint at = {(int32_t)nt_json_token(doc, click + 1)->number, (int32_t)nt_json_token(doc, click + 2)->number};
        const NtTimeUs now = nt_scene_time(p->scene);
        const NtEvent down = {.kind = NT_EVENT_POINTER_DOWN, .at = now, .data = {.pointer = {.id = 1, .position = at, .button = NT_BUTTON_PRIMARY, .pressed = NT_BUTTON_PRIMARY, .has_position = true, .modifiers = 0}}};
        const NtEvent up = {.kind = NT_EVENT_POINTER_UP, .at = now, .data = {.pointer = {.id = 1, .position = at, .button = NT_BUTTON_PRIMARY, .pressed = 0, .has_position = true, .modifiers = 0}}};
        NtDispatchResult routed;
        NtResult r = nt_scene_render(p->scene, p->size, &ignored);
        if (!r) r = nt_scene_dispatch(p->scene, &down, (NtByteView){0}, NULL, &routed);
        if (!r) r = nt_scene_dispatch(p->scene, &up, (NtByteView){0}, NULL, &routed);
        return r;
    }
    return player_command(p, nt_json_span(doc, s));
}

NtResult player_play(Player *p, NtTimeUs time_us, NtMotionPolicy motion)
{
    if (!p->scene) return NT_RESULT_WRONG_PHASE;
    for (; p->next != NT_JSON_NONE; p->next = nt_json_after(p->doc, p->steps, p->next)) {
        const uint32_t advance = nt_json_field(p->doc, p->next, "advance");
        if (advance != NT_JSON_NONE && nt_json_token(p->doc, advance)->number > (double)time_us) break;
        if (step(p, p->next)) fail(p, nt_scene_error(p->scene));
    }
    const NtResult r = nt_scene_advance(p->scene, time_us, motion);
    if (r) fail(p, nt_scene_error(p->scene));
    if (p->catalog) catalog_scene_size(p->scene, &p->size);
    return r;
}

NtResult player_open(Player *p, const NtJson *doc, NtTimeUs time_us, NtMotionPolicy motion)
{
    if (p->scene) return NT_RESULT_WRONG_PHASE;
    *p = (Player){.doc = doc, .catalog = player_catalog_document(doc)};
    p->steps = nt_json_token(doc, 0)->type == NT_JSON_ARRAY ? 0 : nt_json_field(doc, 0, "steps");
    if (p->steps == NT_JSON_NONE || nt_json_token(doc, p->steps)->type != NT_JSON_ARRAY) return NT_RESULT_INVALID_ARGUMENT;
    p->next = nt_json_first(doc, p->steps);
    const NtResult r = create(p);
    return r ? r : player_play(p, time_us, motion);
}

void player_close(Player *p)
{
    if (p->scene) nt_scene_destroy(p->scene);
    p->scene = NULL;
}

NtResult player_command(Player *p, NtByteView json)
{
    if (!p->catalog) return nt_scene_command(p->scene, json);
    const NtResult r = catalog_command(p->scene, json);
    if (!r) catalog_scene_size(p->scene, &p->size);
    return r;
}

NtResult player_frame(Player *p, const NtFrame **out)
{
    return p->scene ? nt_scene_render(p->scene, p->size, out) : NT_RESULT_WRONG_PHASE;
}

NtResult player_dispatch(Player *p, const NtEvent *event, bool *consumed)
{
    const NtFrame *ignored;
    NtDispatchResult routed = {0};
    NtEvent at = *event;
    at.at = nt_scene_time(p->scene);
    NtResult r = nt_scene_render(p->scene, p->size, &ignored);
    if (!r) r = nt_scene_dispatch(p->scene, &at, (NtByteView){0}, NULL, &routed);
    *consumed = !r && routed.consumed;
    return r;
}
