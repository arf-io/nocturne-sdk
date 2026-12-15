/* The spatial library's scene vocabulary, written against the public scene
 * API only, like the graph library's. Tables mirror the options records;
 * absent fields read as the record's zero value. Formulas are named
 * callbacks: a "formula" field names a provider that fills a record's
 * callbacks and their context. */
#include <nocturne/scene_spatial.h>

#include "model_view_internal.h"
#include "scene_backdrop.h"
#include "spatial_mesh_internal.h"
#include "weather_internal.h"
#include "window_background_internal.h"
#include "sky_internal.h"
#include "stage_background_internal.h"
#include "scene_pattern.h"

#include <nocturne/window_background_warp.h>

#include <nocturne/graph_spatial.h>
#include <nocturne/layer_view.h>
#include <nocturne/model_view.h>
#include <nocturne/text.h>

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define FLD(n, t, fl, lo, hi, ch, fb, help_) {.name = n, .type = t, .flags = fl, .minimum = lo, .maximum = hi, .choices = ch, .fallback = fb, .help = help_, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0}
#define OBJ(n, sub, help_) {.name = n, .type = NT_SCENE_OBJECT, .flags = 0, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = help_, .fields = sub, .field_count = sizeof sub / sizeof *sub, .min_items = 0, .max_items = 0, .property = 0}
#define LST(n, sub, lo, hi, help_) {.name = n, .type = NT_SCENE_OBJECT, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = help_, .fields = sub, .field_count = sizeof sub / sizeof *sub, .min_items = lo, .max_items = hi, .property = 0}
#define TUP(n, sub, fl, lo, hi, help_) {.name = n, .type = NT_SCENE_TUPLE, .flags = fl, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = help_, .fields = sub, .field_count = sizeof sub / sizeof *sub, .min_items = lo, .max_items = hi, .property = 0}
#define CBK(n, kind_, fl, help_) {.name = n, .type = NT_SCENE_CALLBACK, .flags = fl, .minimum = 0, .maximum = 0, .choices = kind_, .fallback = NULL, .help = help_, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0}
#define RES(n, ops, fl, help_) {.name = n, .type = NT_SCENE_RESOURCE, .flags = fl, .minimum = 0, .maximum = 0, .choices = ops, .fallback = NULL, .help = help_, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0}
#define NUM(n, help) FLD(n, NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, help)
#define INT(n, lo, hi, help) FLD(n, NT_SCENE_INTEGER, B, lo, hi, NULL, NULL, help)
#define BOOL(n, help) FLD(n, NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, help)
#define COLOR(n, help) FLD(n, NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, help)
#define CHOICE(n, ch, help) FLD(n, NT_SCENE_CHOICE, 0, 0, 0, ch, NULL, help)
#define COUNT(t) (sizeof t / sizeof *t)
#define US 86400000000.0
/* A time on the tree's clock, not a duration: up to the latest scene time, 2^53 - 1 us. */
#define CLOCK 9007199254740991.0
#define ID 9007199254740991.0
enum { B = NT_SCENE_BOUNDED, R = NT_SCENE_REQUIRED, L = NT_SCENE_LIST };

#define EASINGS "linear ease-in ease-out ease-in-out smooth smoother sine step-start step-end cubic-in-out bounce-out"
#define AVERAGES "linear srgb srgb-floor oklab oklch hsl last"
#define SAMPLINGS "cell half-block braille hybrid"

typedef NtResult (*Provider)(void *instance, void *record);

static NtResult provide(NtSceneContext *c, NtSceneArg arg, void *record)
{
    if (!nt_scene_present(arg)) return NT_RESULT_OK;
    const NtSceneCallback *cb;
    void *instance;
    NtResult r = nt_scene_context_instance(c, arg, &cb, &instance);
    if (r) return r;
    return ((Provider)cb->function)(instance, record) ? nt_scene_context_fail(c, arg.field->name, "Formula provider failed")
                                                        : NT_RESULT_OK;
}

static void (*function_of(NtSceneContext *c, NtSceneArg arg, void **user))(void)
{
    const NtSceneCallback *cb;
    *user = NULL;
    if (!nt_scene_present(arg) || nt_scene_context_instance(c, arg, &cb, user)) return NULL;
    return cb->function;
}

static double num(NtSceneArg o, const char *name) { return nt_scene_number(nt_scene_member(o, name)); }
static int64_t integer(NtSceneArg o, const char *name) { return nt_scene_integer(nt_scene_member(o, name)); }
static bool flag(NtSceneArg o, const char *name) { return nt_scene_bool(nt_scene_member(o, name)); }
static size_t choice(NtSceneArg o, const char *name) { return nt_scene_choice(nt_scene_member(o, name)); }
static NtRgba color(NtSceneArg o, const char *name) { return nt_scene_color(nt_scene_member(o, name)); }

/* ---- shared records ---- */

static const NtSceneField xyz_items[] = { NUM("x", NULL), NUM("y", NULL), NUM("z", NULL) };
static const NtSceneField uv_items[] = { NUM("u", NULL), NUM("v", NULL) };
#define VEC3(n, help) TUP(n, xyz_items, 0, 0, 0, help)
static NtVec3 vec3_of(NtSceneArg t)
{
    return (NtVec3){nt_scene_number(nt_scene_item(t, 0)), nt_scene_number(nt_scene_item(t, 1)), nt_scene_number(nt_scene_item(t, 2))};
}
static const NtSceneField size_fields[] = {
    FLD("columns", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL), FLD("rows", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL),
};
static NtCellSize cells_of(NtSceneArg o) { return (NtCellSize){(uint32_t)integer(o, "columns"), (uint32_t)integer(o, "rows")}; }
static const NtSceneField point_fields[] = {
    INT("x", -2147483647.0, 2147483647.0, NULL), INT("y", -2147483647.0, 2147483647.0, NULL),
};
static const NtSceneField rect_fields[] = {
    INT("x", -2147483647.0, 2147483647.0, NULL), INT("y", -2147483647.0, 2147483647.0, NULL),
    INT("columns", 0, 4294967295.0, NULL), INT("rows", 0, 4294967295.0, NULL),
};
static NtCellRect rect_of(NtSceneArg o)
{
    return (NtCellRect){{(int32_t)integer(o, "x"), (int32_t)integer(o, "y")}, {(uint32_t)integer(o, "columns"), (uint32_t)integer(o, "rows")}};
}
static const NtSceneField sample_fields[] = { CHOICE("mode", SAMPLINGS, NULL), CHOICE("average", AVERAGES, NULL) };
static NtSampleOptions sample_of(NtSceneArg o)
{
    return (NtSampleOptions){.mode = (NtSamplingMode)choice(o, "mode"), .average = (NtSampleAverage)choice(o, "average")};
}
static const NtSceneField camera_fields[] = {
    VEC3("position", NULL), VEC3("right", NULL), VEC3("up", NULL), VEC3("backward", NULL), NUM("tolerance", NULL),
    VEC3("target", "With target, the camera looks at it from position (nt_spatial_camera_look_at) and the basis is derived."),
    VEC3("upHint", "Up hint of a look-at camera; absent is +y."),
};
static NtResult camera_of(NtSceneArg o, NtSpatialCamera *out)
{
    if (nt_scene_present(nt_scene_member(o, "target"))) {
        const NtVec3 hint = nt_scene_present(nt_scene_member(o, "upHint")) ? vec3_of(nt_scene_member(o, "upHint")) : (NtVec3){0, 1, 0};
        return nt_spatial_camera_look_at(vec3_of(nt_scene_member(o, "position")), vec3_of(nt_scene_member(o, "target")), hint, out);
    }
    *out = (NtSpatialCamera){.position = vec3_of(nt_scene_member(o, "position")), .right = vec3_of(nt_scene_member(o, "right")),
                             .up = vec3_of(nt_scene_member(o, "up")), .backward = vec3_of(nt_scene_member(o, "backward")), .tolerance = num(o, "tolerance")};
    return NT_RESULT_OK;
}
static const NtSceneField projection_fields[] = {
    CHOICE("kind", "perspective orthographic", NULL), NUM("halfWidth", NULL), NUM("halfHeight", NULL),
    NUM("near", NULL), NUM("far", NULL),
};
static NtSpatialProjection projection_of(NtSceneArg o)
{
    return (NtSpatialProjection){.kind = (NtSpatialProjectionKind)choice(o, "kind"), .half_width = num(o, "halfWidth"), .half_height = num(o, "halfHeight"),
                                 .near_depth = num(o, "near"), .far_depth = num(o, "far")};
}
static const NtSceneField row3_items[] = { VEC3("row0", NULL), VEC3("row1", NULL), VEC3("row2", NULL) };
static const NtSceneField transform_fields[] = {
    TUP("linear", row3_items, 0, 0, 0, "Three rows of the linear part."), VEC3("translation", NULL),
    VEC3("pivot", "With scale, rotationAxis or rotationRadians: scale, rotate about the pivot, then translate."),
    VEC3("scale", NULL), VEC3("rotationAxis", NULL), NUM("rotationRadians", NULL),
};
static NtResult transform_of(NtSceneArg o, NtSpatialTransform *out)
{
    memset(out, 0, sizeof *out);
    if (!nt_scene_present(o)) return NT_RESULT_OK;
    if (nt_scene_present(nt_scene_member(o, "scale")) || nt_scene_present(nt_scene_member(o, "rotationAxis")) ||
        nt_scene_present(nt_scene_member(o, "rotationRadians")) || nt_scene_present(nt_scene_member(o, "pivot"))) {
        NtSpatialTransformOptions t = nt_spatial_transform_options_default();
        if (nt_scene_present(nt_scene_member(o, "translation"))) t.translation = vec3_of(nt_scene_member(o, "translation"));
        if (nt_scene_present(nt_scene_member(o, "pivot"))) t.pivot = vec3_of(nt_scene_member(o, "pivot"));
        if (nt_scene_present(nt_scene_member(o, "scale"))) t.scale = vec3_of(nt_scene_member(o, "scale"));
        if (nt_scene_present(nt_scene_member(o, "rotationAxis"))) t.rotation_axis = vec3_of(nt_scene_member(o, "rotationAxis"));
        t.rotation_radians = num(o, "rotationRadians");
        return nt_spatial_transform_create(&t, out);
    }
    const NtSceneArg linear = nt_scene_member(o, "linear");
    for (size_t r = 0; r < 3; r++) {
        const NtVec3 row = vec3_of(nt_scene_item(linear, r));
        out->linear[r][0] = row.x;
        out->linear[r][1] = row.y;
        out->linear[r][2] = row.z;
    }
    out->translation = vec3_of(nt_scene_member(o, "translation"));
    return NT_RESULT_OK;
}
static const NtSceneField light_fields[] = { VEC3("direction", "Travel direction; zero leaves colors unlit."),
                                             FLD("ambient", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, "Light every face gets, 0 to 1."), BOOL("viewSpace", NULL) };
