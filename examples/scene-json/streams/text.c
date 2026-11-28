/* The text-transitions example's formulas as one callback: "text-transition"
 * provides the transform and schedule hook of a text-effect element. Its
 * parameters are the old run keys (identity, seed, durationMs, staggerMs,
 * ...), as numbers, booleans or strings; the run's text, width and place
 * come from the element itself, as the example takes them from its run. */
#include "streams.h"

#include "../../text-transitions/transitions.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static NtResult fill(void *instance, void *record)
{
    NtTextEffect *effect = record;
    effect->transform = tt_transform;
    effect->schedule_hook = tt_schedule;
    effect->context = instance;
    return NT_RESULT_OK;
}

static NtResult make(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t at, void **instance)
{
    (void)user;
    char name[64];
    const Identity *identity = params ? tt_find_identity(param_text(params, at, "identity", name, sizeof name)) : NULL;
    if (!identity) return NT_RESULT_INVALID_ARGUMENT;
    Run *q = calloc(1, sizeof *q);
    if (!q) return NT_RESULT_ALLOCATION_FAILED;
    double seed = 2030;
    param_number(params, at, "seed", &seed);
    tt_defaults(q, identity, (uint32_t)seed);
    const NtByteView text = nt_scene_text(nt_scene_get(element, "text"));
    if (text.count >= sizeof q->text) { free(q); return NT_RESULT_OUT_OF_RANGE; }
    memcpy(q->text, text.data, text.count);
    q->text[text.count] = 0;
    const NtSceneArg layout = nt_scene_get(element, "layout"), position = nt_scene_get(element, "position");
    q->width = (int)nt_scene_integer(nt_scene_member(nt_scene_member(layout, "columns"), "max"));
    q->x = (int)nt_scene_integer(nt_scene_member(position, "x"));
    q->y = (int)nt_scene_integer(nt_scene_member(position, "y"));
    for (uint32_t key = nt_json_first(params, at); key != NT_JSON_NONE; key = nt_json_after(params, at, key)) {
        char k[64], value[MAX_TEXT * 4 + 1];
        nt_json_string(params, key, k, sizeof k, NULL);
        if (!strcmp(k, "identity") || !strcmp(k, "seed")) continue;
        const NtJsonToken *t = nt_json_token(params, key + 1);
        if (t->type == NT_JSON_STRING) nt_json_string(params, key + 1, value, sizeof value, NULL);
        else if (t->type == NT_JSON_NUMBER) snprintf(value, sizeof value, "%.17g", t->number);
        else if (t->type == NT_JSON_TRUE || t->type == NT_JSON_FALSE) snprintf(value, sizeof value, "%s", t->type == NT_JSON_TRUE ? "true" : "false");
        else { free(q); return NT_RESULT_INVALID_ARGUMENT; }
        if (!tt_set_param(q, k, value)) { free(q); return NT_RESULT_INVALID_ARGUMENT; }
    }
    const uint32_t ink = tt_palette[q->material >= 0 && q->material < 4 ? q->material : 0];
    q->ink = (NtRgba){(uint8_t)(ink >> 16), (uint8_t)(ink >> 8), (uint8_t)ink, 255};
    tt_prepare(q);
    *instance = q;
    return NT_RESULT_OK;
}

static void release(void *user, void *instance) { (void)user; free(instance); }

NtResult register_text_stream(NtScene *scene)
{
    tt_build_sine_table();
    const NtSceneCallback transition = {
        .name = "text-transition", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))fill,
        .signature = "text-effect", .make = make, .release = release,
        .help = "The text-transitions example's named transitions: params {identity, seed, and any old run key}."};
    return nt_scene_register_callback(scene, &transition);
}
