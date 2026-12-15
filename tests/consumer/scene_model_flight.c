/* A flight in a model view: the pose it draws is the pose a backdrop's
 * render receives from the same flight at the same time, in every draw mode
 * and in both projections; it takes the place of the orbit's values and goes
 * when its field goes; it holds under reduced motion, repaints at frameUs,
 * rests when its script has ended, and comes back from a snapshot. */
#include <nocturne/backdrop.h>
#include <nocturne/model_view.h>
#include <nocturne/scene.h>
#include <nocturne/scene_spatial.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "scene model flight line %d: %s\n", __LINE__, #condition); \
    exit(EXIT_FAILURE); \
} } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)
enum { W = 48, H = 18 };

/* A floor, a box on it and a tall post: something to fly over, into and past. */
#define PLACE \
    "v -12 0 12 0.4 0.4 0.5\\nv 12 0 12 0.4 0.4 0.5\\nv 12 0 -12 0.7 0.7 0.8\\nv -12 0 -12 0.7 0.7 0.8\\nf 1 2 3 4\\n" \
    "v -2 0 2 1 0.5 0.2\\nv 2 0 2 1 0.5 0.2\\nv 2 0 -2 1 0.8 0.2\\nv -2 0 -2 1 0.8 0.2\\n" \
    "v -2 4 2 1 0.5 0.2\\nv 2 4 2 1 0.5 0.2\\nv 2 4 -2 1 0.8 0.2\\nv -2 4 -2 1 0.8 0.2\\n" \
    "f 5 6 10 9\\nf 6 7 11 10\\nf 7 8 12 11\\nf 8 5 9 12\\nf 9 10 11 12\\n" \
    "v 6 0 -5 0.3 1 0.6\\nv 7 0 -5 0.3 1 0.6\\nv 7 9 -5 0.3 1 0.6\\nv 6 9 -5 0.3 1 0.6\\nf 13 14 15 16\\nf 16 15 14 13\\n"
static const char mesh[] = "{\"op\":\"mesh\",\"id\":\"m\",\"obj\":\"" PLACE "\"}";

/* The plans: a script that banks through turns and plays again, an eased one that ends, a cruise along a heading
 * that is not the view's, and an orbit. */
static const char *const flights[] = {
    "{\"kind\":\"steps\",\"repeat\":true,\"origin\":{\"position\":[0,3,14]},\"lookPitchMin\":-90,\"lookPitchMax\":90,\"steps\":["
    "{\"kind\":\"cruise\",\"durationUs\":1500000,\"speed\":6,\"roll\":20},{\"kind\":\"turn\",\"durationUs\":2500000,\"speed\":5,\"degrees\":130,\"bank\":20,\"coordinated\":true}]}",
    "{\"kind\":\"steps\",\"profile\":\"eased\",\"easing\":\"ease-in-out\",\"origin\":{\"position\":[2,5,13],\"pitch\":-12},\"steps\":["
    "{\"kind\":\"cruise\",\"durationUs\":2000000,\"speed\":5},{\"kind\":\"turn\",\"durationUs\":1000000,\"degrees\":35}]}",
    "{\"kind\":\"cruise\",\"cruiseSpeed\":1.5,\"heading\":true,\"headingYaw\":90,\"headingPitch\":25,\"origin\":{\"position\":[-6,2,12]}}",
    "{\"kind\":\"orbit\",\"origin\":{\"position\":[0,9,11]},\"orbit\":{\"target\":[0,1,0],\"periodSeconds\":9,\"bank\":15}}",
};
enum { FLIGHTS = sizeof flights / sizeof *flights };

static void run(NtScene *scene, const char *text)
{
    if (nt_scene_command(scene, (NtByteView){text, strlen(text)}) != NT_RESULT_OK) {
        fprintf(stderr, "%s\n", nt_scene_error(scene));
        CHECK(!"the document is accepted");
    }
}

static NtScene *new_scene(void)
{
    NtScene *scene = NULL;
    OK(nt_scene_create(NULL, NULL, &scene));
    OK(nt_scene_register_stock(scene));
    OK(nt_scene_register_spatial(scene));
    return scene;
}

/* A model view of the place with these fields; on a view that is there, these fields replace its own and the rest stay. */
static NtResult view(NtScene *scene, const char *fields)
{
    static char command[4096];
    snprintf(command, sizeof command, "{\"op\":\"model-view\",\"id\":\"v\",\"mesh\":\"m\",\"tint\":\"#ffffff\",\"light\":{\"direction\":[0.35,-0.5,-0.8],\"ambient\":0.3},"
             "\"sample\":{\"mode\":\"half-block\"}%s%s}", *fields ? "," : "", fields);
    return nt_scene_command(scene, (NtByteView){command, strlen(command)});
}

