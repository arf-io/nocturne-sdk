/* The registry of old ops, records, the shell and coverage. */
#include "vocabulary.h"

#include <nocturne/layout.h>
#include <nocturne/numeric.h>

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "old_tables.inc"

/* Ops the scene's value layer already takes with the old engine's JSON
 * (docs/parity/DECL.md measures them against it); they stay the scene's. */
static const char *const shared_ops[] = {
    "define", "set", "bind", "remove-value", "trigger", "remove-trigger", "schedule", "cancel-schedule",
    "batch", "emit-intent", "ack-intent", "style-rule", "remove-style-rule"};
/* Stock ops whose names the old contract reuses: kept under "sdk.<name>"
 * so translations can still reach them. */
static const char *const renamed_ops[] = {"cell-art", "material", "mesh", "model-view", "prompt", "window", "reset"};

typedef struct Entry {
    const OldOpTable *table;
    CatalogOp impl;
    bool implemented, shared;
    char record_op[48];
} Entry;
static Entry entries[OLD_OP_COUNT];

static bool listed(const char *list, const char *name)
{
    const size_t n = strlen(name);
    for (const char *p = list; p && *p;) {
        while (*p == ' ') p++;
        const char *end = strchr(p, ' ');
        const size_t k = end ? (size_t)(end - p) : strlen(p);
        if (k == n && !strncmp(p, name, n)) return true;
        p += k;
    }
    return false;
}

static Entry *entry_named(const char *name)
{
    for (size_t i = 0; i < OLD_OP_COUNT; i++)
        if (!strcmp(old_tables[i].name, name)) {
            entries[i].table = &old_tables[i];
            return &entries[i];
        }
    return NULL;
}

/* ---- text ---- */

void catalog_put(CatalogText *t, const char *format, ...)
{
    if (t->failed) return;
    for (;;) {
        va_list args;
        va_start(args, format);
        const int n = vsnprintf(t->data ? t->data + t->length : NULL, t->data ? t->capacity - t->length : 0, format, args);
        va_end(args);
        if (n < 0) { t->failed = true; return; }
        if (t->data && t->length + (size_t)n < t->capacity) { t->length += (size_t)n; return; }
        const size_t next = (t->capacity + (size_t)n + 1) * 2;
        char *grown = realloc(t->data, next);
        if (!grown) { t->failed = true; return; }
        t->data = grown;
        t->capacity = next;
    }
}

void catalog_put_string(CatalogText *t, const char *s, size_t length)
{
    catalog_put(t, "\"");
    for (size_t i = 0; i < length; i++) {
        const unsigned char ch = (unsigned char)s[i];
        if (ch == '"' || ch == '\\') catalog_put(t, "\\%c", ch);
        else if (ch < 0x20) catalog_put(t, "\\u%04x", ch);
        else catalog_put(t, "%c", ch);
    }
    catalog_put(t, "\"");
}

NtResult catalog_run(NtSceneContext *c, CatalogText *t)
{
    if (t->failed) return NT_RESULT_ALLOCATION_FAILED;
    NtResult r = NT_RESULT_OK;
    if (t->length && t->data[0] == '[') {
        /* An array runs item by item, each inside this transaction. */
        static const NtJsonLimits limits = {.bytes = 0, .tokens = 1u << 20, .depth = 0};
        NtJson *j = NULL;
        r = nt_json_parse(NULL, (NtByteView){t->data, t->length}, &limits, &j, NULL);
        for (uint32_t item = r ? NT_JSON_NONE : nt_json_first(j, 0); !r && item != NT_JSON_NONE; item = nt_json_after(j, 0, item))
            r = nt_scene_context_command(c, nt_json_span(j, item));
        nt_json_destroy(j);
    } else if (t->length) r = nt_scene_context_command(c, (NtByteView){t->data, t->length});
    t->length = 0;
    return r;
}

void catalog_text_free(CatalogText *t)
{
    free(t->data);
    *t = (CatalogText){0};
}

/* ---- records ---- */

void catalog_record_id(const char *op, double id, char out[64])
{
    if (id != id) snprintf(out, 64, "old.%s", op);
    else snprintf(out, 64, "old.%s-%.0f", op, id);
}

const NtJson *catalog_record(NtSceneContext *c, const char *id)
{
    const NtJson *json;
    return nt_scene_context_authored(c, id, &json, NULL) == NT_RESULT_OK ? json : NULL;
}

static uint32_t member(const NtJson *j, const char *name)
{
    if (!j) return NT_JSON_NONE;
    const uint32_t at = nt_json_field(j, 0, name);
    if (at != NT_JSON_NONE) return at;
    char stored[96];
    snprintf(stored, sizeof stored, "old.%s", name);
    return nt_json_field(j, 0, stored);
}

double catalog_number(const NtJson *j, const char *name, double fallback)
{
    const uint32_t at = member(j, name);
    return at != NT_JSON_NONE && nt_json_token(j, at)->type == NT_JSON_NUMBER ? nt_json_token(j, at)->number : fallback;
}

