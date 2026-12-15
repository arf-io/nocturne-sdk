/* The scene a catalog host uses: the stock and library vocabularies, every
 * stream's named callbacks the build has, and the catalog vocabulary over them. */
#include "vocabulary.h"
#include "catalog.h"

#include "streams.h"

#include <nocturne/scene_graph.h>
#include <nocturne/scene_spatial.h>
#ifdef SCENE_JSON_FLOAT
#include <nocturne/scene_simulation.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

NtResult catalog_register_all(NtScene *scene)
{
    NtResult r = nt_scene_register_stock(scene);
    if (!r) r = nt_scene_register_spatial(scene);
    if (!r) r = nt_scene_register_graph(scene);
#ifdef SCENE_JSON_CORE
    if (!r) r = register_text_stream(scene);
    if (!r) r = register_prompt_stream(scene);
    if (!r) r = register_graph_stream(scene);
    if (!r) r = register_stage_stream(scene);
#endif
#ifdef SCENE_JSON_WINDOW
    if (!r) r = register_window_stream(scene);
#endif
#ifdef SCENE_JSON_WEATHER
    if (!r) r = register_weather_stream(scene);
#endif
#ifdef SCENE_JSON_SKY
    if (!r) r = register_sky_stream(scene);
#endif
#ifdef SCENE_JSON_FLOAT
    if (!r) r = nt_scene_register_simulation(scene);
    if (!r) r = register_float_stream(scene);
#endif
    return r ? r : catalog_register_vocabulary(scene);
}

NtResult catalog_register_vocabulary(NtScene *scene)
{
    CatalogMaterialStatic material_static = NULL;
    NtResult r = catalog_register(scene);
    if (!r) r = catalog_register_world(scene);
#ifdef SCENE_JSON_CORE
    if (!r) r = catalog_register_core(scene);
    if (!r) r = catalog_register_text(scene);
    if (!r) r = catalog_register_assets(scene, &material_static);
    if (!r) r = catalog_register_prompt(scene);
    if (!r) r = catalog_register_stage(scene);
#endif
#ifdef SCENE_JSON_WINDOW
    if (!r) r = catalog_register_window(scene, material_static);
#endif
#ifdef SCENE_JSON_WEATHER
    if (!r) r = catalog_register_weather(scene);
#endif
#ifdef SCENE_JSON_SKY
    if (!r) r = catalog_register_sky(scene);
#endif
#ifdef SCENE_JSON_FLOAT
    if (!r) r = catalog_register_float(scene, material_static);
#endif
    return r;
}

NtResult catalog_start(NtScene *scene, double seed)
{
    char text[160];
    snprintf(text, sizeof text, "[{\"op\":\"resize\"},{\"op\":\"catalog.shell\",\"id\":\"old.shell\",\"seed\":%.0f},{\"op\":\"resize\"}]", seed);
    return nt_scene_command(scene, (NtByteView){text, strlen(text)});
}

NtSceneOptions catalog_scene_options(void)
{
    /* The catalog clock: 120 value steps a second, advances committed
     * every 240 steps; its JSON limits are larger than the stock ones. */
    return (NtSceneOptions){.steps_per_second = 120, .advance_chunk_steps = 240, .elements = 4096,
                            .json = {.bytes = 0, .tokens = 1u << 20, .depth = 0}};
}

/* The catalog time op is the host's advance. */
static bool is_op(const NtJson *j, uint32_t token, const char *name)
{
    const uint32_t op = nt_json_field(j, token, "op");
    return op != NT_JSON_NONE && nt_json_string_equal(j, op, name);
}

NtResult catalog_command(NtScene *scene, NtByteView json)
{
    NtJson *j;
    const NtSceneOptions options = catalog_scene_options();
    if (nt_json_parse(NULL, json, &options.json, &j, NULL)) return nt_scene_command(scene, json);
    NtResult r;
    if (nt_json_token(j, 0)->type == NT_JSON_OBJECT && is_op(j, 0, "time")) {
        const uint32_t at = nt_json_field(j, 0, "timeUs");
        const double t = at != NT_JSON_NONE ? nt_json_token(j, at)->number : -1;
        r = t >= 0 ? nt_scene_advance(scene, (NtTimeUs)t, NT_MOTION_FULL) : nt_scene_command(scene, json);
    } else r = nt_scene_command(scene, json);
    nt_json_destroy(j);
    return r;
}

NtResult catalog_scene_size(NtScene *scene, NtCellSize *out)
{
    *out = (NtCellSize){160, 48};
    NtJsonWriter *w;
    NtResult r = nt_json_writer_create(NULL, 0, &w);
    if (!r) r = nt_scene_info(scene, w);
    NtJson *j = NULL;
    const NtSceneOptions options = catalog_scene_options();
    if (!r) r = nt_json_parse(NULL, nt_json_writer_view(w), &options.json, &j, NULL);
    const uint32_t elements = r ? NT_JSON_NONE : nt_json_field(j, 0, "elements");
    if (elements != NT_JSON_NONE)
        for (uint32_t e = nt_json_first(j, elements); e != NT_JSON_NONE; e = nt_json_after(j, elements, e)) {
            if (!nt_json_string_equal(j, nt_json_field(j, e, "id"), "old.resize")) continue;
            const uint32_t args = nt_json_field(j, e, "args");
            const uint32_t width = nt_json_field(j, args, "width"), height = nt_json_field(j, args, "height");
            if (width != NT_JSON_NONE) out->columns = (uint32_t)nt_json_token(j, width)->number;
            if (height != NT_JSON_NONE) out->rows = (uint32_t)nt_json_token(j, height)->number;
        }
    nt_json_destroy(j);
    nt_json_writer_destroy(w);
    return r;
}