static NtScene *scene_with(const char *fields)
{
    NtScene *scene = new_scene();
    run(scene, mesh);
    if (view(scene, fields) != NT_RESULT_OK) { fprintf(stderr, "%s\n", nt_scene_error(scene)); CHECK(!"the view is accepted"); }
    return scene;
}

/* A frame as text: every cell's glyph and colours. */
static char *cells(const NtFrame *frame)
{
    enum { CELL = 28 };
    char *out = calloc((size_t)W * H, CELL);
    CHECK(out);
    size_t n = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            NtCellView c;
            OK(nt_frame_cell(frame, (NtCellPoint){x, y}, &c));
            const NtRgba f = c.style.foreground, b = c.style.background;
            n += (size_t)snprintf(out + n, CELL, "%.*s%02x%02x%02x%02x%02x%02x%02x%02x|", (int)(c.glyph.count < 4 ? c.glyph.count : 4), c.glyph.data,
                                  f.red, f.green, f.blue, f.alpha, b.red, b.green, b.blue, b.alpha);
        }
    return out;
}

static char *frame_at(NtScene *scene, NtTimeUs time, NtMotionPolicy motion)
{
    const NtFrame *frame;
    OK(nt_scene_advance(scene, time, motion));
    if (nt_scene_render(scene, (NtCellSize){W, H}, &frame) != NT_RESULT_OK) { fprintf(stderr, "%s\n", nt_scene_error(scene)); CHECK(!"the frame renders"); }
    return cells(frame);
}

/* How many cells differ from the frame's corner, so that a comparison of two empty frames proves nothing. */
static int drawn(const char *text)
{
    int count = 0;
    const size_t first = (size_t)(strchr(text, '|') - text);
    for (const char *p = text; *p; p = strchr(p, '|') + 1) {
        const size_t n = (size_t)(strchr(p, '|') - p);
        count += n != first || memcmp(p, text, n);
    }
    return count;
}

/* ---- the pose a backdrop draws with ---- */

static NtCameraPose seen;
static NtResult see(void *user, const NtBackdropView *v, NtBackdropSample sample, double *out)
{
    (void)user;
    (void)sample;
    seen = v->camera;
    *out = 0;
    return NT_RESULT_OK;
}
static NtResult fill_seeing(void *instance, void *record)
{
    (void)instance;
    ((NtBackdropField *)record)->scalar = see;
    return NT_RESULT_OK;
}

static NtCameraPose backdrop_pose(const char *flight, NtTimeUs time)
{
    static char command[4096];
    NtScene *scene = new_scene();
    const NtSceneCallback field = {.name = "seeing", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))fill_seeing, .signature = "backdrop-field"};
    OK(nt_scene_register_callback(scene, &field));
    snprintf(command, sizeof command, "{\"op\":\"backdrop\",\"id\":\"b\",\"layers\":[{\"kind\":\"field\",\"field\":{\"formula\":\"seeing\",\"grid\":\"cell\"}}],"
             "\"view\":{\"camera\":{\"startUs\":500000,\"flight\":%s}}}", flight);
    run(scene, command);
    memset(&seen, 0, sizeof seen);
    free(frame_at(scene, time, NT_MOTION_FULL));
    nt_scene_destroy(scene);
    return seen;
}

/* The place from a fixed camera at a pose, through the component itself: the frame a flight at that pose must draw.
 * The projection is the one the header of the hook states: the field of view, or the size that fits the mesh. */