bool catalog_bool(const NtJson *j, const char *name, bool fallback)
{
    const uint32_t at = member(j, name);
    if (at == NT_JSON_NONE) return fallback;
    const NtJsonType type = nt_json_token(j, at)->type;
    return type == NT_JSON_TRUE ? true : type == NT_JSON_FALSE ? false : fallback;
}

bool catalog_text(const NtJson *j, const char *name, char *out, size_t size, const char *fallback)
{
    const uint32_t at = member(j, name);
    if (at != NT_JSON_NONE && !nt_json_string(j, at, out, size, NULL)) return true;
    snprintf(out, size, "%s", fallback ? fallback : "");
    return false;
}

bool catalog_color(const NtJson *j, const char *name, uint32_t *out)
{
    const uint32_t at = member(j, name);
    if (at == NT_JSON_NONE) return false;
    const NtJsonToken *t = nt_json_token(j, at);
    if (t->type == NT_JSON_NUMBER) { *out = (uint32_t)t->number & 0xffffffu; return true; }
    char text[16];
    if (nt_json_string(j, at, text, sizeof text, NULL)) return false;
    const char *hex = text[0] == '#' ? text + 1 : (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) ? text + 2 : NULL;
    if (!hex || strlen(hex) != 6) return false;
    *out = (uint32_t)strtoul(hex, NULL, 16);
    return true;
}

NtResult catalog_members(NtSceneContext *c, NtSceneArg object, const char *path, const char *allowed)
{
    uint32_t token;
    const NtJson *j = nt_scene_json(object, &token);
    if (!j) return NT_RESULT_OK;
    if (nt_json_token(j, token)->type != NT_JSON_OBJECT) return nt_scene_context_fail(c, path, "Expected an object");
    for (uint32_t key = nt_json_first(j, token); key != NT_JSON_NONE; key = nt_json_after(j, token, key)) {
        char name[96], at[160];
        nt_json_string(j, key, name, sizeof name, NULL);
        if (listed(allowed, name)) continue;
        snprintf(at, sizeof at, "%s.%s", path, name);
        return nt_scene_context_fail(c, at, "old field not supported by the catalog vocabulary");
    }
    return NT_RESULT_OK;
}

/* ---- the shell: the old engine's default world ---- */

static NtResult (*shell_hooks[8])(NtSceneContext *);
static size_t shell_hook_count;

NtResult catalog_add_shell_hook(NtResult (*hook)(NtSceneContext *context))
{
    for (size_t i = 0; i < shell_hook_count; i++)
        if (shell_hooks[i] == hook) return NT_RESULT_OK;
    if (!hook || shell_hook_count == sizeof shell_hooks / sizeof *shell_hooks) return NT_RESULT_INVALID_ARGUMENT;
    shell_hooks[shell_hook_count++] = hook;
    return NT_RESULT_OK;
}

NtResult catalog_refresh_shell_hooks(NtSceneContext *c)
{
    NtResult r = NT_RESULT_OK;
    for (size_t i = 0; !r && i < shell_hook_count; i++) r = shell_hooks[i](c);
    return r;
}

CatalogSize catalog_size(NtSceneContext *c)
{
    const NtJson *r = catalog_record(c, "old.resize");
    return (CatalogSize){(uint32_t)catalog_number(r, "width", 160), (uint32_t)catalog_number(r, "height", 48)};
}

static void put_vector(CatalogText *t, const NtJson *j, const char *name, const double fallback[3])
{
    const uint32_t at = member(j, name);
    double v[3] = {fallback[0], fallback[1], fallback[2]};
    if (at != NT_JSON_NONE && nt_json_token(j, at)->type == NT_JSON_ARRAY && nt_json_token(j, at)->count == 3) {
        uint32_t item = nt_json_first(j, at);
        for (int k = 0; k < 3; k++, item = nt_json_after(j, at, item)) v[k] = nt_json_token(j, item)->number;
    }
    catalog_put(t, "[%.17g,%.17g,%.17g]", v[0], v[1], v[2]);
}