static NtSpatialLight light_of(NtSceneArg o)
{
    return (NtSpatialLight){.direction = vec3_of(nt_scene_member(o, "direction")), .ambient = num(o, "ambient"), .view_space = flag(o, "viewSpace")};
}
static const NtSceneField composite_fields[] = {
    CHOICE("blend", "normal multiply screen overlay darken lighten color-dodge color-burn hard-light soft-light difference "
           "exclusion hue saturation color luminosity add subtract divide linear-burn linear-light vivid-light pin-light "
           "hard-mix darker-color lighter-color dissolve", NULL),
    CHOICE("operation", "source-over source destination clear source-in source-out source-atop destination-over "
           "destination-in destination-out destination-atop xor lighter", NULL),
    CHOICE("space", "srgb linear-srgb hsl hsv oklab oklch cmyk", NULL),
    CHOICE("gamut", "clip reduce-chroma reject", NULL),
    CHOICE("hue", "shorter longer increasing decreasing", NULL),
    INT("seed", 0, ID, NULL), INT("sampleIndex", 0, ID, NULL),
};
static NtCompositeOptions composite_of(NtSceneArg o)
{
    return (NtCompositeOptions){.blend = (NtBlendMode)choice(o, "blend"), .operation = (NtCompositeOperator)choice(o, "operation"),
                                .space = (NtColorSpace)choice(o, "space"), .gamut = (NtGamutPolicy)choice(o, "gamut"),
                                .hue = (NtHueInterpolation)choice(o, "hue"), .seed = (uint64_t)integer(o, "seed"), .sample_index = (uint64_t)integer(o, "sampleIndex")};
}
static const NtSceneField lines_fields[] = {
    {.name = "points", .type = NT_SCENE_TUPLE, .flags = L, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "Consecutive pairs, or a strip.", .fields = xyz_items, .field_count = 3, .min_items = 0, .max_items = 65536, .property = 0},
    {.name = "colors", .type = NT_SCENE_COLOR, .flags = L, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "One per point.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 65536, .property = 0},
    COLOR("color", NULL), BOOL("strip", NULL), NUM("depthBias", NULL), OBJ("transform", transform_fields, NULL),
    INT("objectId", 0, ID, NULL), INT("owner", 0, 4294967295.0, NULL),
};
static const NtSceneField points_fields[] = {
    {.name = "points", .type = NT_SCENE_TUPLE, .flags = L, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = NULL, .fields = xyz_items, .field_count = 3, .min_items = 0, .max_items = 65536, .property = 0},
    {.name = "colors", .type = NT_SCENE_COLOR, .flags = L, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "One per point.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 65536, .property = 0},
    COLOR("color", NULL), NUM("radius", "Samples."), NUM("worldRadius", NULL), NUM("depthBias", NULL),
    OBJ("transform", transform_fields, NULL), INT("objectId", 0, ID, NULL), INT("owner", 0, 4294967295.0, NULL),
};

/* Geometry arrays live as long as the realization that set them. */
static NtResult lines_of(NtSceneContext *c, NtSceneArg list, NtSpatialLines **out, size_t *count)
{
    const size_t n = nt_scene_items(list);
    *out = NULL;
    *count = n;
    if (!n) return NT_RESULT_OK;
    NtResult r = nt_scene_context_keep(c, n * sizeof **out, (void **)out);
    for (size_t i = 0; !r && i < n; i++) {
        const NtSceneArg o = nt_scene_item(list, i), pts = nt_scene_member(o, "points"), cols = nt_scene_member(o, "colors");
        NtSpatialLines *l = &(*out)[i];
        NtVec3 *p = NULL;
        NtRgba *k = NULL;
        NtSpatialTransform *t = NULL;
        const size_t np = nt_scene_items(pts), nc = nt_scene_items(cols);
        if (np && (r = nt_scene_context_keep(c, np * sizeof *p, (void **)&p))) break;
        if (nc && (r = nt_scene_context_keep(c, nc * sizeof *k, (void **)&k))) break;
        if (nc && nc != np) { r = nt_scene_context_fail(c, "lines", "One color per point"); break; }
        for (size_t j = 0; j < np; j++) p[j] = vec3_of(nt_scene_item(pts, j));
        for (size_t j = 0; j < nc; j++) k[j] = nt_scene_color(nt_scene_item(cols, j));
        if (nt_scene_present(nt_scene_member(o, "transform"))) {
            if ((r = nt_scene_context_keep(c, sizeof *t, (void **)&t)) || (r = transform_of(nt_scene_member(o, "transform"), t))) break;
        }
        *l = (NtSpatialLines){.points = p, .count = np, .colors = k, .color = color(o, "color"), .strip = flag(o, "strip"), .depth_bias = num(o, "depthBias"), .transform = t,
                              .object_id = (uint64_t)integer(o, "objectId"), .owner = (NtOwnerToken)integer(o, "owner")};
    }
    return r;
}

static NtResult one_points(NtSceneContext *c, NtSceneArg o, NtSpatialPoints *out)
{
    const NtSceneArg pts = nt_scene_member(o, "points"), cols = nt_scene_member(o, "colors");
    const size_t np = nt_scene_items(pts), nc = nt_scene_items(cols);
    NtVec3 *p = NULL;
    NtRgba *k = NULL;
    NtSpatialTransform *t = NULL;
    NtResult r = NT_RESULT_OK;
    if (nc && nc != np) return nt_scene_context_fail(c, "points", "One color per point");
    if (np && (r = nt_scene_context_keep(c, np * sizeof *p, (void **)&p))) return r;
    if (nc && (r = nt_scene_context_keep(c, nc * sizeof *k, (void **)&k))) return r;
    for (size_t j = 0; j < np; j++) p[j] = vec3_of(nt_scene_item(pts, j));
    for (size_t j = 0; j < nc; j++) k[j] = nt_scene_color(nt_scene_item(cols, j));
    if (nt_scene_present(nt_scene_member(o, "transform")) &&
        ((r = nt_scene_context_keep(c, sizeof *t, (void **)&t)) || (r = transform_of(nt_scene_member(o, "transform"), t)))) return r;
    *out = (NtSpatialPoints){.points = p, .count = np, .colors = k, .color = color(o, "color"), .radius = num(o, "radius"), .world_radius = num(o, "worldRadius"), .depth_bias = num(o, "depthBias"), .transform = t,
                             .object_id = (uint64_t)integer(o, "objectId"), .owner = (NtOwnerToken)integer(o, "owner")};
    return NT_RESULT_OK;
}

typedef NtResult (*PointsFormula)(void *instance, NtTimeUs now, const NtSpatialPoints **points, size_t *count);

/* Data point sets followed by a formula's sets at the scene time. */
static NtResult points_of(NtSceneContext *c, NtSceneArg list, NtSceneArg formula, NtSpatialPoints **out, size_t *count)
{
    const NtSpatialPoints *extra = NULL;
    size_t more = 0;
    void *user;
    PointsFormula f = (PointsFormula)function_of(c, formula, &user);
    NtResult r = f ? f(user, nt_scene_context_time(c), &extra, &more) : NT_RESULT_OK;
    if (r) return nt_scene_context_fail(c, "pointsFormula", "Points formula failed");
    const size_t n = nt_scene_items(list);
    *out = NULL;
    *count = n + more;
    if (!*count) return NT_RESULT_OK;
    if ((r = nt_scene_context_keep(c, *count * sizeof **out, (void **)out))) return r;
    for (size_t i = 0; !r && i < n; i++) r = one_points(c, nt_scene_item(list, i), &(*out)[i]);
    if (more) memcpy(*out + n, extra, more * sizeof *extra);
    return r;
}

/* ---- resources: mesh and image ---- */

static const NtSceneField vertex_fields[] = { VEC3("position", NULL), {.name = "uv", .type = NT_SCENE_TUPLE, .flags = 0, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = NULL, .fields = uv_items, .field_count = 2, .min_items = 0, .max_items = 0, .property = 0} };
static const NtSceneField index_items[] = { INT("a", 0, 4294967295.0, NULL), INT("b", 0, 4294967295.0, NULL), INT("c", 0, 4294967295.0, NULL) };
static const NtSceneField face_fields[] = { TUP("indices", index_items, R, 0, 0, NULL), INT("primitiveId", 0, ID, NULL) };
static const NtSceneField mesh_fields[] = {
    FLD("obj", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, "Wavefront OBJ text (v x y z [r g b], f ...)."),
    FLD("objBase64", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, "The same, base64."),
    BOOL("strictPolygons", "Reject nonplanar and self-crossing polygons."),
    LST("vertices", vertex_fields, 0, 1048576, "Without OBJ: vertices."), LST("faces", face_fields, 0, 1048576, NULL),
    {.name = "vertexColors", .type = NT_SCENE_COLOR, .flags = L, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = NULL, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 1048576, .property = 0},
    {.name = "faceColors", .type = NT_SCENE_COLOR, .flags = L, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = NULL, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 1048576, .property = 0},
};

static void mesh_destroy(void *object) { nt_spatial_mesh_destroy(object); }

static NtResult op_mesh(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtSpatialMesh *mesh = NULL;
    const NtSpatialObjOptions obj = {.strict_polygons = nt_scene_bool(nt_scene_get(a, "strictPolygons"))};
    NtResult r;
    size_t line = 0;
    const char *reason = NULL;
    const char *field = nt_scene_present(nt_scene_get(a, "obj")) ? "obj" : "objBase64";
    if (nt_scene_present(nt_scene_get(a, "obj"))) r = spatial_obj_decode(NULL, nt_scene_text(nt_scene_get(a, "obj")), &obj, &mesh, &line, &reason);
    else if (nt_scene_present(nt_scene_get(a, "objBase64"))) {
        const NtByteView text = nt_scene_text(nt_scene_get(a, "objBase64"));
        size_t n = 0;
        char *bytes = NULL;
        r = nt_base64_decode(text, NULL, 0, &n);
        if (!r && !(bytes = malloc(n ? n : 1))) r = NT_RESULT_ALLOCATION_FAILED;
        if (!r) r = nt_base64_decode(text, bytes, n, &n);
        if (r && r != NT_RESULT_ALLOCATION_FAILED) { free(bytes); return nt_scene_context_fail(c, field, "Not base64"); }
        if (!r) r = spatial_obj_decode(NULL, (NtByteView){bytes, n}, &obj, &mesh, &line, &reason);
        free(bytes);
    } else {
        const NtSceneArg vl = nt_scene_get(a, "vertices"), fl = nt_scene_get(a, "faces");
        const NtSceneArg vc = nt_scene_get(a, "vertexColors"), fc = nt_scene_get(a, "faceColors");
        const size_t nv = nt_scene_items(vl), nf = nt_scene_items(fl), nvc = nt_scene_items(vc), nfc = nt_scene_items(fc);
        if ((nvc && nvc != nv) || (nfc && nfc != nf)) return nt_scene_context_fail(c, NULL, "One color per vertex or face");
        NtSpatialVertex *v = calloc(nv ? nv : 1, sizeof *v);
        NtSpatialFace *f = calloc(nf ? nf : 1, sizeof *f);
        NtRgba *cv = calloc(nvc ? nvc : 1, sizeof *cv), *cf = calloc(nfc ? nfc : 1, sizeof *cf);
        r = v && f && cv && cf ? NT_RESULT_OK : NT_RESULT_ALLOCATION_FAILED;
        for (size_t i = 0; !r && i < nv; i++) {
            const NtSceneArg o = nt_scene_item(vl, i), uv = nt_scene_member(o, "uv");
            v[i] = (NtSpatialVertex){.position = vec3_of(nt_scene_member(o, "position")), .uv = {nt_scene_number(nt_scene_item(uv, 0)), nt_scene_number(nt_scene_item(uv, 1))}};
        }
        for (size_t i = 0; !r && i < nf; i++) {
            const NtSceneArg o = nt_scene_item(fl, i), ix = nt_scene_member(o, "indices");
            f[i] = (NtSpatialFace){.indices = {(uint32_t)nt_scene_integer(nt_scene_item(ix, 0)), (uint32_t)nt_scene_integer(nt_scene_item(ix, 1)),
                                    (uint32_t)nt_scene_integer(nt_scene_item(ix, 2))}, .primitive_id = (uint64_t)integer(o, "primitiveId")};
        }
        for (size_t i = 0; !r && i < nvc; i++) cv[i] = nt_scene_color(nt_scene_item(vc, i));
        for (size_t i = 0; !r && i < nfc; i++) cf[i] = nt_scene_color(nt_scene_item(fc, i));
        const NtSpatialMeshData data = {.vertices = v, .vertex_count = nv, .faces = f, .face_count = nf, .vertex_colors = nvc ? cv : NULL, .face_colors = nfc ? cf : NULL};
        if (!r) r = nt_spatial_mesh_create(NULL, &data, &mesh);
        free(v); free(f); free(cv); free(cf);
    }
    if (r && reason) {
        /* The file's own fault, located: what a person needs to mend it. */
        char message[200];
        if (line) snprintf(message, sizeof message, "OBJ line %zu: %s", line, reason);
        else snprintf(message, sizeof message, "OBJ: %s", reason);
        return nt_scene_context_fail(c, field, message);
    }
    if (r) return nt_scene_context_fail(c, NULL, "Mesh rejected");
    return nt_scene_context_provide(c, mesh, mesh_destroy);
}

typedef struct Image { NtImageView view; NtRgba pixels[]; } Image;
static const NtSceneField image_fields[] = {
    OBJ("size", size_fields, NULL),
    {.name = "pixels", .type = NT_SCENE_COLOR, .flags = L | R, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "Row-major, columns times rows.", .fields = NULL, .field_count = 0, .min_items = 1, .max_items = 16777216, .property = 0},
};

static NtResult op_image(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtCellSize size = cells_of(nt_scene_get(a, "size"));
    const NtSceneArg px = nt_scene_get(a, "pixels");
    const size_t n = nt_scene_items(px);
    if ((uint64_t)size.columns * size.rows != n) return nt_scene_context_fail(c, "pixels", "Pixel count must be columns times rows");
    Image *image = malloc(sizeof *image + n * sizeof *image->pixels);
    if (!image) return NT_RESULT_ALLOCATION_FAILED;
    for (size_t i = 0; i < n; i++) image->pixels[i] = nt_scene_color(nt_scene_item(px, i));
    image->view = (NtImageView){.pixels = image->pixels, .size = size, .stride = size.columns, .count = n};
    return nt_scene_context_provide(c, image, free);
}

/* ---- graph scene ---- */

static const NtSceneField row_fields[] = {
    FLD("text", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL), COLOR("color", "Alpha scales coverage."),
    INT("indent", 0, 65535, NULL), INT("width", 0, 65535, NULL), INT("gap", 0, 65535, "Blank lines after."),
    INT("link", 0, ID, "A node the row's cells hit as."),
};
static const NtSceneField border_fields[] = {
    CHOICE("style", "square rounded double heavy ascii", "A stock stroke set; strokes override it."),
    FLD("horizontal", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL), FLD("vertical", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL),
    FLD("topLeft", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL), FLD("topRight", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL),
    FLD("bottomLeft", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL), FLD("bottomRight", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL),
};
static NtBorderGlyphs border_of(NtSceneArg o)
{
    NtBorderGlyphs g;
    memset(&g, 0, sizeof g);
    if (nt_scene_present(nt_scene_member(o, "style"))) g = nt_border_glyphs((NtBorderStyle)choice(o, "style"));
    static const char *const names[] = {"horizontal", "vertical", "topLeft", "topRight", "bottomLeft", "bottomRight"};
    NtGlyph *slots[] = {&g.horizontal, &g.vertical, &g.top_left, &g.top_right, &g.bottom_left, &g.bottom_right};
    for (int i = 0; i < 6; i++)
        if (nt_scene_present(nt_scene_member(o, names[i]))) *slots[i] = nt_scene_glyph(nt_scene_member(o, names[i]));
    return g;
}
static const NtSceneField insets_fields[] = {
    INT("left", 0, 65535, NULL), INT("top", 0, 65535, NULL), INT("right", 0, 65535, NULL), INT("bottom", 0, 65535, NULL),
};
static const NtSceneField width_fields[] = {
    FLD("ambiguous", NT_SCENE_INTEGER, B, 1, 2, NULL, NULL, NULL), FLD("emoji", NT_SCENE_INTEGER, B, 1, 2, NULL, NULL, NULL),
};
static const NtSceneField card_fields[] = {
    LST("rows", row_fields, 0, NT_GRAPH_SCENE_MAX_ROWS, NULL), OBJ("padding", insets_fields, NULL),
    INT("minColumns", 0, 65535, NULL), INT("maxColumns", 0, 65535, NULL), INT("minRows", 0, 65535, NULL), INT("maxRows", 0, 65535, NULL),
    BOOL("bordered", NULL), OBJ("border", border_fields, "Empty strokes select the rounded ones."), COLOR("borderColor", NULL),
    COLOR("fill", NULL), NUM("fillOpacity", NULL), NUM("inkOpacity", NULL), BOOL("hidden", NULL), BOOL("placed", NULL),
    OBJ("origin", point_fields, NULL), OBJ("width", width_fields, "Zero members select one column."),
    INT("fixedRows", 0, NT_GRAPH_SCENE_MAX_ROWS, NULL), INT("scroll", 0, 65535, NULL),
};
static const NtSceneField gnode_fields[] = {
    INT("id", 1, ID, NULL), BOOL("pinned", NULL), VEC3("position", NULL), NUM("width", NULL), NUM("height", NULL),
    VEC3("from", "Where a transition starts."), OBJ("card", card_fields, NULL),
};
static const NtSceneField gedge_fields[] = {
    INT("source", 1, ID, NULL), INT("target", 1, ID, NULL), NUM("weight", NULL), COLOR("color", NULL),
    NUM("opacity", NULL), NUM("selectedOpacity", NULL), NUM("tip", NULL),
};
static const NtSceneField packed_fields[] = {
    INT("seed", 0, 4294967295.0, NULL), INT("iterations", 0, 800, NULL), INT("sweeps", 0, 24, NULL), NUM("nodeGap", NULL),
    NUM("layerGap", NULL), NUM("depthGap", NULL), NUM("repulsion", NULL), NUM("spring", NULL), NUM("linkLength", NULL),
    NUM("damping", NULL), NUM("timeStep", NULL), NUM("collision", NULL), BOOL("exact", NULL),
};
static const NtSceneField grid_fields[] = {
    NUM("spacing", NULL), NUM("pitchX", NULL), NUM("pitchY", NULL), NUM("stagger", NULL), VEC3("origin", NULL),
    INT("iterations", 0, 512, NULL), INT("seed", 0, 4294967295.0, NULL), BOOL("exact", NULL),
};
static const NtSceneField glayout_fields[] = {
    CHOICE("kind", "packed grid callback", NULL), CHOICE("mode", "layered force radial", NULL), CHOICE("axis", "down across", NULL),
    BOOL("flat", NULL), OBJ("packed", packed_fields, NULL), OBJ("grid", grid_fields, NULL),
    CBK("math", "graph-math", 0, "Numeric kernels provider."), CBK("place", "graph-place", 0, "A layout callback for kind callback."),
};
static const NtSceneField layer_view_record_fields[] = {
    VEC3("position", NULL), VEC3("right", NULL), VEC3("up", NULL), VEC3("forward", NULL),
    {.name = "center", .type = NT_SCENE_TUPLE, .flags = 0, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "Sample coordinates of the view axis.", .fields = uv_items, .field_count = 2, .min_items = 0, .max_items = 0, .property = 0},
    NUM("focal", NULL), NUM("scale", NULL), NUM("nearPlane", NULL), NUM("farPlane", NULL), BOOL("orthographic", NULL),
};
static NtLayerCamera layer_view_of(NtSceneArg o)
{
    const NtSceneArg center = nt_scene_member(o, "center");
    return (NtLayerCamera){.position = vec3_of(nt_scene_member(o, "position")), .right = vec3_of(nt_scene_member(o, "right")), .up = vec3_of(nt_scene_member(o, "up")),
                         .forward = vec3_of(nt_scene_member(o, "forward")),
                         .center = {nt_scene_number(nt_scene_item(center, 0)), nt_scene_number(nt_scene_item(center, 1))},
                         .focal = num(o, "focal"), .scale = num(o, "scale"), .near_plane = num(o, "nearPlane"), .far_plane = num(o, "farPlane"), .orthographic = flag(o, "orthographic")};
}
static const NtSceneField tag_fields_graph[] = {
    INT("owner", 0, 4294967295.0, NULL), CHOICE("role", "fill detail blade", NULL), INT("priority", 0, 255, NULL),
    CHOICE("sampling", SAMPLINGS, NULL),
};
static const NtSceneField graph_raster_fields[] = {
    INT("layers", 0, 64, NULL), INT("keptLayers", 0, 64, NULL), NUM("depthScale", NULL), INT("mergeDepth", 0, 4294967295.0, NULL),
    CHOICE("sampling", SAMPLINGS, NULL),
};
static const NtSceneField focus_fields[] = {
    BOOL("enabled", NULL), INT("durationUs", 0, US, NULL), CHOICE("easing", EASINGS, NULL), VEC3("anchor", NULL),
    NUM("minDepth", NULL), NUM("maxDepth", NULL), OBJ("minCard", size_fields, NULL), OBJ("gap", size_fields, NULL),
    INT("columnsWidth", 0, 65535, NULL), NUM("rows", NULL), NUM("top", NULL),
};
static const NtSceneField graph_scene_fields[] = {
    LST("nodes", gnode_fields, 0, NT_GRAPH_SPATIAL_MAX_NODES, NULL), LST("edges", gedge_fields, 0, NT_GRAPH_SPATIAL_MAX_EDGES, NULL),
    BOOL("fixed", NULL), OBJ("layout", glayout_fields, NULL), INT("transitionStart", 0, CLOCK, NULL), INT("transitionUs", 0, US, NULL),
    CHOICE("easing", EASINGS, NULL), OBJ("view", layer_view_record_fields, "The raster view; zero frames the graph."),
    OBJ("raster", graph_raster_fields, NULL), COLOR("background", NULL), OBJ("edgeTag", tag_fields_graph, NULL),
    NUM("tipSize", "Edge dot world radius."),
    CBK("underlay", "graph-underlay", 0, "Draws into the raster before the edges (a sky)."),
    OBJ("cardClip", rect_fields, NULL), CHOICE("order", "depth input", NULL), INT("selected", 0, ID, NULL), INT("hovered", 0, ID, NULL),
    OBJ("focus", focus_fields, NULL), CBK("card", "graph-card", 0, "Restyles, moves or hides any card every frame."),
    LST("overlays", card_fields, 0, 64, "Cards drawn over everything, at their origins."),
    OBJ("preferred", size_fields, NULL),
};

/* Text the view borrows until its next set: a copy kept with the realization. */
static NtByteView kept_text(NtSceneContext *c, NtSceneArg arg)
{
    const NtByteView t = nt_scene_text(arg);
    char *copy;
    if (!t.count || nt_scene_context_keep(c, t.count, (void **)&copy)) return (NtByteView){"", 0};
    memcpy(copy, t.data, t.count);
    return (NtByteView){copy, t.count};
}

static NtGraphSceneCard card_of(NtSceneContext *c, NtSceneArg o)
{
    NtGraphSceneCard k;
    memset(&k, 0, sizeof k);
    const NtSceneArg rows = nt_scene_member(o, "rows");
    for (size_t i = 0; i < nt_scene_items(rows) && i < NT_GRAPH_SCENE_MAX_ROWS; i++) {
        const NtSceneArg row = nt_scene_item(rows, i);
        k.rows[k.row_count++] = (NtGraphSceneRow){.text = kept_text(c, nt_scene_member(row, "text")), .color = color(row, "color"),
                                                  .indent = (uint32_t)integer(row, "indent"), .width = (uint32_t)integer(row, "width"),
                                                  .gap = (uint32_t)integer(row, "gap"), .link = (uint64_t)integer(row, "link")};
    }
    const NtSceneArg pad = nt_scene_member(o, "padding"), origin = nt_scene_member(o, "origin"), width = nt_scene_member(o, "width");
    k.padding = (NtBoxInsets){.left = (uint32_t)integer(pad, "left"), .top = (uint32_t)integer(pad, "top"), .right = (uint32_t)integer(pad, "right"),
                              .bottom = (uint32_t)integer(pad, "bottom")};
    k.min_columns = (uint32_t)integer(o, "minColumns");
    k.max_columns = (uint32_t)integer(o, "maxColumns");
    k.min_rows = (uint32_t)integer(o, "minRows");
    k.max_rows = (uint32_t)integer(o, "maxRows");
    k.bordered = flag(o, "bordered");
    k.border = border_of(nt_scene_member(o, "border"));
    k.border_color = color(o, "borderColor");
    k.fill = color(o, "fill");
    k.fill_opacity = num(o, "fillOpacity");
    k.ink_opacity = num(o, "inkOpacity");
    k.hidden = flag(o, "hidden");
    k.placed = flag(o, "placed");
    k.origin = (NtCellPoint){(int32_t)integer(origin, "x"), (int32_t)integer(origin, "y")};
    k.width = (NtWidthPolicy){.ambiguous = (NtWidthChoice)integer(width, "ambiguous"), .emoji = (NtWidthChoice)integer(width, "emoji")};
    k.fixed_rows = (uint32_t)integer(o, "fixedRows");
    k.scroll = (uint32_t)integer(o, "scroll");
    return k;
}

static NtResult op_graph_scene(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtGraphSceneOptions o;
    memset(&o, 0, sizeof o);
    const NtSceneArg nodes = nt_scene_get(a, "nodes"), edges = nt_scene_get(a, "edges"), layout = nt_scene_get(a, "layout");
    const NtSceneArg overlays = nt_scene_get(a, "overlays");
    const size_t nn = nt_scene_items(nodes), ne = nt_scene_items(edges), no = nt_scene_items(overlays);
    NtGraphSceneNode *node = NULL;
    NtGraphSceneEdge *edge = NULL;
    NtGraphSceneCard *overlay = NULL;
    NtResult r = NT_RESULT_OK;
    if (nn) r = nt_scene_context_keep(c, nn * sizeof *node, (void **)&node);
    if (!r && ne) r = nt_scene_context_keep(c, ne * sizeof *edge, (void **)&edge);
    if (!r && no) r = nt_scene_context_keep(c, no * sizeof *overlay, (void **)&overlay);
    for (size_t i = 0; !r && i < nn; i++) {
        const NtSceneArg d = nt_scene_item(nodes, i);
        node[i] = (NtGraphSceneNode){.node = {.id = (uint64_t)integer(d, "id"), .pinned = flag(d, "pinned"), .position = vec3_of(nt_scene_member(d, "position")),
                                      .width = num(d, "width"), .height = num(d, "height")},
                                     .from = vec3_of(nt_scene_member(d, "from")), .card = card_of(c, nt_scene_member(d, "card"))};
    }
    for (size_t i = 0; !r && i < ne; i++) {
        const NtSceneArg d = nt_scene_item(edges, i);
        edge[i] = (NtGraphSceneEdge){.edge = {.source = (uint64_t)integer(d, "source"), .target = (uint64_t)integer(d, "target"), .weight = num(d, "weight")},
                                     .color = color(d, "color"), .opacity = num(d, "opacity"), .selected_opacity = num(d, "selectedOpacity"), .tip = num(d, "tip")};
    }
    for (size_t i = 0; !r && i < no; i++) overlay[i] = card_of(c, nt_scene_item(overlays, i));
    if (r) return r;
    o.nodes = node;
    o.node_count = nn;
    o.edges = edge;
    o.edge_count = ne;
    o.overlays = overlay;
    o.overlay_count = no;
    o.fixed = nt_scene_bool(nt_scene_get(a, "fixed"));
    const NtSceneArg packed = nt_scene_member(layout, "packed"), grid = nt_scene_member(layout, "grid");
    o.layout.kind = (NtGraphSpatialKind)choice(layout, "kind");
    o.layout.mode = (NtGraphSpatialMode)choice(layout, "mode");
    o.layout.axis = (NtGraphSpatialAxis)choice(layout, "axis");
    o.layout.flat = flag(layout, "flat");
    o.layout.packed = (NtGraphSpatialPacked){.seed = (uint32_t)integer(packed, "seed"), .iterations = (uint32_t)integer(packed, "iterations"),
                                             .sweeps = (uint32_t)integer(packed, "sweeps"), .node_gap = num(packed, "nodeGap"), .layer_gap = num(packed, "layerGap"),
                                             .depth_gap = num(packed, "depthGap"), .repulsion = num(packed, "repulsion"), .spring = num(packed, "spring"),
                                             .link_length = num(packed, "linkLength"), .damping = num(packed, "damping"), .time_step = num(packed, "timeStep"),
                                             .collision = num(packed, "collision"), .exact = flag(packed, "exact")};
    o.layout.grid = (NtGraphSpatialGrid){.spacing = num(grid, "spacing"), .pitch_x = num(grid, "pitchX"), .pitch_y = num(grid, "pitchY"), .stagger = num(grid, "stagger"),
                                         .origin = vec3_of(nt_scene_member(grid, "origin")), .iterations = (uint32_t)integer(grid, "iterations"),
                                         .seed = (uint32_t)integer(grid, "seed"), .exact = flag(grid, "exact")};
    if ((r = provide(c, nt_scene_member(layout, "math"), &o.layout.math))) return r;
    o.layout.place = (NtGraphSpatialPlace)function_of(c, nt_scene_member(layout, "place"), &o.layout.place_user);
    o.transition_start = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "transitionStart"));
    o.transition_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "transitionUs"));
    o.easing = (NtEasing)nt_scene_choice(nt_scene_get(a, "easing"));
    o.view = layer_view_of(nt_scene_get(a, "view"));
    const NtSceneArg raster = nt_scene_get(a, "raster"), tag = nt_scene_get(a, "edgeTag"), focus = nt_scene_get(a, "focus");
    o.raster = (NtLayerRasterOptions){.cells = {0, 0}, .layers = (uint32_t)integer(raster, "layers"), .kept_layers = (uint32_t)integer(raster, "keptLayers"),
                                      .depth_scale = num(raster, "depthScale"), .merge_depth = (uint32_t)integer(raster, "mergeDepth"), .sampling = (NtSamplingMode)choice(raster, "sampling")};
    o.background = nt_scene_color(nt_scene_get(a, "background"));
    o.edge_tag = (NtLayerTag){.owner = (uint32_t)integer(tag, "owner"), .role = (NtLayerRole)choice(tag, "role"), .priority = (uint8_t)integer(tag, "priority"),
                              .sampling = (NtSamplingMode)choice(tag, "sampling")};
    o.tip_size = nt_scene_number(nt_scene_get(a, "tipSize"));
    void *underlay_user = NULL, *card_user = NULL;
    o.underlay = (NtResult (*)(void *, NtLayerRaster *, const NtLayerCamera *, NtTimeUs))function_of(c, nt_scene_get(a, "underlay"), &underlay_user);
    o.card = (NtResult (*)(void *, const NtGraphSceneCardState *, NtGraphSceneCard *))function_of(c, nt_scene_get(a, "card"), &card_user);
    if (underlay_user && card_user && underlay_user != card_user)
        return nt_scene_context_fail(c, "card", "The underlay and the card formula share one context: name one callback instance for both");
    o.user = card_user ? card_user : underlay_user;
    o.card_clip = rect_of(nt_scene_get(a, "cardClip"));
    o.order = (NtGraphSceneOrder)nt_scene_choice(nt_scene_get(a, "order"));
    o.selected = (uint64_t)nt_scene_integer(nt_scene_get(a, "selected"));
    o.hovered = (uint64_t)nt_scene_integer(nt_scene_get(a, "hovered"));
    o.focus = (NtGraphSceneFocus){.enabled = flag(focus, "enabled"), .duration_us = (NtTimeUs)integer(focus, "durationUs"), .easing = (NtEasing)choice(focus, "easing"),
                                  .anchor = vec3_of(nt_scene_member(focus, "anchor")), .min_depth = num(focus, "minDepth"), .max_depth = num(focus, "maxDepth"),
                                  .min_card = cells_of(nt_scene_member(focus, "minCard")), .gap = cells_of(nt_scene_member(focus, "gap")),
                                  .columns_width = (uint32_t)integer(focus, "columnsWidth"), .rows = num(focus, "rows"), .top = num(focus, "top")};
    o.preferred = cells_of(nt_scene_get(a, "preferred"));
    const NtNodeId existing = nt_scene_context_node(c);
    if (existing.tree) return nt_graph_scene_set(nt_scene_context_tree(c), existing, &o);
    NtNodeId out;
    r = nt_graph_scene_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), nt_scene_context_mount(c), &o, &out);
    return r ? r : nt_scene_context_bind(c, out);
}