static char *fixed_view(const NtCameraPose *pose, NtModelDraw draw, bool orthographic, double field_of_view)
{
    static char source[2048];
    size_t n = 0;
    for (const char *p = PLACE; *p; ++p) {
        if (p[0] == '\\' && p[1] == 'n') { source[n++] = '\n'; ++p; }
        else source[n++] = *p;
    }
    NtSpatialMesh *place;
    OK(nt_spatial_mesh_decode_obj(NULL, (NtByteView){source, n}, &place));
    NtModelViewOptions o = {.mesh = place, .tint = {255, 255, 255, 255}, .draw = draw, .custom_camera = true, .point_radius = 1,
                            .light = {.direction = {.35, -.5, -.8}, .ambient = .3}, .sample = {.mode = NT_SAMPLE_HALF_BLOCK}};
    OK(nt_camera_pose_to_spatial(pose, NULL, &o.camera));
    /* The place's box is 24 by 9 by 24 about (0, 4.5, 0). */
    const double radius = sqrt(12 * 12 + 4.5 * 4.5 + 12 * 12), aspect = W * 2.0 / (H * 4);
    const double half = orthographic ? radius * 1.04 : tan(field_of_view / 2);
    const NtVec3 d = {pose->position.x, pose->position.y - 4.5, pose->position.z};
    o.projection = (NtSpatialProjection){.kind = orthographic ? NT_SPATIAL_ORTHOGRAPHIC : NT_SPATIAL_PERSPECTIVE, .half_width = half * aspect, .half_height = half,
                                         .near_depth = radius * .001, .far_depth = sqrt(d.x * d.x + d.y * d.y + d.z * d.z) + radius * 1.5};
    NtTree *tree;
    OK(nt_tree_create(NULL, &tree));
    NtNodeId node;
    OK(nt_model_view_mount(tree, (NtNodeId){0}, (NtMountOptions){.enabled = true}, &o, &node));
    OK(nt_tree_tick(tree, 0, NT_MOTION_FULL));
    OK(nt_tree_publish(tree, (NtCellSize){W, H}));
    char *out = cells(nt_tree_frame(tree));
    nt_tree_destroy(tree);
    nt_spatial_mesh_destroy(place);
    return out;
}

static void poses(void)
{
    static const NtTimeUs times[] = {0, 400000, 1300000, 2600000, 5200000, 21700000};
    static const char *const draws[] = {"faces", "wire", "faces-and-wire", "points"};
    static char fields[4096];
    int compared = 0, full = 0;
    for (size_t f = 0; f < FLIGHTS; ++f)
        for (int mode = 0; mode < 5; ++mode) {
            const bool orthographic = mode == 4;
            snprintf(fields, sizeof fields, "\"flight\":%s,\"flightStartUs\":500000,\"fieldOfView\":0.9,\"pointRadius\":1,\"draw\":\"%s\"%s", flights[f],
                     draws[mode % 4], orthographic ? ",\"orthographic\":true" : "");
            NtScene *scene = scene_with(fields);
            char *last = NULL;
            int changes = 0;
            for (size_t t = 0; t < sizeof times / sizeof *times; ++t) {
                const NtCameraPose pose = backdrop_pose(flights[f], times[t]);
                char *flown = frame_at(scene, times[t], NT_MOTION_FULL), *fixed = fixed_view(&pose, (NtModelDraw)(mode % 4), orthographic, .9);
                if (strcmp(flown, fixed)) fprintf(stderr, "flight %d, draw %d, %.1f s\n", (int)f, mode, (double)times[t] / 1e6);
                CHECK(!strcmp(flown, fixed));
                ++compared;
                full += drawn(flown) > 20;
                /* Before its start the flight waits at its origin. */
                if (t == 1) CHECK(!strcmp(last, flown));
                changes += last && strcmp(last, flown);
                free(last);
                free(fixed);
                last = flown;
            }
            CHECK(changes >= 2);
            free(last);
            nt_scene_destroy(scene);
        }
    CHECK(full * 3 > compared * 2);
    printf("poses: %d frames of %d flights equal a fixed camera at the backdrop's pose, %d of them with the place in view\n", compared, (int)FLIGHTS, full);
}

/* The flight takes the place of the orbit's values, and without its field the view is the orbit's again. */
static void takes_the_orbits_place(void)
{
    static char fields[4096];
    static const char orbit[] = "\"azimuth\":0.4,\"elevation\":0.5,\"distance\":30,\"turnPerSecond\":0.7,\"frameUs\":40000";
    snprintf(fields, sizeof fields, "\"flight\":%s,\"fieldOfView\":0.9", flights[0]);
    NtScene *alone = scene_with(fields);
    snprintf(fields, sizeof fields, "\"flight\":%s,\"fieldOfView\":0.9,%s", flights[0], orbit);
    NtScene *both = scene_with(fields), *never = scene_with(orbit), *once = scene_with(orbit);
    char *a = frame_at(alone, 1700000, NT_MOTION_FULL), *b = frame_at(both, 1700000, NT_MOTION_FULL);
    CHECK(drawn(a) > 20 && !strcmp(a, b));
    free(a); free(b);
    a = frame_at(never, 1000000, NT_MOTION_FULL);
    b = frame_at(once, 1000000, NT_MOTION_FULL);
    CHECK(drawn(a) > 20 && !strcmp(a, b));
    free(b);
    snprintf(fields, sizeof fields, "\"flight\":%s,%s", flights[1], orbit);
    OK(view(once, fields));
    b = frame_at(once, 1000000, NT_MOTION_FULL);
    CHECK(strcmp(a, b));
    free(a); free(b);
    OK(view(once, "\"flight\":null"));
    for (NtTimeUs t = 1000000; t < 4000000; t += 700000) {
        a = frame_at(never, t, NT_MOTION_FULL);
        b = frame_at(once, t, NT_MOTION_FULL);
        CHECK(!strcmp(a, b));
        free(a); free(b);
    }
    nt_scene_destroy(alone); nt_scene_destroy(both); nt_scene_destroy(never); nt_scene_destroy(once);
    puts("orbit: a flight replaces its values, and it is back when the flight goes");
}