/* The camera and environment as the old world's params (glue/weather.c). */
static void put_world_members(NtSceneContext *c, CatalogText *t, int32_t viewport_rows)
{
    const NtJson *cam = catalog_record(c, "old.camera"), *env = catalog_record(c, "old.environment");
    static const double position[3] = {0, 10, 48};
    catalog_put(t, "\"camera\":{\"position\":");
    put_vector(t, cam, "position", position);
    /* The original profile keeps yaw and roll wrapped to [-180, 180) (camera_original.c wrap). */
    char camera_profile[16];
    const bool original = catalog_text(cam, "profile", camera_profile, sizeof camera_profile, NULL) && !strcmp(camera_profile, "original");
    double yaw = catalog_number(cam, "yaw", 0), roll = catalog_number(cam, "roll", 0);
    for (int k = 0; original && k < 2; k++) {
        double *x = k ? &roll : &yaw, v = *x + 180, q = v / 360;
        v -= 360 * (q < 0 ? -floor(-q) : floor(q));
        v += 360;
        v -= 360 * floor(v / 360);
        *x = v - 180;
    }
    catalog_put(t, ",\"yaw\":%.17g,\"pitch\":%.17g,\"roll\":%.17g,\"fov\":%.17g,\"near\":%.17g,\"far\":%.17g,"
                   "\"span\":%.17g,\"orthographic\":%s},",
                yaw, catalog_number(cam, "pitch", -8), roll,
                catalog_number(cam, "fov", 65), catalog_number(cam, "near", .15), catalog_number(cam, "far", 500),
                catalog_number(cam, "span", 65), catalog_bool(cam, "orthographic", false) ? "true" : "false");
    /* An original-profile flight: the authored plan from the camera's pose at its start. */
    const NtJson *flight = catalog_record(c, "old.flight");
    if (flight) {
        t->length -= 2;   /* reopen the camera object */
        catalog_put(t, ",\"flight\":{\"startUs\":%.0f", catalog_number(flight, "old.atUs", 0));
        static const char *const plans[] = {"steps", "cruise", "orbit"};
        for (int k = 0; k < 3; k++) {
            const uint32_t at = nt_json_field(flight, 0, plans[k]);
            if (at == NT_JSON_NONE) continue;
            const NtByteView span = nt_json_span(flight, at);
            catalog_put(t, ",\"%s\":%.*s", plans[k], (int)span.count, span.data);
        }
        catalog_put(t, "}},");
    }
    uint32_t background = 0x111018;
    catalog_color(env, "background", &background);
    static const char *const styles[] = {"solid", "linear", "plasma", "wave", "caustic", "contours"};
    char style[16];
    catalog_text(env, "style", style, sizeof style, "solid");
    int k = 0;
    while (k < 5 && strcmp(styles[k], style)) k++;
    char profile[16];
    const bool source = catalog_text(env, "starProfile", profile, sizeof profile, NULL) && !strcmp(profile, "source");
    catalog_put(t, "\"sceneSeed\":%.0f,\"background\":%u,\"style\":%d,\"stars\":%.0f,\"starFar\":%.17g,\"viewportRows\":%d",
                catalog_number(catalog_record(c, "old.shell"), "seed", 2030), background, k,
                source ? 0 : catalog_number(env, "stars", 150), catalog_number(env, "starFar", 150), (int)viewport_rows);
    if (source)
        catalog_put(t, ",\"sky\":{\"seed\":%.0f,\"density\":%.0f,\"radius\":%.17g,\"exposure\":%.17g,\"trailMs\":%.17g,"
                       "\"textLightness\":%.17g,\"textChroma\":%.17g}",
                    catalog_number(env, "worldSeed", 2030), catalog_number(env, "skyDensity", 9), catalog_number(env, "skyRadius", 280),
                    catalog_number(env, "skyExposure", 6500), catalog_number(env, "trailMs", 65), catalog_number(env, "textLightness", .83),
                    catalog_number(env, "textChroma", .1));
}

static void put_world_params(NtSceneContext *c, CatalogText *t, int32_t viewport_rows)
{
    catalog_put(t, "{");
    put_world_members(c, t, viewport_rows);
    catalog_put(t, "}");
}

/* The surface fields in their old slot order (world.c), as draws or paints. */
static void put_fields(NtSceneContext *c, CatalogText *t, bool paint, int32_t viewport_rows, bool *first)
{
    for (int slot = 0; slot < 192; slot++)
        for (size_t i = 0; i < nt_scene_context_element_count(c); i++) {
            const char *op = NULL, *id = nt_scene_context_element_at(c, i, &op);
            const NtJson *r = strcmp(op, "catalog.field-instance") ? NULL : catalog_record(c, id);
            if (!r || catalog_number(r, "slot", -1) != slot) continue;
            const uint32_t params = nt_json_field(r, 0, "params"), p = nt_json_field(r, params, "paint");
            if (params == NT_JSON_NONE || (p != NT_JSON_NONE && nt_json_token(r, p)->number != 0) != paint) continue;
            const NtByteView span = nt_json_span(r, params);
            catalog_put(t, "%s{\"formula\":{\"callback\":\"%s\",\"params\":{\"field\":%.*s,", *first ? "" : ",",
                        paint ? "catalog-field-paint" : "catalog-field", (int)span.count, span.data);
            put_world_members(c, t, viewport_rows);
            catalog_put(t, "}}}");
            *first = false;
        }
}