/* ---- cameras: a pose, a flight plan or a rig ---- */

static const NtSceneField pose_fields[] = { VEC3("position", NULL), NUM("yaw", NULL), NUM("pitch", NULL), NUM("roll", NULL) };
static NtCameraPose pose_of(NtSceneArg o)
{
    return (NtCameraPose){.position = vec3_of(nt_scene_member(o, "position")), .yaw = num(o, "yaw"), .pitch = num(o, "pitch"), .roll = num(o, "roll")};
}
/* The limits are those of 2.0.2. 256 steps and 24 hours a step. Every pose walks the steps before
 * it, so the step count bounds what a pose costs, and a paint takes two poses (the camera and the one
 * an exposure earlier). An eased step that is not an orbit step also evaluates the basis at each of the
 * quadrature intervals (the document's quadrature, 0 to 65536, zero is 32), so the eased cost grows
 * with the quadrature as well: an eased pose costs in proportion to its steps times its quadrature.
 * The constant-rate profile does not use quadrature. The quadrature bound is unchanged from 2.0.2.
 * Twenty-four hours a step times 256 steps cannot overflow the clock, so a pass always has an end to
 * repeat from. */
static const NtSceneField step_fields[] = {
    CHOICE("kind", "cruise turn climb dive roll orbit", NULL), INT("durationUs", 0, US, NULL), NUM("speed", NULL),
    NUM("degrees", NULL), NUM("bank", NULL), BOOL("coordinated", NULL), VEC3("target", NULL), NUM("radius", NULL),
    NUM("approachRate", NULL), NUM("aimRate", NULL), NUM("growth", NULL), NUM("bob", NULL), NUM("yaw", NULL), NUM("pitch", NULL),
    NUM("roll", NULL),
};
static const NtSceneField orbit_fields[] = {
    CHOICE("law", "stable escape falling", NULL), VEC3("target", NULL), NUM("periodSeconds", NULL), NUM("radialRate", NULL),
    NUM("minRadius", NULL), NUM("bank", NULL), NUM("bankSeconds", NULL),
};
static const NtSceneField flight_fields[] = {
    CHOICE("kind", "steps cruise orbit", NULL), OBJ("origin", pose_fields, NULL), LST("steps", step_fields, 0, 256, NULL),
    CHOICE("profile", "constant-rate eased", NULL), CHOICE("easing", EASINGS, NULL), INT("quadrature", 0, 65536, NULL),
    NUM("pitchMin", NULL), NUM("pitchMax", NULL), NUM("cruiseSpeed", NULL), BOOL("heading", NULL), NUM("headingYaw", NULL),
    NUM("headingPitch", NULL), OBJ("orbit", orbit_fields, NULL), VEC3("targetOffset", NULL), VEC3("look", NULL),
    NUM("lookPitchMin", NULL), NUM("lookPitchMax", NULL), BOOL("repeat", NULL),
};
static const NtSceneField rig_fields[] = {
    CHOICE("kind", "orbit head dolly crane chase spacecraft", NULL), OBJ("body", pose_fields, NULL), VEC3("target", NULL),
    VEC3("headPosition", NULL), VEC3("headRotation", NULL), VEC3("cranePivot", NULL), VEC3("craneBoom", NULL),
    VEC3("chaseOffset", NULL), VEC3("chaseReference", NULL), BOOL("chaseFreeAim", NULL), BOOL("anchored", NULL), VEC3("anchor", NULL),
};
static const NtSceneField view_camera_fields[] = {
    OBJ("pose", pose_fields, "A fixed camera."), OBJ("flight", flight_fields, "A flight plan, sampled at every paint at the tree time minus startUs: the camera flies by itself."),
    OBJ("rig", rig_fields, "A rig composed from its body pose and target."),
    INT("startUs", 0, CLOCK, NULL), INT("exposureUs", 0, US, "Trails: the previous pose is this much earlier."),
    CBK("math", "camera-math", 0, "Trigonometry provider for flights and rigs."),
};