static void refused(NtScene *scene, const char *fields, const char *says)
{
    char *before = frame_at(scene, 1000000, NT_MOTION_FULL);
    CHECK(view(scene, fields) != NT_RESULT_OK);
    if (!strstr(nt_scene_error(scene), says)) fprintf(stderr, "got: %s\n", nt_scene_error(scene));
    CHECK(strstr(nt_scene_error(scene), says));
    /* And the view it was stays. */
    char *after = frame_at(scene, 1000000, NT_MOTION_FULL);
    CHECK(!strcmp(before, after));
    free(before); free(after);
}

static void refusals(void)
{
    static char fields[4096];
    snprintf(fields, sizeof fields, "\"flight\":%s", flights[3]);
    NtScene *scene = scene_with(fields);
    snprintf(fields, sizeof fields, "\"flight\":%s,\"customCamera\":true,\"camera\":{\"position\":[0,3,9],\"target\":[0,0,0]},"
             "\"projection\":{\"halfWidth\":1,\"halfHeight\":1,\"near\":0.1,\"far\":90}", flights[0]);
    refused(scene, fields, "flight: A model view flies a flight or holds its custom camera, not both: set customCamera to false, or flight to null");
    refused(scene, "\"flight\":{\"kind\":\"steps\",\"repeat\":true,\"steps\":[{\"kind\":\"turn\",\"durationUs\":0,\"degrees\":90}]}",
            "A repeating flight needs steps that last some time");
    refused(scene, "\"flight\":{\"kind\":\"steps\",\"quadrature\":3,\"steps\":[{\"kind\":\"cruise\",\"durationUs\":1000000,\"speed\":1}]}", "quadrature");
    refused(scene, "\"flight\":{\"kind\":\"steps\",\"pitchMin\":10,\"pitchMax\":-10,\"steps\":[{\"kind\":\"cruise\",\"durationUs\":1000000,\"speed\":1}]}", "pitchMin");
    refused(scene, "\"flight\":{\"kind\":\"cruise\",\"cruiseSpeed\":5,\"lookPitchMin\":10,\"lookPitchMax\":-10}", "lookPitchMin");
    refused(scene, "\"flight\":{\"kind\":\"orbit\",\"orbit\":{\"periodSeconds\":10}}", "no valid pose");
    refused(scene, "\"flight\":{\"kind\":\"glide\"}", "kind");
    /* Either of the two alone is taken: the message says how. */
    OK(view(scene, "\"flight\":null,\"customCamera\":true,\"camera\":{\"position\":[0,3,9],\"target\":[0,0,0]},"
                   "\"projection\":{\"halfWidth\":1,\"halfHeight\":1,\"near\":0.1,\"far\":90}"));
    refused(scene, "\"flight\":{\"kind\":\"cruise\",\"cruiseSpeed\":5}", "not both");
    OK(view(scene, "\"flight\":{\"kind\":\"cruise\",\"cruiseSpeed\":5},\"customCamera\":false"));
    nt_scene_destroy(scene);
    puts("refusals: a custom camera with a flight, and the plans a backdrop refuses");
}