static NtResult shell_sync(NtSceneContext *c)
{
    const CatalogSize size = catalog_size(c);
    const NtJson *env = catalog_record(c, "old.environment");
    uint32_t background = 0x111018;
    catalog_color(env, "background", &background);
    char sampling[16], presentation[16];
    catalog_text(env, "sampling", sampling, sizeof sampling, "hybrid");
    if (!strcmp(sampling, "half")) strcpy(sampling, "half-block");
    /* The canvas presentation has no workbench header. */
    catalog_text(env, "presentation", presentation, sizeof presentation, "workbench");
    const unsigned header_rows = strcmp(presentation, "canvas") ? 1 : 0;
    /* Measured: geometry under a moving camera misses the old frame on the
     * floor's far lines (world-variations flight-*-floor), so it is refused. */
    if (catalog_record(c, "old.flight")) {
        bool geometry = catalog_bool(catalog_record(c, "old.floor"), "visible", false);
        for (size_t i = 0; !geometry && i < nt_scene_context_element_count(c); i++) {
            const char *op = NULL;
            nt_scene_context_element_at(c, i, &op);
            geometry = !strcmp(op, "catalog.emitter") || !strcmp(op, "catalog.electrical-arc");
        }
        if (geometry) return nt_scene_context_fail(c, "flight", "world geometry under a flight is not drawn by the catalog vocabulary so far");
    }
    char profile[16];
    if (catalog_text(env, "starProfile", profile, sizeof profile, NULL) && !strcmp(profile, "source")) {
        bool content = catalog_bool(catalog_record(c, "old.floor"), "visible", false);
        for (size_t i = 0; !content && i < nt_scene_context_element_count(c); i++) {
            const char *op = NULL;
            nt_scene_context_element_at(c, i, &op);
            content = !strcmp(op, "catalog.emitter") || !strcmp(op, "catalog.electrical-arc") || !strcmp(op, "catalog.field-instance");
        }
        if (content)
            return nt_scene_context_fail(c, "starProfile", "the source sky over other world content is not drawn by the catalog vocabulary so far");
    }
    /* The prompt the old prompt op and its document leave (glue/prompt.c),
     * or the default one-row compact prompt; viewport.c's scene rows. */
    const NtJson *view = catalog_record(c, "old.prompt-view");
    const bool prompt_active = !view || catalog_bool(view, "active", true);
    const int32_t prompt_rows = prompt_active ? (int32_t)catalog_number(view, "rows", 1) : 0;
    int32_t viewport_rows = header_rows ? (int32_t)size.rows - prompt_rows - 3 : prompt_active ? (int32_t)size.rows - prompt_rows - 2 : (int32_t)size.rows;
    if (!header_rows && prompt_active && viewport_rows < 3) viewport_rows = 3;
    CatalogText t = {0};
    catalog_put(&t, "[{\"op\":\"panel\",\"id\":\"shell.screen\",\"fill\":\"#%06x\"},", background);
    catalog_put(&t, "{\"op\":\"box\",\"id\":\"shell.layers\",\"parent\":\"shell.screen\",\"kind\":\"stack\","
                    "\"item\":{\"columns\":{\"min\":%u,\"max\":%u,\"bounded\":true},\"rows\":{\"min\":%u,\"max\":%u,\"bounded\":true}}},",
                size.columns, size.columns, size.rows, size.rows);
    catalog_put(&t, "{\"op\":\"layer-view\",\"id\":\"shell.world\",\"parent\":\"shell.layers\",\"raster\":{\"sampling\":\"%s\"},"
                    "\"background\":\"#%06x\",\"draws\":[{\"formula\":{\"callback\":\"catalog-environment\",\"params\":",
                sampling, background);
    /* native/src/viewport.c: one prompt row, and the workbench chrome. */
    put_world_params(c, &t, viewport_rows);
    catalog_put(&t, "}}");
    /* Surface fields mix into the environment's samples (render.c background). */
    bool later = false;
    put_fields(c, &t, false, viewport_rows, &later);
    /* The visible floor guide, over the stars and under the weather. */
    const NtJson *floor = catalog_record(c, "old.floor");
    if (catalog_bool(floor, "visible", false)) {
        static const char *const samplings[] = {"cell", "half", "braille", "hybrid"};
        char mode[16];
        catalog_text(floor, "sampling", mode, sizeof mode, "half");
        int k = 0;
        while (k < 3 && strcmp(samplings[k], mode)) k++;
        catalog_put(&t, ",{\"formula\":{\"callback\":\"catalog-floor\",\"params\":{\"floor\":{\"height\":%.17g,\"alpha\":%.17g,\"sampling\":%d},",
                    catalog_number(floor, "height", 0), catalog_number(floor, "alpha", .15), k);
        put_world_members(c, &t, viewport_rows);
        catalog_put(&t, "}}}");
    }
    /* Each weather emitter and surface field draws its samples into the
     * same raster, then paints its cells, as the old engine composed them. */
    for (int pass = 0; pass < 2; pass++) {
        if (pass) catalog_put(&t, "],\"paints\":[");
        bool first = !pass ? false : true;
        /* The source sky owns every cell no fragment claims (render.c nrDrawSourceSky); the
         * vocabulary draws it only over an otherwise empty world (world.c checks). */
        char sky[16];
        if (pass && catalog_text(env, "starProfile", sky, sizeof sky, NULL) && !strcmp(sky, "source")) {
            catalog_put(&t, "{\"formula\":{\"callback\":\"catalog-sky\",\"params\":{\"sampling\":\"%s\",", sampling);
            put_world_members(c, &t, viewport_rows);
            catalog_put(&t, "}}}");
            first = false;
        }
        /* Source-painted fields paint first (render.c nrDrawOriginalFields). */
        if (pass) put_fields(c, &t, true, viewport_rows, &first);
        for (size_t i = 0; i < nt_scene_context_element_count(c); i++) {
            const char *op = NULL, *id = nt_scene_context_element_at(c, i, &op);
            if (strcmp(op, "catalog.emitter")) continue;
            const NtJson *r = catalog_record(c, id);
            char effect[96];
            if (!catalog_text(r, "effect", effect, sizeof effect, NULL)) continue;
            static const double zero[3] = {0, 0, 0};
            catalog_put(&t, "%s{\"formula\":{\"callback\":\"%s\",\"params\":{\"identity\":", first ? "" : ",",
                        pass ? "weather-paint" : "weather-samples");
            catalog_put_string(&t, effect, strlen(effect));
            first = false;
            catalog_put(&t, ",\"emitter\":");
            put_vector(&t, r, "position", zero);
            catalog_put(&t, ",\"orientation\":");
            put_vector(&t, r, "birthOrientation", zero);
            if (nt_json_field(r, 0, "lifetimeMinMs") != NT_JSON_NONE && nt_json_field(r, 0, "lifetimeMaxMs") != NT_JSON_NONE)
                catalog_put(&t, ",\"lifetime\":[%.17g,%.17g]", catalog_number(r, "lifetimeMinMs", 0), catalog_number(r, "lifetimeMaxMs", 0));
            catalog_put(&t, ",");
            put_world_members(c, &t, viewport_rows);
            catalog_put(&t, "}}}");
        }
        /* Electrical arcs after the weather (render.c nrDrawElectricalArcs). */
        for (size_t i = 0; !pass && i < nt_scene_context_element_count(c); i++) {
            const char *op = NULL, *id = nt_scene_context_element_at(c, i, &op);
            const NtJson *r = strcmp(op, "catalog.electrical-arc") ? NULL : catalog_record(c, id);
            if (!r) continue;
            const double n = atof(id + strlen("old.electrical-arc-"));   /* records keep the old id in their name */
            const double seed = catalog_number(r, "seed", (double)nt_hash32((uint32_t)catalog_number(catalog_record(c, "old.shell"), "seed", 2030) ^ (uint32_t)n));
            catalog_put(&t, ",{\"formula\":{\"callback\":\"catalog-electrical\",\"params\":{\"arc\":{\"id\":%.0f,\"seed\":%.0f,\"color\":%u,"
                            "\"speed\":%.17g,\"jitter\":%.17g,\"alpha\":%.17g,\"flicker\":%.17g,\"delayMs\":%.17g,\"holdMs\":%.17g,"
                            "\"fadeMs\":%.17g,\"repeatMs\":%.17g,\"startUs\":%.0f,\"points\":[",
                        n, seed, 0x71c2bcu, catalog_number(r, "speed", 30), catalog_number(r, "jitter", .15), catalog_number(r, "alpha", .8),
                        catalog_number(r, "flicker", .15), catalog_number(r, "delayMs", 0), catalog_number(r, "holdMs", 100),
                        catalog_number(r, "fadeMs", 150), catalog_number(r, "repeatMs", 0), catalog_number(r, "old.atUs", 0));
            const uint32_t points = nt_json_field(r, 0, "points");
            bool lead = true;
            for (uint32_t p = points == NT_JSON_NONE ? NT_JSON_NONE : nt_json_first(r, points); p != NT_JSON_NONE; p = nt_json_after(r, points, p)) {
                const uint32_t pos = nt_json_field(r, p, "position"), par = nt_json_field(r, p, "parent");
                const uint32_t x = nt_json_first(r, pos), y = nt_json_after(r, pos, x), z = nt_json_after(r, pos, y);
                catalog_put(&t, "%s[%.17g,%.17g,%.17g,%.0f]", lead ? "" : ",", nt_json_token(r, x)->number, nt_json_token(r, y)->number,
                            nt_json_token(r, z)->number, nt_json_token(r, par)->number);
                lead = false;
            }
            catalog_put(&t, "]},");
            put_world_members(c, &t, viewport_rows);
            catalog_put(&t, "}}}");
        }
    }
    catalog_put(&t, "],\"skipSpaces\":true},");
    catalog_put(&t, "{\"op\":\"box\",\"id\":\"shell.stage\",\"parent\":\"shell.layers\",\"kind\":\"stack\","
                    "\"item\":{\"columns\":{\"min\":%u,\"max\":%u,\"bounded\":true},\"rows\":{\"min\":%u,\"max\":%u,\"bounded\":true}}},",
                size.columns, size.columns, size.rows, size.rows);
    /* Old background cell art (render.c drawCellArt layer 0), then text runs,
     * drawn before every other screen content (ui.c nrDrawUI). */
    catalog_put(&t, "{\"op\":\"box\",\"id\":\"shell.art-background\",\"parent\":\"shell.layers\",\"kind\":\"stack\","
                    "\"item\":{\"columns\":{\"min\":%u,\"max\":%u,\"bounded\":true},\"rows\":{\"min\":%u,\"max\":%u,\"bounded\":true}}},",
                size.columns, size.columns, size.rows, size.rows);
    catalog_put(&t, "{\"op\":\"box\",\"id\":\"shell.text\",\"parent\":\"shell.layers\",\"kind\":\"stack\","
                    "\"item\":{\"columns\":{\"min\":%u,\"max\":%u,\"bounded\":true},\"rows\":{\"min\":%u,\"max\":%u,\"bounded\":true}}},",
                size.columns, size.columns, size.rows, size.rows);
    /* Content, then the old status areas and indicators (ui.c drawStatus), the
     * chrome, and the overlay cell art over everything (render.c). */
    for (int k = 0; k < 6; k++) {
        static const char *const ids[] = {"content", "status", "status-areas", "status-indicators", "chrome", "art-overlay"};
        catalog_put(&t, "{\"op\":\"box\",\"id\":\"shell.%s\",\"parent\":\"shell.%s\",\"kind\":\"stack\","
                        "\"item\":{\"columns\":{\"min\":%u,\"max\":%u,\"bounded\":true},\"rows\":{\"min\":%u,\"max\":%u,\"bounded\":true}}},",
                    ids[k], k == 2 || k == 3 ? "status" : "layers", size.columns, size.columns, size.rows, size.rows);
    }
    catalog_put(&t, "{\"op\":\"box\",\"id\":\"shell.prompt-slot\",\"parent\":\"shell.chrome\",\"kind\":\"stack\",\"vertical\":\"end\","
                    "\"padding\":{\"left\":0,\"top\":0,\"right\":0,\"bottom\":2},"
                    "\"item\":{\"columns\":{\"min\":%u,\"max\":%u,\"bounded\":true},\"rows\":{\"min\":0,\"max\":0,\"bounded\":false}}},",
                size.columns, size.columns);
    if (prompt_active) {
        catalog_put(&t, "{\"op\":\"sdk.prompt\",\"id\":\"shell.prompt\",\"parent\":\"shell.prompt-slot\",\"focusable\":true,\"hitTestable\":true,"
                        "\"flow\":\"marquee\",\"insets\":{\"left\":2,\"right\":1},\"fill\":{\"color\":\"#0b121b\",\"alpha\":0.22},"
                        "\"fillMix\":{\"ink\":\"tinted\"},\"textInk\":{\"color\":\"#e4dacc\",\"alpha\":1},"
                        "\"selection\":{\"color\":\"#43637f\",\"alpha\":0.8},"
                        "\"caret\":{\"shape\":\"tint\",\"color\":\"#aaa0a2\",\"style\":\"weather-breathe\"},\"minRows\":1,\"maxRows\":8,"
                        "\"labels\":[{\"text\":\">\",\"anchor\":\"top-left\",\"maxColumns\":1,\"ink\":{\"color\":\"#bbd7c5\",\"alpha\":1},\"above\":true}],"
                        "\"repaintUs\":20000},");
        const uint32_t over = view ? nt_json_field(view, 0, "prompt") : NT_JSON_NONE;
        if (over != NT_JSON_NONE && nt_json_token(view, over)->type == NT_JSON_OBJECT && nt_json_token(view, over)->count) {
            const NtByteView span = nt_json_span(view, over);
            catalog_put(&t, "{\"op\":\"sdk.prompt\",\"id\":\"shell.prompt\",%.*s},", (int)span.count - 2, span.data + 1);
        }
    } else if (catalog_record(c, "shell.prompt")) catalog_put(&t, "{\"op\":\"remove\",\"id\":\"shell.prompt\"},");
    catalog_put(&t, "{\"op\":\"box\",\"id\":\"shell.header\",\"parent\":\"shell.chrome\",\"kind\":\"stack\","
                    "\"item\":{\"columns\":{\"min\":%u,\"max\":%u,\"bounded\":true},\"rows\":{\"min\":%u,\"max\":%u,\"bounded\":true}}},",
                size.columns, size.columns, header_rows, header_rows);
    catalog_put(&t, "{\"op\":\"box\",\"id\":\"shell.header-bar\",\"parent\":\"shell.header\",\"kind\":\"stack\","
                    "\"item\":{\"columns\":{\"min\":%u,\"max\":%u,\"bounded\":true},\"rows\":{\"min\":1,\"max\":1,\"bounded\":true}},"
                    "\"paintHook\":{\"callback\":\"weather-header\",\"params\":{\"columns\":%u}}},",
                size.columns, size.columns, size.columns);
    catalog_put(&t, "{\"op\":\"box\",\"id\":\"shell.records\",\"parent\":\"shell.layers\",\"kind\":\"stack\","
                    "\"item\":{\"columns\":{\"min\":0,\"max\":0,\"bounded\":true},\"rows\":{\"min\":0,\"max\":0,\"bounded\":true}}}]");
    const NtResult r = catalog_run(c, &t);
    catalog_text_free(&t);
    return r ? r : catalog_refresh_shell_hooks(c);
}