/* A camera description kept with the realization. A flight is borrowed by
 * the view and sampled at every paint; a rig is composed once. */
typedef struct CameraPlan {
    int kind;                      /* 0 pose, 1 flight, 2 rig */
    NtCameraPose pose;
    NtFlightPlan flight;
    NtFlightStep *steps;
    NtCameraRig rig;
    NtVec3 target;
    NtTimeUs start, exposure;
    NtTimeUs until;                /* A flight: the last time it moves, or UINT64_MAX. */
    NtMath math;
    bool has_math;
} CameraPlan;

static NtResult camera_at(void *user, NtTimeUs now, NtCameraPose *camera, NtCameraPose *previous, bool *has_previous)
{
    const CameraPlan *p = user;
    const NtMath *math = p->has_math ? &p->math : NULL;
    if (p->kind == 0) { *camera = *previous = p->pose; *has_previous = p->exposure > 0; return NT_RESULT_OK; }
    if (p->kind == 2) {
        NtResult r = nt_camera_rig_compose(&p->rig, &p->pose, p->target, math, camera);
        *previous = *camera;
        *has_previous = false;
        return r;
    }
    const NtTimeUs t = now > p->start ? now - p->start : 0;
    NtResult r = nt_flight_pose(&p->flight, t, math, camera);
    *has_previous = p->exposure > 0;
    if (*has_previous) { if (!r) r = nt_flight_pose(&p->flight, t > p->exposure ? t - p->exposure : 0, math, previous); }
    else *previous = *camera;
    return r;
}

/* The field a refused plan's own checks name, whatever its kind: the look pitch range on every kind, and the
 * quadrature and pitch range only on a steps plan, the only kind whose checks read them. Reports the field the
 * refused plan breaks, in the order the checks run; false when none of them is broken, so the caller names the
 * refusal it has. */
static bool flight_named(const NtFlightPlan *p, const char **field, const char **text)
{
    if (p->kind == NT_FLIGHT_PLAN_STEPS && (p->quadrature & 1)) {
        *field = "quadrature";
        *text = "Quadrature must be an even number of intervals";
        return true;
    }
    if (p->kind == NT_FLIGHT_PLAN_STEPS && p->pitch_min > p->pitch_max) {
        *field = "pitchMin";
        *text = "pitchMin is above pitchMax";
        return true;
    }
    if (p->look_pitch_min > p->look_pitch_max) {
        *field = "lookPitchMin";
        *text = "lookPitchMin is above lookPitchMax";
        return true;
    }
    return false;
}

/* A plan that nt_flight_duration or nt_flight_pose refuses: named by its broken field when there is one, else by
 * the caller's field and text. */
static NtResult flight_refused(NtSceneContext *c, const NtFlightPlan *p, const char *field, const char *text)
{
    const char *named, *message;
    if (flight_named(p, &named, &message)) return nt_scene_context_fail(c, named, message);
    return nt_scene_context_fail(c, field, text);
}

/* A flight's fields into a plan kept with the realization, refused here if any pose of it would be. */
static NtResult flight_plan(NtSceneContext *c, NtSceneArg fl, CameraPlan *p)
{
    NtResult r;
    p->kind = 1;
    const NtSceneArg steps = nt_scene_member(fl, "steps"), orbit = nt_scene_member(fl, "orbit");
    const size_t n = nt_scene_items(steps);
    if (n && (r = nt_scene_context_keep(c, n * sizeof *p->steps, (void **)&p->steps))) return r;
    for (size_t i = 0; i < n; i++) {
        const NtSceneArg s = nt_scene_item(steps, i);
        p->steps[i] = (NtFlightStep){.kind = (NtFlightStepKind)choice(s, "kind"), .duration_us = (NtTimeUs)integer(s, "durationUs"), .speed = num(s, "speed"),
                                     .degrees = num(s, "degrees"), .bank = num(s, "bank"), .coordinated = flag(s, "coordinated"), .target = vec3_of(nt_scene_member(s, "target")),
                                     .radius = num(s, "radius"), .approach_rate = num(s, "approachRate"), .aim_rate = num(s, "aimRate"), .growth = num(s, "growth"), .bob = num(s, "bob"),
                                     .yaw = num(s, "yaw"), .pitch = num(s, "pitch"), .roll = num(s, "roll")};
    }
    p->flight = (NtFlightPlan){.kind = (NtFlightPlanKind)choice(fl, "kind"), .origin = pose_of(nt_scene_member(fl, "origin")), .steps = p->steps, .step_count = n,
                               .profile = (NtFlightProfile)choice(fl, "profile"), .easing = (NtEasing)choice(fl, "easing"),
                               .quadrature = (unsigned)integer(fl, "quadrature"), .pitch_min = num(fl, "pitchMin"), .pitch_max = num(fl, "pitchMax"),
                               .cruise_speed = num(fl, "cruiseSpeed"), .heading = flag(fl, "heading"), .heading_yaw = num(fl, "headingYaw"), .heading_pitch = num(fl, "headingPitch"),
                               .orbit = {.law = (NtFlightOrbitLaw)choice(orbit, "law"), .target = vec3_of(nt_scene_member(orbit, "target")),
                                .period_seconds = num(orbit, "periodSeconds"), .radial_rate = num(orbit, "radialRate"), .min_radius = num(orbit, "minRadius"),
                                .bank = num(orbit, "bank"), .bank_seconds = num(orbit, "bankSeconds")},
                               .target_offset = vec3_of(nt_scene_member(fl, "targetOffset")), .look = vec3_of(nt_scene_member(fl, "look")),
                               .look_pitch_min = num(fl, "lookPitchMin"), .look_pitch_max = num(fl, "lookPitchMax"), .repeat = flag(fl, "repeat")};
    /* Refuse here what a pose would refuse at every paint: a repeating pass that lasts no time
     * (or does not fit the clock), and a plan whose start or end the pose calls invalid. The duration of
     * a script that does not repeat also says when the camera comes to rest. */
    NtTimeUs duration = 0;
    p->until = UINT64_MAX;
    if (p->flight.kind == NT_FLIGHT_PLAN_STEPS) {
        const NtResult d = nt_flight_duration(&p->flight, &duration);
        if (d == NT_RESULT_INVALID_ARGUMENT) return flight_refused(c, &p->flight, "steps", "Invalid steps");
        if (d != NT_RESULT_OK)
            return nt_scene_context_fail(c, p->flight.repeat ? "repeat" : "steps", p->flight.repeat ? "A repeating flight needs steps that last some time" : "Invalid steps");
        if (!p->flight.repeat && duration <= UINT64_MAX - p->start) p->until = p->start + duration;
    }
    /* The probes are the start of the clock and its largest time. At the largest time a plain plan is at its held
     * pose, after its closing jumps, and a repeating plan is many passes on, so a flight whose poses leave their
     * range as it goes on (a pass that moves the camera too far each time) is refused here too. */
    NtCameraPose probe;
    const NtMath *probe_math = p->has_math ? &p->math : NULL;
    if (nt_flight_pose(&p->flight, 0, probe_math, &probe) != NT_RESULT_OK || nt_flight_pose(&p->flight, UINT64_MAX, probe_math, &probe) != NT_RESULT_OK)
        return flight_refused(c, &p->flight, "flight", "The flight has no valid pose at the start of the clock or at its largest time");
    return NT_RESULT_OK;
}

static NtResult camera_plan(NtSceneContext *c, NtSceneArg o, CameraPlan **out)
{
    CameraPlan *p;
    NtResult r = nt_scene_context_keep(c, sizeof *p, (void **)&p);
    if (r) return r;
    p->start = (NtTimeUs)integer(o, "startUs");
    p->exposure = (NtTimeUs)integer(o, "exposureUs");
    if (nt_scene_present(nt_scene_member(o, "math"))) {
        if ((r = provide(c, nt_scene_member(o, "math"), &p->math))) return r;
        p->has_math = true;
    }
    const NtSceneArg fl = nt_scene_member(o, "flight"), rig = nt_scene_member(o, "rig");
    if (nt_scene_present(fl)) {
        if ((r = flight_plan(c, fl, p))) return r;
    } else if (nt_scene_present(rig)) {
        p->kind = 2;
        p->pose = pose_of(nt_scene_member(rig, "body"));
        if ((r = nt_camera_rig_init((NtCameraRigKind)choice(rig, "kind"), &p->pose, &p->rig))) return r;
        p->target = vec3_of(nt_scene_member(rig, "target"));
        if (nt_scene_present(nt_scene_member(rig, "headPosition"))) p->rig.head_position = vec3_of(nt_scene_member(rig, "headPosition"));
        if (nt_scene_present(nt_scene_member(rig, "headRotation"))) p->rig.head_rotation = vec3_of(nt_scene_member(rig, "headRotation"));
        if (nt_scene_present(nt_scene_member(rig, "cranePivot"))) p->rig.crane_pivot = vec3_of(nt_scene_member(rig, "cranePivot"));
        if (nt_scene_present(nt_scene_member(rig, "craneBoom"))) p->rig.crane_boom = vec3_of(nt_scene_member(rig, "craneBoom"));
        if (nt_scene_present(nt_scene_member(rig, "chaseOffset"))) p->rig.chase_offset = vec3_of(nt_scene_member(rig, "chaseOffset"));
        if (nt_scene_present(nt_scene_member(rig, "chaseReference"))) p->rig.chase_reference = vec3_of(nt_scene_member(rig, "chaseReference"));
        p->rig.chase_free_aim = flag(rig, "chaseFreeAim");
        p->rig.anchored = flag(rig, "anchored");
        p->rig.anchor = vec3_of(nt_scene_member(rig, "anchor"));
    } else p->pose = pose_of(nt_scene_member(o, "pose"));
    *out = p;
    return NT_RESULT_OK;
}

/* ---- model view ---- */

static const NtSceneField texture_sampling_fields[] = {
    CHOICE("filter", "nearest bilinear", NULL), CHOICE("horizontal", "pad repeat reflect", NULL),
    CHOICE("vertical", "pad repeat reflect", NULL),
};
static const NtSceneField model_fields[] = {
    RES("mesh", "mesh", R, NULL), OBJ("preferred", size_fields, NULL), OBJ("transform", transform_fields, NULL),
    COLOR("tint", "Zero alpha selects opaque white."), COLOR("background", NULL), COLOR("wire", NULL),
    RES("texture", "image", 0, NULL), OBJ("textureSampling", texture_sampling_fields, NULL),
    CHOICE("draw", "faces wire faces-and-wire points", NULL),
    BOOL("customCamera", NULL), BOOL("orthographic", NULL),
    OBJ("camera", camera_fields, NULL), OBJ("projection", projection_fields, NULL),
    NUM("azimuth", "Turn about the vertical axis, in radians."),
    FLD("elevation", NT_SCENE_NUMBER, B, -1.5707963267948966, 1.5707963267948966, NULL, NULL,
        "Height of the eye above the horizon, in radians, -pi/2 to pi/2."),
    FLD("distance", NT_SCENE_NUMBER, B, 0, 1e9, NULL, NULL, "Eye distance from the mesh centre, in mesh units; zero fits the mesh in view."),
    FLD("fieldOfView", NT_SCENE_NUMBER, B, 0, 2.99, NULL, NULL, "Field of view across the narrower side, in radians, below 3; zero selects 0.7."),
    NUM("turnPerSecond", "Azimuth added per second, in radians."),
    {.name = "flight", .type = NT_SCENE_OBJECT, .flags = NT_SCENE_NULLABLE, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL,
     .help = "A flight plan the camera flies by itself, as a backdrop's does, in the mesh's units: sampled at every paint at the tree "
             "time minus flightStartUs. It takes the place of azimuth, elevation, distance and turnPerSecond, which are the view's again "
             "when it is null; with customCamera it is refused.",
     .fields = flight_fields, .field_count = COUNT(flight_fields), .min_items = 0, .max_items = 0, .property = 0},
    INT("flightStartUs", 0, US, "When the flight starts, in microseconds of the tree's clock; the camera waits at its origin until then."),
    INT("frameUs", 0, US, NULL), OBJ("light", light_fields, NULL),
    FLD("pointRadius", NT_SCENE_NUMBER, B, 0, 1e9, NULL, NULL, "Radius of points, in samples."), OBJ("sample", sample_fields, NULL),
    LST("lines", lines_fields, 0, 4096, NULL), LST("points", points_fields, 0, 4096, NULL),
    CBK("pointsFormula", "spatial-points", 0, "Point sets from a formula at the scene time."),
    INT("layers", 0, 16, NULL), OBJ("composite", composite_fields, NULL),
    CBK("shade", "spatial-shade", 0, "Replaces each fragment's color."),
    FLD("clock", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, "Any value; an expression of time realizes the element at every settle."),
};

/* A flight as the model view's camera. */
static NtResult model_camera(void *user, NtTimeUs now, NtSpatialCamera *out)
{
    const CameraPlan *p = user;
    NtCameraPose camera, previous;
    bool has_previous;
    const NtResult r = camera_at(user, now, &camera, &previous, &has_previous);
    return r ? r : nt_camera_pose_to_spatial(&camera, p->has_math ? &p->math : NULL, out);
}

/* The view's flight, or NULL without one, read before anything is mounted or set. */
static NtResult model_flight(NtSceneContext *c, const NtSceneArgs *a, CameraPlan **out)
{
    const NtSceneArg fl = nt_scene_get(a, "flight");
    *out = NULL;
    if (!nt_scene_present(fl)) return NT_RESULT_OK;
    if (nt_scene_bool(nt_scene_get(a, "customCamera")))
        return nt_scene_context_fail(c, "flight", "A model view flies a flight or holds its custom camera, not both: set customCamera to false, or flight to null");
    NtResult r = nt_scene_context_keep(c, sizeof **out, (void **)out);
    if (r) return r;
    (*out)->start = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "flightStartUs"));
    return flight_plan(c, fl, *out);
}