static void reduced_motion(void)
{
    static char fields[4096];
    snprintf(fields, sizeof fields, "\"flight\":%s", flights[3]);
    NtScene *scene = scene_with(fields), *other = scene_with(fields);
    free(frame_at(scene, 2000000, NT_MOTION_FULL));
    char *moving = frame_at(other, 2100000, NT_MOTION_FULL);
    char *held = frame_at(scene, 2100000, NT_MOTION_REDUCED), *later = frame_at(scene, 5000000, NT_MOTION_REDUCED);
    CHECK(drawn(moving) > 20 && !strcmp(moving, held) && !strcmp(held, later));
    CHECK(!nt_tree_next_update(nt_scene_tree(scene)).scheduled);
    /* The held time outlives a change of the view's fields, and the flight stays where it was. */
    OK(view(scene, "\"frameUs\":20000"));
    free(later);
    later = frame_at(scene, 5000000, NT_MOTION_REDUCED);
    CHECK(!strcmp(held, later));
    free(moving); free(held); free(later);
    nt_scene_destroy(scene); nt_scene_destroy(other);

    /* The policy changes between two updates of the view while something else repaints the tree: the flight stands
     * where it is at that moment, not at its start. */
    char *frames[2];
    for (int k = 0; k < 2; ++k) {
        scene = new_scene();
        run(scene, mesh);
        run(scene, "{\"op\":\"panel\",\"id\":\"p\"}");
        static char command[4096];
        snprintf(command, sizeof command, "{\"op\":\"model-view\",\"id\":\"v\",\"parent\":\"p\",\"mesh\":\"m\",\"frameUs\":1000000,\"flight\":%s}", flights[3]);
        run(scene, command);
        free(frame_at(scene, 2000000, NT_MOTION_FULL));
        run(scene, "{\"op\":\"panel\",\"id\":\"p\",\"fill\":\"#102030\"}");
        frames[k] = frame_at(scene, 2010000, k ? NT_MOTION_REDUCED : NT_MOTION_FULL);
        nt_scene_destroy(scene);
    }
    CHECK(drawn(frames[0]) > 20 && !strcmp(frames[0], frames[1]));
    free(frames[0]); free(frames[1]);
    puts("reduced motion: the flight holds where it was when the motion stopped");
}

static void cadence(void)
{
    static char fields[4096];
    snprintf(fields, sizeof fields, "\"flight\":%s,\"frameUs\":50000", flights[0]);
    NtScene *scene = scene_with(fields);
    free(frame_at(scene, 1000000, NT_MOTION_FULL));
    NtDeadline next = nt_tree_next_update(nt_scene_tree(scene));
    CHECK(next.scheduled && next.at == 1050000);
    snprintf(fields, sizeof fields, "\"flight\":%s,\"frameUs\":0", flights[1]);
    OK(view(scene, fields));
    free(frame_at(scene, 2000000, NT_MOTION_FULL));
    next = nt_tree_next_update(nt_scene_tree(scene));
    CHECK(next.scheduled && next.at == 2033000);
    /* The script lasts three seconds: past them the last pose stays, and the view asks for nothing more. */
    char *last = frame_at(scene, 3000001, NT_MOTION_FULL);
    char *rest = frame_at(scene, 3100000, NT_MOTION_FULL);
    CHECK(!nt_tree_next_update(nt_scene_tree(scene)).scheduled);
    char *after = frame_at(scene, 60000000, NT_MOTION_FULL);
    CHECK(!strcmp(last, rest) && !strcmp(rest, after) && !nt_tree_next_update(nt_scene_tree(scene)).scheduled);
    free(last); free(rest); free(after);
    /* An orbit's turn still asks for its frames, and a still view for none. */
    OK(view(scene, "\"flight\":null,\"turnPerSecond\":0.5"));
    free(frame_at(scene, 61000000, NT_MOTION_FULL));
    next = nt_tree_next_update(nt_scene_tree(scene));
    CHECK(next.scheduled && next.at == 61033000);
    OK(view(scene, "\"azimuth\":0.5,\"turnPerSecond\":0"));
    free(frame_at(scene, 62000000, NT_MOTION_FULL));
    CHECK(!nt_tree_next_update(nt_scene_tree(scene)).scheduled);
    nt_scene_destroy(scene);
    puts("cadence: frameUs or 33 ms while it flies, nothing once the script has ended");
}

static void snapshots(void)
{
    static char fields[4096];
    snprintf(fields, sizeof fields, "\"flight\":%s,\"flightStartUs\":250000", flights[0]);
    NtScene *scene = scene_with(fields), *copy = new_scene();
    char *before = frame_at(scene, 1900000, NT_MOTION_FULL);
    NtJsonWriter *w;
    OK(nt_json_writer_create(NULL, 0, &w));
    OK(nt_scene_snapshot(scene, w));
    const NtByteView saved = nt_json_writer_view(w);
    CHECK(strstr((const char *)saved.data, "flightStartUs"));
    OK(nt_scene_restore(copy, saved));
    char *after = frame_at(copy, 1900000, NT_MOTION_FULL);
    CHECK(drawn(before) > 20 && !strcmp(before, after));
    free(before); free(after);
    before = frame_at(scene, 5300000, NT_MOTION_FULL);
    after = frame_at(copy, 5300000, NT_MOTION_FULL);
    CHECK(!strcmp(before, after));
    free(before); free(after);
    nt_json_writer_destroy(w);
    nt_scene_destroy(scene); nt_scene_destroy(copy);
    puts("snapshot: a restored flight goes on from where it was");
}

int main(void)
{
    poses();
    takes_the_orbits_place();
    refusals();
    reduced_motion();
    cadence();
    snapshots();
    return 0;
}