static CatalogShellFollower followers[16];
static size_t follower_count;

NtResult catalog_shell_follow(CatalogShellFollower follower)
{
    for (size_t i = 0; i < follower_count; i++)
        if (followers[i] == follower) return NT_RESULT_OK;
    if (follower_count == sizeof followers / sizeof *followers) return NT_RESULT_OUT_OF_RANGE;
    followers[follower_count++] = follower;
    return NT_RESULT_OK;
}

NtResult catalog_shell(NtSceneContext *c)
{
    const bool fresh = !catalog_record(c, "old.shell");
    NtResult r = shell_sync(c);
    if (!r && fresh) {
        CatalogText t = {0};
        catalog_put(&t, "[{\"op\":\"catalog.shell\",\"id\":\"old.shell\",\"parent\":\"shell.records\",\"seed\":2030},"
                        "{\"op\":\"focus\",\"id\":\"shell.prompt\"}]");
        r = catalog_run(c, &t);
        catalog_text_free(&t);
    }
    for (size_t i = 0; !r && i < follower_count; i++) r = followers[i](c);
    return r;
}

/* ---- old ops ---- */

static const char *record_parent(const Entry *e)
{
    return e->impl.layer ? (!strcmp(e->impl.layer, "content") ? "shell.content" : "shell.chrome") : "shell.records";
}