static NtResult op_model_view(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtModelViewOptions o;
    memset(&o, 0, sizeof o);
    void *object;
    CameraPlan *plan;
    NtResult r = nt_scene_context_resource(c, nt_scene_get(a, "mesh"), &object, NULL);
    if (!r) r = model_flight(c, a, &plan);
    if (r) return r;
    o.mesh = object;
    o.preferred = cells_of(nt_scene_get(a, "preferred"));
    if ((r = transform_of(nt_scene_get(a, "transform"), &o.transform))) return nt_scene_context_fail(c, "transform", "Invalid transform");
    o.tint = nt_scene_color(nt_scene_get(a, "tint"));
    o.background = nt_scene_color(nt_scene_get(a, "background"));
    o.wire = nt_scene_color(nt_scene_get(a, "wire"));
    if (nt_scene_present(nt_scene_get(a, "texture"))) {
        if ((r = nt_scene_context_resource(c, nt_scene_get(a, "texture"), &object, NULL))) return r;
        o.texture = &((const Image *)object)->view;
    }
    const NtSceneArg ts = nt_scene_get(a, "textureSampling");
    o.texture_sampling = (NtImageSampling){.filter = (NtImageFilter)choice(ts, "filter"), .horizontal = (NtPaintAddress)choice(ts, "horizontal"),
                                           .vertical = (NtPaintAddress)choice(ts, "vertical")};
    o.draw = (NtModelDraw)nt_scene_choice(nt_scene_get(a, "draw"));
    o.custom_camera = nt_scene_bool(nt_scene_get(a, "customCamera"));
    o.orthographic = nt_scene_bool(nt_scene_get(a, "orthographic"));
    if (nt_scene_present(nt_scene_get(a, "camera")) && camera_of(nt_scene_get(a, "camera"), &o.camera))
        return nt_scene_context_fail(c, "camera", "Invalid camera");
    o.projection = projection_of(nt_scene_get(a, "projection"));
    o.azimuth = nt_scene_number(nt_scene_get(a, "azimuth"));
    o.elevation = nt_scene_number(nt_scene_get(a, "elevation"));
    o.distance = nt_scene_number(nt_scene_get(a, "distance"));
    o.field_of_view = nt_scene_number(nt_scene_get(a, "fieldOfView"));
    o.turn_per_second = nt_scene_number(nt_scene_get(a, "turnPerSecond"));
    o.frame_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "frameUs"));
    o.light = light_of(nt_scene_get(a, "light"));
    o.point_radius = nt_scene_number(nt_scene_get(a, "pointRadius"));
    o.sample = sample_of(nt_scene_get(a, "sample"));
    NtSpatialLines *lines;
    NtSpatialPoints *points;
    if ((r = lines_of(c, nt_scene_get(a, "lines"), &lines, &o.line_count))) return r;
    if ((r = points_of(c, nt_scene_get(a, "points"), nt_scene_get(a, "pointsFormula"), &points, &o.point_count))) return r;
    o.lines = lines;
    o.points = points;
    o.layers = (uint32_t)nt_scene_integer(nt_scene_get(a, "layers"));
    if (nt_scene_present(nt_scene_get(a, "composite"))) {
        NtCompositeOptions *k;
        if ((r = nt_scene_context_keep(c, sizeof *k, (void **)&k))) return r;
        *k = composite_of(nt_scene_get(a, "composite"));
        o.composite = k;
    }
    o.shade = (NtResult (*)(void *, const NtSpatialFragment *, NtRgba *))function_of(c, nt_scene_get(a, "shade"), &o.shade_user);
    NtTree *tree = nt_scene_context_tree(c);
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) {
        r = nt_model_view_set(tree, node, &o);
        return r || !plan ? r : nt_model_view_camera_(tree, node, model_camera, plan, plan->until);
    }
    NtNodeId out;
    NtMountOptions mount = nt_scene_context_mount(c);
    if (!nt_scene_present(nt_scene_get(a, "hitTestable"))) mount.hit_testable = true;
    r = nt_model_view_mount(tree, nt_scene_context_parent(c), mount, &o, &out);
    if (!r && plan) r = nt_model_view_camera_(tree, out, model_camera, plan, plan->until);
    return r ? r : nt_scene_context_bind(c, out);
}

/* ---- backdrops ---- */

static const NtSceneField tag_fields[] = {
    INT("owner", 0, 4294967295.0, NULL), CHOICE("role", "fill detail blade", NULL), INT("priority", 0, 255, NULL),
    CHOICE("sampling", SAMPLINGS, NULL),
};
static NtLayerTag tag_of(NtSceneArg o)
{
    return (NtLayerTag){.owner = (uint32_t)integer(o, "owner"), .role = (NtLayerRole)choice(o, "role"), .priority = (uint8_t)integer(o, "priority"),
                        .sampling = (NtSamplingMode)choice(o, "sampling")};
}
static const NtSceneField rules_fields[] = { CHOICE("mix", "weighted delta", NULL), CHOICE("flatten", "half-blocks coverage background", NULL) };
/* The choices name cell-layer rules; a missing member is the layer's stock. */
static NtMixRules rules_of(NtSceneArg o)
{
    static const NtMixRounding mixes[] = {NT_MIX_ROUND_WEIGHTED, NT_MIX_ROUND_NEAREST};
    static const NtFlatten flattens[] = {NT_FLATTEN_HALF_BLOCKS, NT_FLATTEN_COVERAGE, NT_FLATTEN_BACKGROUND};
    return (NtMixRules){.rounding = mixes[choice(o, "mix")], .flatten = flattens[choice(o, "flatten")]};
}
#define UNIT(n, help) FLD(n, NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, help)
#define COLORS(n, help_) {.name = n, .type = NT_SCENE_COLOR, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = help_, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 256, .property = 0}
static const NtSceneField twinkle_fields[] = {
    CHOICE("shape", "none sine pulse envelope", "How brightness varies with time; none is a steady light."),
    INT("periodUs", 0, US, "The shortest period."), INT("periodRangeUs", 0, US, "Each light adds its own share of this to its period."),
    UNIT("floor", "Brightness at rest."), UNIT("peak", "Brightness at the top; zero is 1."),
    FLD("exponent", NT_SCENE_NUMBER, B, 0, 1024, NULL, NULL, "Pulse: how brief the flare is; zero is 8."),
    UNIT("duty", "Envelope: the share of the period spent lit; zero is 0.5."),
    UNIT("attack", "Envelope: the share of the lit time spent rising; zero is 0.35."),
};
static NtTwinkle twinkle_of(NtSceneArg o)
{
    return (NtTwinkle){.shape = (NtTwinkleShape)choice(o, "shape"), .period_us = (NtTimeUs)integer(o, "periodUs"),
                       .period_range_us = (NtTimeUs)integer(o, "periodRangeUs"), .floor = num(o, "floor"), .peak = num(o, "peak"),
                       .exponent = num(o, "exponent"), .duty = num(o, "duty"), .attack = num(o, "attack")};
}
static NtResult colors_of(NtSceneContext *c, NtSceneArg list, const NtRgba **out, size_t *count)
{
    NtRgba *colors = NULL;
    *count = nt_scene_items(list);
    const NtResult r = *count ? nt_scene_context_keep(c, *count * sizeof *colors, (void **)&colors) : NT_RESULT_OK;
    for (size_t i = 0; !r && i < *count; i++) colors[i] = nt_scene_color(nt_scene_item(list, i));
    *out = colors;
    return r;
}
static const NtSceneField star_style_fields[] = {
    COLOR("color", "A star's color; absent is a pale white."), COLORS("palette", "A star takes one of these by its hue, instead of color."),
    COLOR("peak", "The color a star moves toward as its twinkle rises."),
    FLD("glyph", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, "Glyph layers: the star's glyph; absent is a middle dot."),
    UNIT("alpha", "Scales every star; zero is 1."), UNIT("trailAlpha", "Trail strength under a camera with exposureUs; zero is no trail."),
    OBJ("twinkle", twinkle_fields, NULL),
    FLD("glyphs", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, "Glyph layers: up to three glyphs for the brighter stars, whose light "
        "reaches 0.45, 0.62 and 0.8, in place of glyph."),
    BOOL("trailByLight", "Scale each trail by its star's light: near stars streak, far ones barely."),
};
static const NtSceneField cell_stars_fields[] = {
    INT("seed", 0, 4294967295.0, NULL), UNIT("density", "The share of cells holding a star; zero is 0.03."),
    FLD("glyphs", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, "One character per kind of star; absent is a middle dot, a period, a plus and an asterisk."),
    COLORS("palette", "A star takes one of these."), COLOR("color", "Every star's color when there is no palette."),
    UNIT("alpha", "Scales every star; zero is 1."), OBJ("twinkle", twinkle_fields, NULL),
};

static const NtSceneField drift_fields[] = {
    VEC3("velocity", "World units a second."), NUM("wrap", "A list's stars wrap in a cube of this half-size around the camera (zero: the radius); a lattice draws none beyond it."),
    INT("trailUs", 0, US, "Streak length in time, drawn when the style has a trailAlpha."),
};

/* A stock sky (<nocturne/sky.h>) in place of a layer's formula. */
#define SKY_FIELDS "solid linear plasma wave caustic contours haze"
#define NULLABLE_CHOICE(n, ch, help_) {.name = n, .type = NT_SCENE_CHOICE, .flags = NT_SCENE_NULLABLE, .minimum = 0, .maximum = 0, .choices = ch, \
    .fallback = NULL, .help = help_, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0}
static const NtSceneField sky_option_fields[] = {
    COLOR("background", "The field's background; absent: #111018."), CHOICE("sampling", SAMPLINGS, "How cells reduce the field; absent: hybrid."),
    INT("seed", 0, 4294967295.0, "Absent: 2030."),
    INT("starCount", 0, 1000000, "Study stars: a lattice cell holds 1 + starCount / 125; absent: 150."),
    FLD("starFar", NT_SCENE_NUMBER, B, 1, 100000, NULL, NULL, "Study stars: how far they reach in world units; absent: 150."),
    OBJ("viewport", size_fields, "Study stars: the cells they project over; absent: the view's columns and its rows less four."),
    INT("density", 1, 1024, "Source stars a lattice cell; absent: 9."),
    FLD("radius", NT_SCENE_NUMBER, B, 1, 100000, NULL, NULL, "Source stars: how far they reach; absent: 280."),
    FLD("exposure", NT_SCENE_NUMBER, B, 0, 1e9, NULL, NULL, "Source stars: brightness by luminance and distance; absent: 6500."),
    FLD("trailMs", NT_SCENE_NUMBER, B, 0, 10000, NULL, NULL, "Source stars: zero draws no trails; absent: 100. Trails need a camera with exposureUs."),
    FLD("textLightness", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, "Source stars: the ink wheel's OKLCH lightness; absent: 0.83."),
    FLD("textChroma", NT_SCENE_NUMBER, B, 0, .4, NULL, NULL, "Source stars: the ink wheel's chroma; absent: 0.1."),
    FLD("hazeDepth", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, "Haze: how much of the background the thickest haze covers; absent: 0.6."),
    FLD("hazeTurnSeconds", NT_SCENE_NUMBER, B, 1, 86400, NULL, NULL, "Haze: seconds a turn of the hue wheel; absent: 90."),
    FLD("hazeScale", NT_SCENE_NUMBER, B, .05, 20, NULL, NULL, "Haze: the clouds' frequency, 2 is clouds half the size; absent: 1."),
    FLD("hazeLightness", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, "Haze: OKLCH lightness of its colors; absent: 0.47."),
    FLD("hazeChroma", NT_SCENE_NUMBER, B, 0, .4, NULL, NULL, "Haze: OKLCH chroma of its colors; absent: 0.19."),
    FLD("hazeHeading", NT_SCENE_NUMBER, B, -3600, 3600, NULL, NULL, "Haze: degrees the flow is carried by, as a turning camera; absent: 0."),
    FLD("hazeEnergy", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, "Haze: 1 full, 0 at half its level; absent: 1."),
};

static const NtSceneField field_layer_fields[] = {
    CBK("formula", "backdrop-field", 0, "Provider of scalar, color, threshold and contrast."),
    NULLABLE_CHOICE("sky", SKY_FIELDS, "A stock sky field (<nocturne/sky.h>) in place of a formula; the layer is the sky's, "
                    "so its other members are refused and skyOptions says the rest."),
    OBJ("skyOptions", sky_option_fields, "The stock sky's background, sampling and seed."),
    CHOICE("grid", "samples half vertical cell dither", NULL), CHOICE("sampling", SAMPLINGS, NULL),
    CHOICE("average", AVERAGES, NULL), COLOR("background", "Dither cell background."),
};
static const NtSceneField stars_layer_fields[] = {
    CBK("formula", "backdrop-stars", 0, "Provider of star, look, project and visible; absent ones are stock."),
    NULLABLE_CHOICE("sky", "study source", "A stock sky starfield (<nocturne/sky.h>) in place of a formula: the study stars (braille dots "
                    "over a 50-unit lattice) or the source stars (glyphs and trails over an 80-unit lattice). The layer is the sky's, "
                    "so its other members are refused and skyOptions says the rest."),
    OBJ("skyOptions", sky_option_fields, "The stock starfield's seed and its own options."),
    CHOICE("source", "lattice list", NULL), NUM("cellSize", NULL), NUM("radius", NULL), INT("perCell", 0, 4294967295.0, NULL),
    INT("maxExtent", 0, 4294967295.0, NULL), CHOICE("cull", "sphere cube", NULL), BOOL("mirrorZ", NULL),
    INT("count", 0, 1048576, NULL), CHOICE("output", "glyphs dots", NULL), NUM("trailLimit", NULL),
    INT("hashSeed", 0, 4294967295.0, "Stock lattice stars from nt_star_hash with this seed when no formula gives a star."),
    OBJ("paint", rules_fields, NULL), OBJ("tag", tag_fields, NULL),
    OBJ("style", star_style_fields, "The stock look as data: color, glyph, trail and twinkle. The twinkle also scales a formula's look."),
    OBJ("drift", drift_fields, "Stars that move under a still camera."),
};
static const NtSceneField cells_layer_fields[] = {
    CBK("formula", "backdrop-cells", 0, "Provider of a cell callback; absent draws the stock twinkling cells of `stars`."),
    OBJ("paint", rules_fields, NULL), OBJ("stars", cell_stars_fields, "Stock twinkling cells, used without a formula."),
};
static const NtSceneField paint_layer_fields[] = { CBK("formula", "backdrop-paint", R, NULL) };
const NtSceneField scene_backdrop_layer_fields[5] = {
    CHOICE("kind", "field stars cells paint", NULL), OBJ("field", field_layer_fields, NULL), OBJ("stars", stars_layer_fields, NULL),
    OBJ("cells", cells_layer_fields, NULL), OBJ("paint", paint_layer_fields, NULL),
};

/* hashSeed: the stock lattice stars of another seed. nt_star_hash places
 * a star within its cell (0..1 on each axis); the layer's stock path scales
 * that to the world, and a star callback must return world positions, so
 * this does the same scaling (the backdrop's generate_still). */
typedef struct SeededStars { NtStarHash hash; double cell_size, radius; NtStarSource source; bool mirror_z; } SeededStars;
static NtResult seeded_star(void *user, const NtBackdropView *view, int32_t x, int32_t y, int32_t z, uint32_t index, NtStar *out)
{
    const SeededStars *s = user;
    const NtResult r = nt_star_hash((void *)&s->hash, view, x, y, z, index, out);
    if (r) return r;
    const double size = s->cell_size ? s->cell_size : 10, reach = s->radius ? s->radius : 100;
    if (s->source == NT_STARS_LIST)
        out->position = (NtVec3){view->camera.position.x + (out->position.x - .5) * 2 * reach, view->camera.position.y + (out->position.y - .5) * 2 * reach,
                                 view->camera.position.z + (out->position.z - .5) * 2 * reach};
    else
        out->position = (NtVec3){(x + out->position.x) * size, (y + out->position.y) * size, (s->mirror_z ? -1 : 1) * (z + out->position.z) * size};
    return NT_RESULT_OK;
}

/* A layer object's stock sky: the sky in kept memory, and its field (stars
 * NONE) or its starfield as the layer. Every other member of the object
 * must be absent. */