static NtResult old_check(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    const Entry *e = user;
    if (!e->implemented) {
        char message[128];
        snprintf(message, sizeof message, "old op %s not supported by the catalog vocabulary", e->table->name);
        return nt_scene_context_fail(c, NULL, message);
    }
    for (size_t i = 0; i < e->table->field_count; i++) {
        const NtSceneField *f = &e->table->fields[i];
        if (nt_scene_present(nt_scene_get(a, f->name)) && !listed(e->impl.supported, f->name))
            return nt_scene_context_fail(c, f->name, "old field not supported by the catalog vocabulary");
    }
    return e->impl.check ? e->impl.check(c, a, (void *)&e->impl) : NT_RESULT_OK;
}

static NtResult old_apply(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    const Entry *e = user;
    NtResult r = catalog_shell(c);
    if (r || (e->impl.flags & CATALOG_NO_RECORD)) return r ? r : e->impl.apply ? e->impl.apply(c, a, (void *)&e->impl) : NT_RESULT_OK;
    char id[64];
    catalog_record_id(e->table->name, (e->impl.flags & CATALOG_SINGLETON) ? (double)NAN : nt_scene_number(nt_scene_get(a, "id")), id);
    CatalogText t = {0};
    catalog_put(&t, "{\"op\":\"%s\",\"id\":\"%s\",\"parent\":\"%s\"", e->record_op, id, record_parent(e));
    for (size_t i = 0; i < e->table->field_count; i++) {
        const NtSceneField *f = &e->table->fields[i];
        uint32_t token;
        const NtJson *j = strcmp(f->name, "id") ? nt_scene_json(nt_scene_get(a, f->name), &token) : NULL;
        if (!j) continue;
        const NtByteView span = nt_json_span(j, token);
        const bool reserved = !strcmp(f->name, "parent") || !strcmp(f->name, "role") || !strcmp(f->name, "enabled") ||
                              !strcmp(f->name, "focusable") || !strcmp(f->name, "hitTestable") ||
                              !strcmp(f->name, "paintHook") || !strcmp(f->name, "material");
        catalog_put(&t, ",\"%s%s\":%.*s", reserved ? "old." : "", f->name, (int)span.count, span.data);
    }
    catalog_put(&t, "}");
    r = catalog_run(c, &t);
    catalog_text_free(&t);
    return r ? r : e->impl.apply ? e->impl.apply(c, a, (void *)&e->impl) : NT_RESULT_OK;
}

/* A record with no visual of its own holds an empty node. */
static NtResult record_empty(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)a; (void)user;
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return NT_RESULT_OK;
    const NtBoxLayout box = {.kind = NT_BOX_LAYOUT_STACK};
    NtNodeId out;
    const NtResult r = nt_box_layout_mount(nt_scene_context_tree(c), nt_scene_context_parent(c),
                                           (NtMountOptions){.enabled = false, .focusable = false, .hit_testable = false}, &box, &out);
    return r ? r : nt_scene_context_bind(c, out);
}

static NtResult record_apply(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    const Entry *e = user;
    return e->impl.realize ? e->impl.realize(c, a, user) : record_empty(c, a, user);
}

static const NtSceneField shell_fields[] = {
    {.name = "seed", .type = NT_SCENE_NUMBER, .flags = NT_SCENE_NULLABLE, .help = "The old scene seed."},
};

static NtResult register_old(NtScene *scene, Entry *e)
{
    const NtSceneOp command = {.name = e->table->name, .help = e->implemented ? e->impl.drives : "Old op; not supported by the catalog vocabulary.",
                               .kind = NT_SCENE_OP_COMMAND, .fields = e->table->fields, .field_count = e->table->field_count,
                               .check = old_check, .apply = old_apply, .user = e};
    NtResult r = nt_scene_register(scene, &command);
    if (r || !e->implemented || (e->impl.flags & CATALOG_NO_RECORD)) return r;
    snprintf(e->record_op, sizeof e->record_op, "catalog.%s", e->table->name);
    const NtSceneOp record = {.name = e->record_op, .help = "The merged fields of an old object.", .kind = NT_SCENE_OP_ELEMENT,
                              .fields = e->table->record, .field_count = e->table->record_count, .apply = record_apply, .user = e,
                              .realizes = NULL};
    return nt_scene_register(scene, &record);
}