static NtResult stock_sky(NtSceneContext *c, NtSceneArg object, const NtSceneField *table, size_t entries, const char *name,
                          NtSkyStars stars, NtBackdropLayer *layer)
{
    for (size_t i = 0; i < entries; i++)
        if (strcmp(table[i].name, "sky") && strcmp(table[i].name, "skyOptions") && nt_scene_present(nt_scene_member(object, table[i].name)))
            return nt_scene_context_fail(c, "layers", "A layer with a stock sky takes no other members than sky and skyOptions");
    const NtSceneArg o = nt_scene_member(object, "skyOptions");
    NtSkyOptions so;
    memset(&so, 0, sizeof so);
    so.stars = stars;
#define SET(member_name, bit, member, read) \
    if (nt_scene_present(nt_scene_member(o, member_name))) { so.member = read(nt_scene_member(o, member_name)); so.set |= bit; }
    SET("background", NT_SKY_SET_BACKGROUND, background, nt_scene_color)
    SET("sampling", NT_SKY_SET_SAMPLING, sampling, (NtSamplingMode)nt_scene_choice)
    SET("seed", NT_SKY_SET_SEED, seed, (uint32_t)nt_scene_integer)
    SET("starCount", NT_SKY_SET_STAR_COUNT, star_count, (uint32_t)nt_scene_integer)
    SET("starFar", NT_SKY_SET_STAR_FAR, star_far, nt_scene_number)
    SET("density", NT_SKY_SET_DENSITY, density, (uint32_t)nt_scene_integer)
    SET("radius", NT_SKY_SET_RADIUS, radius, nt_scene_number)
    SET("exposure", NT_SKY_SET_EXPOSURE, exposure, nt_scene_number)
    SET("trailMs", NT_SKY_SET_TRAIL, trail_ms, nt_scene_number)
    SET("textLightness", NT_SKY_SET_TEXT_LIGHTNESS, text_lightness, nt_scene_number)
    SET("textChroma", NT_SKY_SET_TEXT_CHROMA, text_chroma, nt_scene_number)
    SET("hazeDepth", NT_SKY_SET_HAZE_DEPTH, haze_depth, nt_scene_number)
    SET("hazeTurnSeconds", NT_SKY_SET_HAZE_TURN, haze_turn_s, nt_scene_number)
    SET("hazeScale", NT_SKY_SET_HAZE_SCALE, haze_scale, nt_scene_number)
    SET("hazeLightness", NT_SKY_SET_HAZE_LIGHTNESS, haze_lightness, nt_scene_number)
    SET("hazeChroma", NT_SKY_SET_HAZE_CHROMA, haze_chroma, nt_scene_number)
    SET("hazeHeading", NT_SKY_SET_HAZE_HEADING, haze_heading, nt_scene_number)
    SET("hazeEnergy", NT_SKY_SET_HAZE_ENERGY, haze_energy, nt_scene_number)
#undef SET
    so.viewport = cells_of(nt_scene_member(o, "viewport"));
    void *memory;
    NtBackdropLayer layers[NT_SKY_LAYERS];
    size_t count = 0;
    NtResult r = nt_scene_context_keep(c, nt_sky_size_(), &memory);
    if (!r && (r = nt_sky_init_(memory, name, &so)))
        return nt_scene_context_fail(c, "layers", r == NT_RESULT_OUT_OF_RANGE ? "Sky option out of range" : "Invalid sky");
    if (!r) r = nt_sky_layers(memory, layers, &count);
    if (!r) *layer = layers[stars == NT_SKY_NO_STARS ? 0 : 1];
    return r;
}

NtResult scene_backdrop_layers(NtSceneContext *c, NtSceneArg list, NtBackdropLayer **out, size_t *count)
{
    const size_t n = nt_scene_items(list);
    *out = NULL;
    *count = n;
    NtResult r = n ? nt_scene_context_keep(c, n * sizeof **out, (void **)out) : NT_RESULT_OK;
    for (size_t i = 0; !r && i < n; i++) {
        const NtSceneArg o = nt_scene_item(list, i);
        NtBackdropLayer *l = &(*out)[i];
        l->kind = (NtBackdropLayerKind)choice(o, "kind");
        const NtSceneArg f = nt_scene_member(o, "field"), s = nt_scene_member(o, "stars");
        const NtSceneArg k = nt_scene_member(o, "cells"), p = nt_scene_member(o, "paint");
        const NtSceneArg field_sky = nt_scene_member(f, "sky"), stars_sky = nt_scene_member(s, "sky");
        if ((!nt_scene_present(field_sky) && nt_scene_present(nt_scene_member(f, "skyOptions"))) ||
            (!nt_scene_present(stars_sky) && nt_scene_present(nt_scene_member(s, "skyOptions")))) {
            r = nt_scene_context_fail(c, "layers", "skyOptions requires sky");
            break;
        }
        if (nt_scene_present(field_sky) || nt_scene_present(stars_sky)) {
            NtSkyInfo info;
            if (nt_scene_present(field_sky) ? l->kind != NT_BACKDROP_LAYER_FIELD : l->kind != NT_BACKDROP_LAYER_STARS) {
                r = nt_scene_context_fail(c, "layers", "A stock sky must match the layer's kind: field.sky for a field, stars.sky for stars");
                break;
            }
            if (nt_scene_present(field_sky)) {
                if ((r = nt_sky_info(nt_scene_choice(field_sky), &info))) break;
                r = stock_sky(c, f, field_layer_fields, COUNT(field_layer_fields), info.name, NT_SKY_NO_STARS, l);
            } else {
                r = stock_sky(c, s, stars_layer_fields, COUNT(stars_layer_fields), "solid",
                              nt_scene_choice(stars_sky) ? NT_SKY_SOURCE_STARS : NT_SKY_STUDY_STARS, l);
            }
            if (r) break;
            continue;
        }
        if ((r = provide(c, nt_scene_member(f, "formula"), &l->field))) break;
        l->field.grid = (NtBackdropGrid)choice(f, "grid");
        l->field.sampling = (NtSamplingMode)choice(f, "sampling");
        l->field.average = (NtSampleAverage)choice(f, "average");
        l->field.background = color(f, "background");
        if ((r = provide(c, nt_scene_member(s, "formula"), &l->stars))) break;
        if (nt_scene_present(nt_scene_member(s, "hashSeed")) && !l->stars.star) {
            SeededStars *h;
            if ((r = nt_scene_context_keep(c, sizeof *h, (void **)&h))) break;
            *h = (SeededStars){.hash = {(uint32_t)integer(s, "hashSeed")}, .cell_size = num(s, "cellSize"), .radius = num(s, "radius"),
                               .source = (NtStarSource)choice(s, "source"), .mirror_z = flag(s, "mirrorZ")};
            l->stars.star = seeded_star;
            if (!l->stars.user) l->stars.user = h;
        }
        l->stars.source = (NtStarSource)choice(s, "source");
        l->stars.cell_size = num(s, "cellSize");
        l->stars.radius = num(s, "radius");
        l->stars.per_cell = (unsigned)integer(s, "perCell");
        l->stars.max_extent = (unsigned)integer(s, "maxExtent");
        l->stars.cull = (NtStarCull)choice(s, "cull");
        l->stars.mirror_z = flag(s, "mirrorZ");
        l->stars.count = (size_t)integer(s, "count");
        l->stars.output = (NtStarOutput)choice(s, "output");
        l->stars.trail_limit = num(s, "trailLimit");
        l->stars.paint = rules_of(nt_scene_member(s, "paint"));
        l->stars.tag = tag_of(nt_scene_member(s, "tag"));
        const NtSceneArg style = nt_scene_member(s, "style"), sky = nt_scene_member(k, "stars");
        NtGlyph glyph = nt_scene_glyph(nt_scene_member(style, "glyph"));
        size_t at = 0;
        uint32_t scalar = 0;
        if (glyph.length && nt_utf8_decode((NtByteView){glyph.utf8, glyph.length}, &at, &scalar)) scalar = 0;
        l->stars.style = (NtStarStyle){.color = color(style, "color"), .peak = color(style, "peak"), .glyph = scalar, .alpha = num(style, "alpha"),
                                       .trail_alpha = num(style, "trailAlpha"), .twinkle = twinkle_of(nt_scene_member(style, "twinkle"))};
        l->stars.style.trail_by_light = flag(style, "trailByLight");
        {
            const NtSceneArg brighter = nt_scene_member(style, "glyphs");
            const NtByteView text = nt_scene_present(brighter) ? nt_scene_text(brighter) : (NtByteView){0};
            const size_t length = text.count;
            size_t offset = 0;
            for (int g = 0; g < 3 && offset < length; ++g) {
                uint32_t brighter_scalar = 0;
                if (nt_utf8_decode(text, &offset, &brighter_scalar)) break;
                l->stars.style.glyphs[g] = brighter_scalar;
            }
            if (offset < length) { r = nt_scene_context_fail(c, "layers", "style.glyphs takes at most three characters"); break; }
        }
        if ((r = colors_of(c, nt_scene_member(style, "palette"), &l->stars.style.palette, &l->stars.style.palette_count))) break;
        const NtSceneArg drift = nt_scene_member(s, "drift");
        l->stars.drift = (NtStarDrift){.velocity = vec3_of(nt_scene_member(drift, "velocity")), .wrap = num(drift, "wrap"),
                                       .trail_us = (NtTimeUs)integer(drift, "trailUs")};
        if ((r = provide(c, nt_scene_member(k, "formula"), &l->cells))) break;
        l->cells.paint = rules_of(nt_scene_member(k, "paint"));
        l->cells.stars = (NtCellStars){.seed = (uint32_t)integer(sky, "seed"), .density = num(sky, "density"), .color = color(sky, "color"),
                                       .alpha = num(sky, "alpha"), .twinkle = twinkle_of(nt_scene_member(sky, "twinkle"))};
        if ((r = colors_of(c, nt_scene_member(sky, "palette"), &l->cells.stars.palette, &l->cells.stars.palette_count))) break;
        const NtByteView kinds = nt_scene_text(nt_scene_member(sky, "glyphs"));
        if (kinds.count) {
            uint32_t *scalars;
            if ((r = nt_scene_context_keep(c, kinds.count * sizeof *scalars, (void **)&scalars))) break;
            size_t n = 0;
            for (size_t offset = 0; offset < kinds.count;) {
                if (nt_utf8_decode(kinds, &offset, &scalars[n]) || scalars[n] < 32) { r = nt_scene_context_fail(c, "layers", "stars.glyphs holds a character that cannot be drawn"); break; }
                n++;
            }
            if (r) break;
            l->cells.stars.glyphs = scalars;
            l->cells.stars.glyph_count = n;
        }
        if ((r = provide(c, nt_scene_member(p, "formula"), &l->paint))) break;
    }
    return r;
}

static const NtSceneField raster_fields[] = {
    INT("layers", 0, 64, NULL), INT("keptLayers", 0, 64, NULL), NUM("depthScale", NULL), INT("mergeDepth", 0, 4294967295.0, NULL),
    CHOICE("sampling", SAMPLINGS, NULL),
};
static NtLayerRasterOptions raster_of(NtSceneArg o)
{
    return (NtLayerRasterOptions){.cells = {0, 0}, .layers = (uint32_t)integer(o, "layers"), .kept_layers = (uint32_t)integer(o, "keptLayers"), .depth_scale = num(o, "depthScale"),
                                  .merge_depth = (uint32_t)integer(o, "mergeDepth"), .sampling = (NtSamplingMode)choice(o, "sampling")};
}
static const NtSceneField view_fields[] = {
    COLOR("background", NULL), OBJ("camera", view_camera_fields, NULL), NUM("fovDegrees", "Horizontal; zero is 60."),
    NUM("nearDepth", NULL), NUM("farDepth", NULL), OBJ("raster", raster_fields, "Dot starfield raster rules."),
    OBJ("starTag", tag_fields, NULL),
};

static NtResult view_of(NtSceneContext *c, NtSceneArg o, NtBackdropView *view, CameraPlan **plan)
{
    memset(view, 0, sizeof *view);
    view->background = color(o, "background");
    view->fov_degrees = num(o, "fovDegrees");
    view->near_depth = num(o, "nearDepth");
    view->far_depth = num(o, "farDepth");
    view->raster = raster_of(nt_scene_member(o, "raster"));
    view->star_tag = tag_of(nt_scene_member(o, "starTag"));
    NtResult r = camera_plan(c, nt_scene_member(o, "camera"), plan);
    if (r) return r;
    if ((*plan)->has_math) view->math = &(*plan)->math;
    /* A flight is handed to the view, which samples it at every paint. */
    if ((*plan)->kind == 1) {
        view->flight = &(*plan)->flight;
        view->flight_start_us = (*plan)->start;
        view->exposure_us = (*plan)->exposure;
    }
    return camera_at(*plan, nt_scene_context_time(c), &view->camera, &view->previous, &view->has_previous);
}

/* A stock stage background (<nocturne/stage_background.h>): its record's
 * members, absent ones the named stock's. */
#define STAGE_BACKGROUNDS "solid linear diagonal wave rotating-linear plasma concentric moire aurora interference chevrons diamond"
#define DAY_MS 86400000
#define GLYPHS(n, hi, help_) {.name = n, .type = NT_SCENE_INTEGER, .flags = NT_SCENE_LIST | B, .minimum = 0, .maximum = 1114111, .choices = NULL, \
    .fallback = NULL, .help = help_, .fields = NULL, .field_count = 0, .min_items = 1, .max_items = hi, .property = 0}
static const NtSceneField stage_impulse_fields[] = {
    NUM("x", "Cells from the backdrop's left (rounded to 256ths)."), NUM("y", "Cells from its top."),
    INT("atMs", 0, 9007199254740991.0, "Scene milliseconds it starts at."), INT("strength", 0, 1000, "Thousandths."),
    CHOICE("kind", "ripple nova", "A ripple lives rippleLifeMs, a nova novaDurationMs and draws its glyphs."),
    INT("id", 0, 4294967295.0, "Its palette phase and, for a nova, its star color."),
};
static const NtSceneField stage_option_fields[] = {
    OBJ("pattern", scene_pattern_fields, "The field: the pattern material's members over the stock background's "
                                         "(periodMs from 1; its aspect, scale, base, origin and motion serve the ripples and stars too)."),
    CHOICE("grid", "cells halves vertical-halves braille", "Whole cells in ink, half blocks, side-by-side halves or dithered braille; absent: halves."),
    COLOR("ink", "The cells grid's foreground; absent: #e2d9c9."),
    BOOL("stars", "The star and nova lattice; absent: on."), INT("seed", 0, 4294967295.0, "Absent: 7319."),
    INT("starDensity", 0, 1000, "Thousandths of cells that twinkle; absent: 38."),
    INT("starMinMs", 1, DAY_MS, "Absent: 4400."), INT("starRangeMs", 0, DAY_MS, "A star's period adds up to this; absent: 8200."),
    INT("starDuty", 0, 1000, "Thousandths of a period lit; absent: 540."), INT("starPeak", 0, 1000, "Absent: 730."),
    INT("starAttack", 0, 1000, "Thousandths of the lit time rising; absent: 340."),
    GLYPHS("starGlyphs", NT_STAGE_STAR_GLYPHS, "Scalars the stars draw; absent: twelve dots and braille."),
    COLORS("starColors", "1 to 32 star colors; absent: six pale ones."),
    INT("novaChance", 0, 1000, "Thousandths a lattice tile's nova fires a cycle; absent: 30."),
    INT("novaCycleMs", 1, DAY_MS, "Absent: 45000."), INT("novaDurationMs", 1, DAY_MS, "Absent: 3600."),
    GLYPHS("novaGlyphs", NT_STAGE_NOVA_GLYPHS, "Scalars a nova steps through; absent: five."),
    INT("rippleSpeed", 0, 1000000, "Thousandths of a 256th of a cell a millisecond; absent: 2560."),
    INT("rippleWidth", 1, 1048576, "256ths of a cell; absent: 384."), INT("rippleLifeMs", 1, DAY_MS, "Absent: 3200."),
    INT("rippleOpacity", 0, 1000, "Absent: 280."), INT("rippleRings", 0, 16, "Absent: 2."),
    LST("impulses", stage_impulse_fields, 0, NT_STAGE_IMPULSES, "Ripples and novas at given times."),
};
#undef GLYPHS
#undef DAY_MS

/* The named stock stage background with the options present, made in kept
 * memory; its two layers. */
static NtResult stage_layers(NtSceneContext *c, NtSceneArg name, NtSceneArg o, NtBackdropLayer layers[NT_STAGE_LAYERS])
{
    NtStageBackgroundInfo info;
    NtStageBackground b;
    if (nt_stage_background_info(nt_scene_choice(name), &info) || nt_stage_background_stock(info.name, &b))
        return nt_scene_context_fail(c, "stage", "Unknown stage background");
    const NtSceneArg pattern = nt_scene_member(o, "pattern");
    NtPatternMaterial *p = &b.pattern;
    if (nt_scene_present(nt_scene_member(pattern, "periodMs"))) p->period_ms = (uint32_t)integer(pattern, "periodMs");
    if (nt_scene_present(nt_scene_member(pattern, "base"))) {
        p->base = nt_scene_color(nt_scene_member(pattern, "base"));
        p->base.alpha = 255;
    }
    const NtSceneArg palette = nt_scene_member(pattern, "palette");
    if (nt_scene_present(palette)) {
        p->palette_count = (uint32_t)nt_scene_items(palette);
        for (size_t i = 0; i < p->palette_count; i++) p->palette[i] = nt_scene_color(nt_scene_item(palette, i));
    }
    scene_pattern_members(pattern, p);
#define HAS(n) nt_scene_present(nt_scene_member(o, n))
#define SET(n, member, type) if (HAS(n)) b.member = (type)integer(o, n);
    if (HAS("grid")) b.grid = (NtStageGrid)choice(o, "grid");
    if (HAS("ink")) b.ink = nt_scene_color(nt_scene_member(o, "ink"));
    if (HAS("stars")) b.stars = flag(o, "stars");
    SET("seed", seed, uint32_t) SET("starDensity", star_density, int32_t) SET("starMinMs", star_min_ms, int32_t)
    SET("starRangeMs", star_range_ms, int32_t) SET("starDuty", star_duty, int32_t) SET("starPeak", star_peak, int32_t)
    SET("starAttack", star_attack, int32_t) SET("novaChance", nova_chance, int32_t) SET("novaCycleMs", nova_cycle_ms, int32_t)
    SET("novaDurationMs", nova_duration_ms, int32_t) SET("rippleSpeed", ripple_speed, int32_t)
    SET("rippleWidth", ripple_width, int32_t) SET("rippleLifeMs", ripple_life_ms, int32_t)
    SET("rippleOpacity", ripple_opacity, int32_t) SET("rippleRings", ripple_rings, int32_t)
    if (HAS("starGlyphs")) {
        const NtSceneArg g = nt_scene_member(o, "starGlyphs");
        b.star_glyph_count = (uint32_t)nt_scene_items(g);
        for (size_t i = 0; i < b.star_glyph_count; i++) b.star_glyphs[i] = (uint32_t)nt_scene_integer(nt_scene_item(g, i));
    }
    if (HAS("novaGlyphs")) {
        const NtSceneArg g = nt_scene_member(o, "novaGlyphs");
        b.nova_glyph_count = (uint32_t)nt_scene_items(g);
        for (size_t i = 0; i < b.nova_glyph_count; i++) b.nova_glyphs[i] = (uint32_t)nt_scene_integer(nt_scene_item(g, i));
    }
    if (HAS("starColors")) {
        const NtSceneArg g = nt_scene_member(o, "starColors");
        b.star_color_count = (uint32_t)nt_scene_items(g);
        if (b.star_color_count > NT_STAGE_STAR_COLORS) return nt_scene_context_fail(c, "stageOptions", "At most 32 star colors");
        for (size_t i = 0; i < b.star_color_count; i++) b.star_colors[i] = nt_scene_color(nt_scene_item(g, i));
    }
#undef SET
#undef HAS
    NtStageImpulse impulses[NT_STAGE_IMPULSES];
    const NtSceneArg list = nt_scene_member(o, "impulses");
    b.impulse_count = nt_scene_items(list);
    for (size_t i = 0; i < b.impulse_count; i++) {
        const NtSceneArg e = nt_scene_item(list, i);
        const double x = num(e, "x") * 256 + .5, y = num(e, "y") * 256 + .5;
        if (!(x >= -1073741824.0 && x <= 1073741824.0 && y >= -1073741824.0 && y <= 1073741824.0))
            return nt_scene_context_fail(c, "stageOptions", "An impulse is out of range");
        impulses[i] = (NtStageImpulse){.x = (int32_t)floor(x), .y = (int32_t)floor(y), .at_ms = (uint64_t)integer(e, "atMs"),
                                       .strength = (int32_t)integer(e, "strength"), .kind = (NtStageImpulseKind)choice(e, "kind"),
                                       .id = (uint32_t)integer(e, "id")};
    }
    b.impulses = impulses;
    if (!nt_stage_background_valid(&b)) return nt_scene_context_fail(c, "stageOptions", "Stage option out of range");
    void *memory;
    NtResult r = nt_scene_context_keep(c, nt_stage_size_(), &memory);
    if (!r) r = nt_stage_init_(memory, &b);
    return r ? r : nt_stage_layers(memory, layers);
}

static const NtSceneField backdrop_fields[] = {
    LST("layers", scene_backdrop_layer_fields, 0, 64, "Sample-stage layers first."), OBJ("view", view_fields, NULL),
    {.name = "windowBackground", .type = NT_SCENE_CHOICE, .flags = NT_SCENE_NULLABLE, .minimum = 0, .maximum = 0, .choices = WINDOW_BACKGROUNDS,
     .fallback = NULL, .help = "A stock window background drawn under `layers` with the warp's starfield flying over it "
                               "(nt_window_background_warp); the view's background is the paper.",
     .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    OBJ("windowBackgroundOptions", scene_window_background_fields, "The window background's sampling, motion, stars and palette."),
    {.name = "stage", .type = NT_SCENE_CHOICE, .flags = NT_SCENE_NULLABLE, .minimum = 0, .maximum = 0, .choices = STAGE_BACKGROUNDS,
     .fallback = NULL, .help = "A stock stage background drawn under `layers`, which are then cell-stage layers: a pattern field with "
                               "ripples and a star and nova lattice (nt_stage_layers), one name per pattern kind.",
     .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    OBJ("stageOptions", stage_option_fields, "The stage background's pattern, grid, stars, novas, ripples and impulses."),
    INT("frameUs", 0, US, "Repaint cadence under full motion. Zero repaints 30 times a second when the camera flies or a layer twinkles, and otherwise only with the tree."),
    OBJ("preferred", size_fields, "Cells wanted on an unbounded axis."),
    FLD("clock", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, "Any value; an expression of time realizes the element at every settle, "
        "for fields that are themselves expressions of time. A flight and a twinkle need none."),
};

static NtResult op_backdrop(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtBackdropOptions o;
    memset(&o, 0, sizeof o);
    NtBackdropLayer *layers;
    CameraPlan *plan;
    NtResult r = scene_backdrop_layers(c, nt_scene_get(a, "layers"), &layers, &o.count);
    if (!r) r = view_of(c, nt_scene_get(a, "view"), &o.view, &plan);
    if (r) return r;
    const NtSceneArg window = nt_scene_get(a, "windowBackground");
    if (!nt_scene_present(window) && nt_scene_present(nt_scene_get(a, "windowBackgroundOptions")))
        return nt_scene_context_fail(c, "windowBackgroundOptions", "windowBackgroundOptions requires windowBackground");
    const NtSceneArg stage = nt_scene_get(a, "stage");
    if (!nt_scene_present(stage) && nt_scene_present(nt_scene_get(a, "stageOptions")))
        return nt_scene_context_fail(c, "stageOptions", "stageOptions requires stage");
    if (nt_scene_present(stage) && nt_scene_present(window))
        return nt_scene_context_fail(c, "stage", "A backdrop takes a stage or a windowBackground, not both");
    if (nt_scene_present(stage)) {
        /* The stage's two layers first, then the document's own, which draw
         * over it, so they are cell-stage layers. */
        for (size_t i = 0; i < o.count; i++)
            if ((layers[i].kind == NT_BACKDROP_LAYER_FIELD && layers[i].field.grid == NT_BACKDROP_SAMPLES) ||
                (layers[i].kind == NT_BACKDROP_LAYER_STARS && layers[i].stars.output == NT_STARS_DOTS))
                return nt_scene_context_fail(c, "layers", "Layers over a stage draw on cells: a field on the half, vertical, cell or dither "
                                                          "grid, glyph stars, cells or paint (samples and dot stars come before every cell layer)");
        NtBackdropLayer *all;
        if ((r = nt_scene_context_keep(c, (o.count + NT_STAGE_LAYERS) * sizeof *all, (void **)&all))) return r;
        if ((r = stage_layers(c, stage, nt_scene_get(a, "stageOptions"), all))) return r;
        for (size_t i = 0; i < o.count; i++) all[NT_STAGE_LAYERS + i] = layers[i];
        layers = all;
        o.count += NT_STAGE_LAYERS;
    }
    if (nt_scene_present(window)) {
        /* The warp's two layers first, then the document's own, which draw over
         * them on cells as over a stage: a samples field or dot stars there was
         * taken and then could not be drawn. */
        for (size_t i = 0; i < o.count; i++)
            if ((layers[i].kind == NT_BACKDROP_LAYER_FIELD && layers[i].field.grid == NT_BACKDROP_SAMPLES) ||
                (layers[i].kind == NT_BACKDROP_LAYER_STARS && layers[i].stars.output == NT_STARS_DOTS))
                return nt_scene_context_fail(c, "layers", "Layers over a window background draw on cells: a field on the half, vertical, "
                                                          "cell or dither grid, glyph stars, cells or paint");
        NtWindowBackground *background;
        NtBackdropLayer *all;
        if ((r = scene_window_background(c, "windowBackground", window, nt_scene_get(a, "windowBackgroundOptions"), &background))) return r;
        if ((r = nt_scene_context_keep(c, (o.count + NT_WINDOW_WARP_LAYERS) * sizeof *all, (void **)&all))) return r;
        if ((r = nt_window_background_warp(background, all))) return r;
        /* "none" leaves out the stars that fly past as it does the ones in the background's cells. */
        const NtSceneArg stars = nt_scene_member(nt_scene_get(a, "windowBackgroundOptions"), "stars");
        const size_t first = nt_scene_present(stars) && nt_scene_choice(stars) == NT_WINDOW_BACKGROUND_NO_STARS ? 1 : NT_WINDOW_WARP_LAYERS;
        for (size_t i = 0; i < o.count; i++) all[first + i] = layers[i];
        layers = all;
        o.count += first;
    }
    o.layers = layers;
    o.view.size = cells_of(nt_scene_get(a, "preferred"));
    o.repaint_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "frameUs"));
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_backdrop_set(nt_scene_context_tree(c), node, &o);
    NtNodeId out;
    r = nt_backdrop_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), nt_scene_context_mount(c), &o, &out);
    return r ? r : nt_scene_context_bind(c, out);
}

/* ---- layer view ---- */