const CatalogOp *catalog_implementation(const char *name)
{
    const Entry *e = entry_named(name);
    return e && e->implemented ? &e->impl : NULL;
}

NtResult catalog_implement(NtScene *scene, const CatalogOp *op)
{
    Entry *e = entry_named(op->name);
    if (!e || e->shared) return NT_RESULT_INVALID_ARGUMENT;
    e->impl = *op;
    e->implemented = true;
    return register_old(scene, e);
}

NtResult catalog_register(NtScene *scene)
{
    NtResult r = NT_RESULT_OK;
    for (size_t i = 0; !r && i < sizeof renamed_ops / sizeof *renamed_ops; i++) {
        const NtSceneOp *stock = nt_scene_find_op(scene, renamed_ops[i]);
        char name[48];
        snprintf(name, sizeof name, "sdk.%s", renamed_ops[i]);
        if (!stock) return NT_RESULT_WRONG_PHASE;
        NtSceneOp copy = *stock;
        copy.name = name;
        r = nt_scene_find_op(scene, name) ? NT_RESULT_OK : nt_scene_register(scene, &copy);
    }
    for (size_t i = 0; !r && i < OLD_OP_COUNT; i++) {
        Entry *e = entry_named(old_tables[i].name);
        for (size_t k = 0; k < sizeof shared_ops / sizeof *shared_ops; k++)
            if (!strcmp(shared_ops[k], e->table->name)) e->shared = true;
        if (!e->shared && !e->implemented) r = register_old(scene, e);
    }
    static const NtSceneOp shell = {.name = "catalog.shell", .help = "The old default world's own settings.",
                                    .kind = NT_SCENE_OP_ELEMENT, .fields = shell_fields, .field_count = 1, .apply = record_empty};
    return r ? r : nt_scene_register(scene, &shell);
}

/* ---- coverage ---- */

NtResult catalog_coverage(NtScene *scene, NtJsonWriter *w)
{
    nt_json_writer_reset(w);
    nt_json_write_begin(w, '[');
    for (size_t i = 0; i < OLD_OP_COUNT; i++) {
        Entry *e = entry_named(old_tables[i].name);
        const NtSceneOp *op = nt_scene_find_op(scene, e->table->name);
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "op");
        nt_json_write_text(w, e->table->name);
        nt_json_write_key(w, "route");
        nt_json_write_text(w, e->shared ? "scene" : e->implemented ? "catalog" : "unsupported");
        nt_json_write_key(w, "registered");
        nt_json_write_bool(w, op != NULL);
        nt_json_write_key(w, "drives");
        nt_json_write_text(w, e->shared ? (op ? op->help : "") : e->implemented ? e->impl.drives : "");
        nt_json_write_key(w, "supported");
        nt_json_write_begin(w, '[');
        if (e->implemented) {
            const char *p = e->impl.supported;
            while (p && *p) {
                while (*p == ' ') p++;
                const char *end = strchr(p, ' ');
                const size_t k = end ? (size_t)(end - p) : strlen(p);
                if (k) nt_json_write_string(w, (NtByteView){p, k});
                p += k;
            }
        }
        nt_json_write_end(w);
        nt_json_write_key(w, "fixed");
        nt_json_write_text(w, e->implemented && e->impl.fixed ? e->impl.fixed : "");
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
    return nt_json_writer_status(w);
}