/* A stock weather or surface field in place of a formula (<nocturne/weather.h>). */
static const NtSceneField weather_camera_fields[] = {
    VEC3("position", NULL), NUM("yaw", NULL), NUM("pitch", NULL), NUM("roll", NULL), NUM("fov", "Degrees."), NUM("near", NULL),
    NUM("far", NULL), NUM("span", "Orthographic: world units across the screen."), BOOL("orthographic", NULL),
};
static const NtSceneField weather_reemit_fields[] = {
    INT("atUs", 1, US, NULL), INT("tile", 0, 4294967295.0, NULL), INT("count", 1, 4096, NULL), VEC3("velocity", NULL),
};
static const NtSceneField weather_option_fields[] = {
    INT("seed", 0, 4294967295.0, NULL), VEC3("emitter", "World position; stock is the weather's."),
    VEC3("orientation", "Degrees about X, Y, Z."), NUM("durationMs", "1..600000: the event's life."),
    NUM("speed", "0..1000 a second."), NUM("intensity", "0..4."), NUM("width", "0.05..100 cells."), NUM("gravity", "-1000..1000."),
    NUM("scale", "0.01..100."), NUM("opacity", "0..1."), NUM("strength", "0..1."), INT("count", 1, 4096, NULL),
    INT("rings", 1, 16, NULL), NUM("lifetimeMinMs", "Stepped: with lifetimeMaxMs."), NUM("lifetimeMaxMs", NULL),
    NUM("runningMs", "Stepped: births spread over it."), VEC3("velocity", "Stepped: the birth velocity."),
    NUM("drag", "Stepped: 0..100."), INT("deposits", 1, 4096, "Stepped: the floor's individual deposits."),
    OBJ("reemit", weather_reemit_fields, "Stepped: release count particles of a floor tile at atUs."),
    OBJ("camera", weather_camera_fields, "Stock: at (24, 16, 36), yaw -33, pitch -12, fov 67, depths 0.15 to 500."),
    INT("viewportRows", 0, 1048576, "Rows the camera projects into; stock is the rows less four."),
    INT("repeatUs", 1, US, "The weather's clock is the time modulo it."),
};
static const NtSceneField field_surface_fields[] = { NUM("x", NULL), NUM("y", NULL), NUM("width", NULL), NUM("height", NULL) };
static const NtSceneField field_velocity_items[] = { NUM("x", NULL), NUM("y", NULL) };
static const NtSceneField surface_field_option_fields[] = {
    CHOICE("mode", "band optics paint", "Stock: band in draws, paint in paints."), NUM("x", "Cells."), NUM("y", NULL),
    NUM("width", NULL), NUM("speed", NULL), NUM("strength", NULL), INT("atUs", 0, CLOCK, "Birth time."), INT("lifeUs", 0, US, NULL),
    BOOL("continuous", NULL), INT("falloff", 0, 8, NULL), NUM("frequency", NULL), NUM("phase", "Degrees."),
    NUM("interference", NULL), TUP("velocity", field_velocity_items, 0, 0, 0, "Cells a second."), INT("rings", 0, 16, NULL),
    OBJ("surface", field_surface_fields, "Clip to this rectangle of cells."), INT("id", 0, 4294967295.0, NULL),
    INT("seed", 0, 4294967295.0, NULL),
};
#define WEATHER_FIELDS \
    {.name = "weather", .type = NT_SCENE_CHOICE, .flags = NT_SCENE_NULLABLE, .minimum = 0, .maximum = 0, .choices = WEATHER_NAMES, \
     .fallback = NULL, .help = "A stock weather (nt_weather_draw, nt_weather_paint) in place of formula.", .fields = NULL, \
     .field_count = 0, .min_items = 0, .max_items = 0, .property = 0}, \
    OBJ("weatherOptions", weather_option_fields, "The weather's parameters; a weather refuses those it does not take."), \
    {.name = "surfaceField", .type = NT_SCENE_CHOICE, .flags = NT_SCENE_NULLABLE, .minimum = 0, .maximum = 0, \
     .choices = SURFACE_FIELD_NAMES, .fallback = NULL, .help = "A stock surface field (nt_surface_field_blend, " \
     "nt_surface_field_paint) in place of formula.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0}, \
    OBJ("surfaceFieldOptions", surface_field_option_fields, "The field record over its mode's stock.")
static const NtSceneField draw_fields[] = { CBK("formula", "layer-draw", 0, "Provider of a sample-stage draw."), WEATHER_FIELDS };
static const NtSceneField paint_fields[] = { CBK("formula", "layer-paint", 0, "Provider of a cell-stage paint."), WEATHER_FIELDS };

/* The weather options a document gives, as the record's set members. */
static NtResult weather_options_of(NtSceneContext *c, NtSceneArg o, NtWeatherOptions *out)
{
    memset(out, 0, sizeof *out);
#define SET(name, bit, member, read) \
    if (nt_scene_present(nt_scene_member(o, name))) { out->member = read(nt_scene_member(o, name)); out->set |= bit; }
    SET("seed", NT_WEATHER_SET_SEED, seed, (uint32_t)nt_scene_integer)
    SET("emitter", NT_WEATHER_SET_EMITTER, emitter, vec3_of)
    SET("orientation", NT_WEATHER_SET_ORIENTATION, orientation, vec3_of)
    SET("durationMs", NT_WEATHER_SET_DURATION, duration_ms, nt_scene_number)
    SET("speed", NT_WEATHER_SET_SPEED, speed, nt_scene_number)
    SET("intensity", NT_WEATHER_SET_INTENSITY, intensity, nt_scene_number)
    SET("width", NT_WEATHER_SET_WIDTH, width, nt_scene_number)
    SET("gravity", NT_WEATHER_SET_GRAVITY, gravity, nt_scene_number)
    SET("scale", NT_WEATHER_SET_SCALE, scale, nt_scene_number)
    SET("opacity", NT_WEATHER_SET_OPACITY, opacity, nt_scene_number)
    SET("strength", NT_WEATHER_SET_STRENGTH, strength, nt_scene_number)
    SET("count", NT_WEATHER_SET_COUNT, count, (uint32_t)nt_scene_integer)
    SET("rings", NT_WEATHER_SET_RINGS, rings, (uint32_t)nt_scene_integer)
    SET("runningMs", NT_WEATHER_SET_RUNNING, running_ms, nt_scene_number)
    SET("velocity", NT_WEATHER_SET_VELOCITY, velocity, vec3_of)
    SET("drag", NT_WEATHER_SET_DRAG, drag, nt_scene_number)
    SET("deposits", NT_WEATHER_SET_DEPOSITS, deposits, (uint32_t)nt_scene_integer)
    SET("viewportRows", NT_WEATHER_SET_VIEWPORT, viewport_rows, (int32_t)nt_scene_integer)
    SET("repeatUs", NT_WEATHER_SET_REPEAT, repeat_us, (NtTimeUs)nt_scene_integer)
#undef SET
    const bool lmin = nt_scene_present(nt_scene_member(o, "lifetimeMinMs")), lmax = nt_scene_present(nt_scene_member(o, "lifetimeMaxMs"));
    if (lmin != lmax) return nt_scene_context_fail(c, "weatherOptions", "lifetimeMinMs and lifetimeMaxMs go together");
    if (lmin) {
        out->set |= NT_WEATHER_SET_LIFETIME;
        out->lifetime_min_ms = num(o, "lifetimeMinMs");
        out->lifetime_max_ms = num(o, "lifetimeMaxMs");
    }
    const NtSceneArg re = nt_scene_member(o, "reemit");
    if (nt_scene_present(re)) {
        if (!nt_scene_present(nt_scene_member(re, "atUs")) || !nt_scene_present(nt_scene_member(re, "count")))
            return nt_scene_context_fail(c, "weatherOptions", "reemit takes atUs and count");
        out->set |= NT_WEATHER_SET_REEMIT;
        out->reemit = (NtWeatherReemit){.at_us = (NtTimeUs)integer(re, "atUs"), .tile = (uint32_t)integer(re, "tile"),
                                        .count = (uint32_t)integer(re, "count"), .velocity = vec3_of(nt_scene_member(re, "velocity"))};
    }
    const NtSceneArg cam = nt_scene_member(o, "camera");
    if (nt_scene_present(cam)) {
        /* Members the camera leaves out keep the stock camera's. */
        NtWeatherCamera k = nt_weather_camera_default();
        if (nt_scene_present(nt_scene_member(cam, "position"))) k.pose.position = vec3_of(nt_scene_member(cam, "position"));
        if (nt_scene_present(nt_scene_member(cam, "yaw"))) k.pose.yaw = num(cam, "yaw");
        if (nt_scene_present(nt_scene_member(cam, "pitch"))) k.pose.pitch = num(cam, "pitch");
        if (nt_scene_present(nt_scene_member(cam, "roll"))) k.pose.roll = num(cam, "roll");
        if (nt_scene_present(nt_scene_member(cam, "fov"))) k.fov_degrees = num(cam, "fov");
        if (nt_scene_present(nt_scene_member(cam, "near"))) k.near_depth = num(cam, "near");
        if (nt_scene_present(nt_scene_member(cam, "far"))) k.far_depth = num(cam, "far");
        if (nt_scene_present(nt_scene_member(cam, "span"))) k.span = num(cam, "span");
        k.orthographic = flag(cam, "orthographic");
        out->camera = k;
        out->set |= NT_WEATHER_SET_CAMERA;
    }
    return NT_RESULT_OK;
}

/* A surface field: its name's stock in the mode, with the members a
 * document gives. */
static NtResult surface_field_of(NtSceneContext *c, NtSceneArg name, NtSceneArg o, bool paints, NtSurfaceField *out)
{
    static const char *const names[] = {"silk-tide", "satin-rings", "opal-fronts", "interference-tide"};
    const NtSceneArg mode_arg = nt_scene_member(o, "mode");
    const NtSurfaceFieldMode mode = nt_scene_present(mode_arg) ? (NtSurfaceFieldMode)nt_scene_choice(mode_arg) :
                                    paints ? NT_SURFACE_FIELD_PAINT : NT_SURFACE_FIELD_BAND;
    if ((mode == NT_SURFACE_FIELD_PAINT) != paints)
        return nt_scene_context_fail(c, "surfaceFieldOptions", paints ? "A painted field paints; band and optics fields draw"
                                                                       : "A band or optics field draws; a painted field paints");
    const size_t index = nt_scene_choice(name);
    if (index >= 4 || nt_surface_field_stock(names[index], mode, out)) return nt_scene_context_fail(c, "surfaceField", "Unknown surface field");
#define SET(key, member, read) if (nt_scene_present(nt_scene_member(o, key))) out->member = read(nt_scene_member(o, key));
    SET("x", x, nt_scene_number)
    SET("y", y, nt_scene_number)
    SET("width", width, nt_scene_number)
    SET("speed", speed, nt_scene_number)
    SET("strength", strength, nt_scene_number)
    SET("atUs", at_us, (NtTimeUs)nt_scene_integer)
    SET("lifeUs", life_us, (NtTimeUs)nt_scene_integer)
    SET("continuous", continuous, nt_scene_bool)
    SET("falloff", falloff, (uint32_t)nt_scene_integer)
    SET("frequency", frequency, nt_scene_number)
    SET("phase", phase, nt_scene_number)
    SET("interference", interference, nt_scene_number)
    SET("rings", rings, (uint32_t)nt_scene_integer)
    SET("id", id, (uint32_t)nt_scene_integer)
    SET("seed", seed, (uint32_t)nt_scene_integer)
#undef SET
    const NtSceneArg v = nt_scene_member(o, "velocity"), surface = nt_scene_member(o, "surface");
    if (nt_scene_present(v)) {
        out->vx = nt_scene_number(nt_scene_item(v, 0));
        out->vy = nt_scene_number(nt_scene_item(v, 1));
    }
    if (nt_scene_present(surface)) {
        out->surface = true;
        out->surface_x = num(surface, "x");
        out->surface_y = num(surface, "y");
        out->surface_width = num(surface, "width");
        out->surface_height = num(surface, "height");
    }
    bool live;
    return nt_surface_field_live(out, 0, &live) ? nt_scene_context_fail(c, "surfaceFieldOptions", "Invalid surface field") : NT_RESULT_OK;
}

/* One draw or paint item: a formula, a stock weather or a surface field,
 * kept for this realization. */
static NtResult layer_item(NtSceneContext *c, NtSceneArg item, bool paints, void *record)
{
    const NtSceneArg formula = nt_scene_member(item, "formula"), weather = nt_scene_member(item, "weather");
    const NtSceneArg field = nt_scene_member(item, "surfaceField");
    const char *list = paints ? "paints" : "draws";
    if (nt_scene_present(formula) + nt_scene_present(weather) + nt_scene_present(field) != 1)
        return nt_scene_context_fail(c, list, "Each item takes one of formula, weather and surfaceField");
    if (!nt_scene_present(weather) && nt_scene_present(nt_scene_member(item, "weatherOptions")))
        return nt_scene_context_fail(c, "weatherOptions", "weatherOptions requires weather");
    if (!nt_scene_present(field) && nt_scene_present(nt_scene_member(item, "surfaceFieldOptions")))
        return nt_scene_context_fail(c, "surfaceFieldOptions", "surfaceFieldOptions requires surfaceField");
    if (nt_scene_present(formula)) return provide(c, formula, record);
    NtResult r;
    if (nt_scene_present(weather)) {
        NtWeatherOptions o;
        void *memory;
        if ((r = weather_options_of(c, nt_scene_member(item, "weatherOptions"), &o))) return r;
        if ((r = nt_scene_context_keep(c, nt_weather_size_(), &memory))) return r;
        NtWeatherInfo info;
        if (nt_weather_info(nt_scene_choice(weather), &info)) return nt_scene_context_fail(c, "weather", "Unknown weather");
        if (nt_weather_init_(memory, info.name, &o))
            return nt_scene_context_fail(c, "weatherOptions", "Invalid weather options: out of range, or a parameter the weather does not take");
        if (paints) *(NtLayerViewPaint *)record = (NtLayerViewPaint){.paint = nt_weather_paint, .user = memory};
        else *(NtLayerViewDraw *)record = (NtLayerViewDraw){.draw = nt_weather_draw, .user = memory};
        return NT_RESULT_OK;
    }
    NtSurfaceField *f;
    if ((r = nt_scene_context_keep(c, sizeof *f, (void **)&f))) return r;
    if ((r = surface_field_of(c, field, nt_scene_member(item, "surfaceFieldOptions"), paints, f))) return r;
    if (paints) *(NtLayerViewPaint *)record = (NtLayerViewPaint){.paint = nt_surface_field_paint_layer, .user = f};
    else *(NtLayerViewDraw *)record = (NtLayerViewDraw){.draw = nt_surface_field_draw_layer, .user = f};
    return NT_RESULT_OK;
}
static const NtSceneField layer_view_fields[] = {
    OBJ("raster", raster_fields, NULL), COLOR("background", NULL),
    LST("backdrop", scene_backdrop_layer_fields, 0, 64, "Sample-stage backdrop layers drawn into the raster first."),
    OBJ("view", view_fields, "The backdrop's view."),
    LST("draws", draw_fields, 0, 1024, NULL), CBK("resolve", "layer-resolve", 0, "A cell rule; absent is stock."),
    LST("paints", paint_fields, 0, 1024, NULL), BOOL("skipSpaces", "Write a space cell's background only."),
    INT("frameUs", 0, US, NULL), OBJ("preferred", size_fields, NULL),
};

static NtResult op_layer_view(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtLayerViewOptions o;
    memset(&o, 0, sizeof o);
    o.raster = raster_of(nt_scene_get(a, "raster"));
    o.background = nt_scene_color(nt_scene_get(a, "background"));
    NtBackdropLayer *layers;
    NtResult r = scene_backdrop_layers(c, nt_scene_get(a, "backdrop"), &layers, &o.backdrop_count);
    o.backdrop = layers;
    CameraPlan *plan;
    if (!r && o.backdrop_count) r = view_of(c, nt_scene_get(a, "view"), &o.backdrop_view, &plan);
    const NtSceneArg draws = nt_scene_get(a, "draws"), paints = nt_scene_get(a, "paints");
    NtLayerViewDraw *d = NULL;
    NtLayerViewPaint *p = NULL;
    o.draw_count = nt_scene_items(draws);
    o.paint_count = nt_scene_items(paints);
    if (!r && o.draw_count) r = nt_scene_context_keep(c, o.draw_count * sizeof *d, (void **)&d);
    if (!r && o.paint_count) r = nt_scene_context_keep(c, o.paint_count * sizeof *p, (void **)&p);
    for (size_t i = 0; !r && i < o.draw_count; i++) r = layer_item(c, nt_scene_item(draws, i), false, &d[i]);
    for (size_t i = 0; !r && i < o.paint_count; i++) r = layer_item(c, nt_scene_item(paints, i), true, &p[i]);
    if (r) return r;
    o.draws = d;
    o.paints = p;
    o.resolve = (NtLayerResolve)function_of(c, nt_scene_get(a, "resolve"), &o.resolve_user);
    o.skip_spaces = nt_scene_bool(nt_scene_get(a, "skipSpaces"));
    o.frame_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "frameUs"));
    o.preferred = cells_of(nt_scene_get(a, "preferred"));
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_layer_view_set(nt_scene_context_tree(c), node, &o);
    NtNodeId out;
    r = nt_layer_view_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), nt_scene_context_mount(c), &o, &out);
    return r ? r : nt_scene_context_bind(c, out);
}

#define OP(name_, kind_, help_, fields_, apply_, realizes_) {.name = name_, .help = help_, .kind = kind_, .fields = fields_, .field_count = COUNT(fields_), .check = NULL, .apply = apply_, .user = NULL, .flags = 0, .realizes = realizes_, .save = NULL, .load = NULL, .collect = NULL}

NtResult nt_scene_register_spatial(NtScene *scene)
{
    const NtSceneOp ops[] = {
        OP("mesh", NT_SCENE_OP_RESOURCE, "A triangle mesh from OBJ text, base64 OBJ, or vertex and face lists with colors.",
           mesh_fields, op_mesh, "nt_spatial_mesh_decode_obj_with nt_spatial_mesh_create"),
        OP("image", NT_SCENE_OP_RESOURCE, "An RGBA image, for textures.", image_fields, op_image, NULL),
        OP("model-view", NT_SCENE_OP_ELEMENT, "A view of one mesh with extra lines and points, from an orbit, a fixed camera or a flight.", model_fields, op_model_view,
           "nt_model_view_mount nt_model_view_set"),
        OP("graph-scene", NT_SCENE_OP_ELEMENT, "A graph laid out and drawn in world space with cards.", graph_scene_fields,
           op_graph_scene, "nt_graph_scene_mount nt_graph_scene_set"),
        OP("backdrop", NT_SCENE_OP_ELEMENT, "Backdrop layers (fields, starfields, cells, stock skies, a stock window background, a stock stage background) under a camera from a pose, flight or rig.",
           backdrop_fields, op_backdrop, "nt_backdrop_mount nt_backdrop_set nt_flight_pose nt_camera_rig_compose nt_window_background_warp nt_sky_layers nt_stage_layers"),
        OP("layer-view", NT_SCENE_OP_ELEMENT, "A layer raster drawn by formulas, stock weathers, surface fields and backdrop layers, "
           "resolved and painted in cells.", layer_view_fields, op_layer_view,
           "nt_layer_view_mount nt_layer_view_set nt_weather_draw nt_weather_paint nt_surface_field_blend nt_surface_field_paint"),
    };
    for (size_t i = 0; i < COUNT(ops); i++) {
        const NtResult r = nt_scene_register(scene, &ops[i]);
        if (r) return r;
    }
    return NT_RESULT_OK;
}
