/* Pose mode: a line script drives one camera body through the SDK rigs,
 * direct actions and flight plans, and prints the composed pose.
 * tools/parity/camera_parity.py writes the same scenario as original
 * engine commands, so both sides read one definition.
 *
 *   time US                       set the clock
 *   camera X Y Z YAW PITCH ROLL   place the body (manual control during flight)
 *   target X Y Z                  orbit target of the original camera
 *   rig KIND                      orbit head dolly crane chase spacecraft
 *   axis I ACTION INVERT SENS     map input axis I (0..2) to an action
 *   anchor X Y Z | anchor none
 *   crane PX PY PZ BX BY BZ
 *   head PX PY PZ PITCH YAW ROLL
 *   chase X Y Z                   attach to a target point
 *   input DX DY DZ [pan]
 *   turn YAW PITCH | move X Y Z | dolly UNITS | fit W H PAD X Y Z ...
 *   steps constant|eased, step KIND MS SPEED DEGREES BANK COORD, fly
 *   step orbit|escape|falling MS SPEED SWEEP BANK COORD TX TY TZ RADIUS PITCH
 *   cruise SPEED [YAW PITCH] | orbit stable|escape|falling TX TY TZ PERIOD RATE BANK
 *   look YAW PITCH ROLL
 *   path camera|node SPEED clamp|loop|reverse CLOSED X Y Z ...   travel from now
 *   chase-path                    chase the node travelling the path
 *   print | print-path
 *   screen COLS ROWS VIEW_COLS VIEW_ROWS   terminal and scene viewport in cells
 *   mesh AX AY AZ BX BY BZ CX CY CZ        a triangle the pointer can pick
 *   grab X Y | drag DX DY [pan] | release  a pointer gesture on cell (X, Y)
 */
#include "camera_sky.h"
#include "source/old_math.h"

#include <nocturne/layer_raster.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Scene {
    NtCameraPose body;
    NtVec3 target;
    bool original, configured, flying;
    NtCameraRig rig;
    NtVec3 follow;
    NtFlightPlan plan;
    NtFlightStep steps[64];
    const NtMath *flight_math;
    NtTimeUs start, now;
    NtSpatialPath *path;
    bool path_camera, follow_path;
    uint32_t screen_columns, screen_rows, view_columns, view_rows;
    NtVec3 mesh[64][3];
    size_t mesh_count;
    bool grabbing;
    NtVec3 grabbed;
    double path_speed;
    NtTimeUs path_start;
} Scene;

static NtVec3 path_position(const Scene *s)
{
    NtCameraPose pose = {.position = {0, 0, 0}, .yaw = 0, .pitch = 0, .roll = 0};
    nt_flight_path_pose(s->path, s->path_speed * ((s->now - s->path_start) / 1e6), NULL, NULL, &pose);
    return pose.position;
}

/* The original engine's per-mode axis gains: art, not SDK defaults. */
static void original_gains(NtCameraRig *rig)
{
    for (int i = 0; i < 3; ++i)
        rig->axes[i].sensitivity = rig->mode == NT_CAMERA_MODE_PAN ? (i == 0 ? .5 : i == 1 ? .6 : 2) : .65;
    rig->pan_scale = (NtVec3){-.5, .6, 2};
}

static NtCameraPose carrier(const Scene *s)
{
    if (s->path && s->path_camera) {
        NtCameraPose pose = s->body;
        pose.position = path_position(s);
        return pose;
    }
    if (!s->flying) return s->body;
    NtCameraPose pose;
    if (nt_flight_pose(&s->plan, s->now - s->start, s->flight_math, &pose) != NT_RESULT_OK) return s->body;
    return pose;
}

static void manual(Scene *s, const NtCameraPose *before, const NtCameraPose *after)
{
    if (s->flying) nt_flight_manual(&s->plan, before, after);
    s->body = *after;
}

static int vec(char **tok, NtVec3 *v)
{
    for (int i = 0; i < 3; ++i) if (!tok[i]) return 0;
    *v = (NtVec3){atof(tok[0]), atof(tok[1]), atof(tok[2])};
    return 1;
}

static int kind_named(const char *name, NtCameraRigKind *out)
{
    static const char *const names[] = {"orbit", "head", "dolly", "crane", "chase", "spacecraft"};
    for (int i = 0; i < 6; ++i) if (!strcmp(name, names[i])) { *out = (NtCameraRigKind)i; return 1; }
    return 0;
}

static int step_named(const char *name, NtFlightStepKind *out)
{
    static const char *const names[] = {"cruise", "turn", "climb", "dive", "roll", "orbit", "escape", "falling"};
    for (int i = 0; i < 8; ++i) if (!strcmp(name, names[i])) { *out = (NtFlightStepKind)(i > 5 ? 5 : i); return 1; }
    return 0;
}

static void start_flight(Scene *s, NtFlightPlanKind kind)
{
    const NtCameraPose origin = carrier(s);
    const NtFlightPlan previous = s->plan;
    s->plan = (NtFlightPlan){0};
    s->plan.kind = kind;
    s->plan.origin = origin;
    s->plan.look_pitch_min = -90;
    s->plan.look_pitch_max = 90;
    if (kind == NT_FLIGHT_PLAN_STEPS) {
        s->plan.steps = s->steps;
        s->plan.step_count = previous.step_count;
        s->plan.profile = previous.profile;
        if (previous.profile == NT_FLIGHT_EASED) {
            s->plan.easing = NT_SMOOTH;
            s->plan.pitch_min = -89;
            s->plan.pitch_max = 89;
        }
    }
    s->flight_math = kind == NT_FLIGHT_PLAN_STEPS && previous.profile == NT_FLIGHT_EASED ? &old_table_math : NULL;
    s->start = s->now;
    s->flying = true;
}


/* The original pointer pick: the scene drawn into a layer raster through the
 * workbench projection (table-sine basis, vertical focal over the scene
 * viewport), the nearest fragment depth over the pointer cell's eight
 * samples, else the depth of the orbit target. */
static double pick_depth(const Scene *s, const NtCameraPose *camera, double x, double y)
{
    NtVec3 r, u, f;
    nt_camera_pose_basis(camera, NULL, &r, &u, &f);
    const NtVec3 to = {s->target.x - camera->position.x, s->target.y - camera->position.y, s->target.z - camera->position.z};
    const double near = .15, fov = 65;
    double depth = to.x * f.x + to.y * f.y + to.z * f.z;
    if (depth < near) depth = sqrt(to.x * to.x + to.y * to.y + to.z * to.z);
    if (depth < near) depth = 40;
    NtLayerRaster *raster = NULL;
    const NtLayerRasterOptions options = {.cells = {s->screen_columns, s->screen_rows}, .sampling = NT_SAMPLE_BRAILLE};
    if (!s->mesh_count || nt_layer_raster_create(NULL, &options, &raster) != NT_RESULT_OK) return depth;
    NtVec3 tr, tu, tf;
    nt_camera_pose_basis(camera, &old_table_math, &tr, &tu, &tf);
    const NtLayerCamera view = {.position = camera->position, .right = tr, .up = tu, .forward = tf, .center = {s->view_columns, s->view_rows * 2.0},
                              .focal = s->view_rows * 2 * old_cos(fov * .5) / old_sin(fov * .5), .scale = 0, .near_plane = near, .far_plane = 500, .orthographic = false};
    for (size_t i = 0; i < s->mesh_count; ++i)
        nt_layer_raster_triangle(raster, &view, s->mesh[i], (NtLayerInk){.color = {255, 255, 255, 255}, .alpha = 1, .tag = {.owner = 2, .role = NT_LAYER_FILL, .priority = 0, .sampling = NT_SAMPLE_HALF_BLOCK}});
    double nearest = 1e300;
    for (int yy = 0; yy < 4; ++yy) for (int xx = 0; xx < 2; ++xx) {
        bool found = false;
        double d = 0;
        if (nt_layer_raster_nearest(raster, (NtCellPoint){(int32_t)x * 2 + xx, (int32_t)y * 4 + yy}, &found, &d, NULL) ==
                NT_RESULT_OK && found && d > 0 && d < nearest) nearest = d;
    }
    nt_layer_raster_destroy(raster);
    return nearest < 1e300 ? nearest : depth;
}

static int run_line(Scene *s, char **tok, int count, FILE *out)
{
    const char *op = tok[0];
    NtCameraPose before = carrier(s), body = before;
    if (!strcmp(op, "time") && count == 2) { s->now = strtoull(tok[1], NULL, 10); return 1; }
    if (!strcmp(op, "camera") && count == 7) {
        body.position = (NtVec3){atof(tok[1]), atof(tok[2]), atof(tok[3])};
        body.yaw = nt_camera_wrap_degrees(atof(tok[4]));
        body.pitch = atof(tok[5]);
        body.roll = nt_camera_wrap_degrees(atof(tok[6]));
        s->original = true;
        manual(s, &before, &body);
        return 1;
    }
    if (!strcmp(op, "target") && count == 4) return vec(tok + 1, &s->target);
    if (!strcmp(op, "rig") && count == 2) {
        NtCameraRigKind kind;
        NtCameraRig stock;
        if (!kind_named(tok[1], &kind) || nt_camera_rig_init(kind, &body, &stock) != NT_RESULT_OK) return 0;
        if (!s->configured) s->rig = stock;
        s->rig.kind = kind;
        s->rig.mode = stock.mode;
        s->rig.input_head = stock.input_head;
        memcpy(s->rig.axes, stock.axes, sizeof(stock.axes));
        original_gains(&s->rig);
        s->configured = true;
        if (kind == NT_CAMERA_RIG_CRANE) s->rig.crane_boom = (NtVec3){body.position.x - s->rig.crane_pivot.x,
            body.position.y - s->rig.crane_pivot.y, body.position.z - s->rig.crane_pivot.z};
        if (kind == NT_CAMERA_RIG_CHASE) nt_camera_rig_attach(&s->rig, s->follow, false, &body);
        manual(s, &before, &body);
        return 1;
    }
    if (!strcmp(op, "axis") && count == 5) {
        static const char *const actions[] = {"disabled", "orbit-x", "orbit-y", "orbit-z", "pan-x", "pan-y",
                                              "pan-z", "look-x", "look-y", "look-z"};
        const int i = atoi(tok[1]);
        if (i < 0 || i > 2) return 0;
        for (int a = 0; a < 10; ++a) if (!strcmp(tok[2], actions[a])) {
            s->rig.axes[i] = (NtCameraAxis){.action = (NtCameraAction)a, .disabled = false, .invert = atoi(tok[3]) != 0, .sensitivity = atof(tok[4])};
            return 1;
        }
        return 0;
    }
    if (!strcmp(op, "anchor") && count == 2) { s->rig.anchored = false; s->rig.anchor = (NtVec3){0, 0, 0}; return 1; }
    if (!strcmp(op, "anchor") && count == 4) { s->rig.anchored = true; return vec(tok + 1, &s->rig.anchor); }
    if (!strcmp(op, "crane") && count == 7) {
        NtVec3 pivot, boom;
        if (!vec(tok + 1, &pivot) || !vec(tok + 4, &boom)) return 0;
        if (nt_camera_rig_set_crane(&s->rig, pivot, boom, &body) != NT_RESULT_OK) return 0;
        manual(s, &before, &body);
        return 1;
    }
    if (!strcmp(op, "head") && count == 7) {
        if (!vec(tok + 1, &s->rig.head_position) || !vec(tok + 4, &s->rig.head_rotation)) return 0;
        manual(s, &before, &body);
        return 1;
    }
    if (!strcmp(op, "chase") && count == 4) {
        if (!vec(tok + 1, &s->follow)) return 0;
        if (s->rig.kind == NT_CAMERA_RIG_CHASE && nt_camera_rig_attach(&s->rig, s->follow, false, &body) != NT_RESULT_OK)
            return 0;
        manual(s, &before, &body);
        return 1;
    }
    if (!strcmp(op, "screen") && count == 5) {
        s->screen_columns = (uint32_t)atoi(tok[1]);
        s->screen_rows = (uint32_t)atoi(tok[2]);
        s->view_columns = (uint32_t)atoi(tok[3]);
        s->view_rows = (uint32_t)atoi(tok[4]);
        return 1;
    }
    if (!strcmp(op, "mesh") && count == 10 && s->mesh_count < 64) {
        for (int k = 0; k < 3; ++k) vec(tok + 1 + 3 * k, &s->mesh[s->mesh_count][k]);
        s->mesh_count++;
        return 1;
    }
    if (!strcmp(op, "grab") && count == 3) {
        /* The grab point: the pointer ray at the picked depth, through the
         * scene viewport with the original horizontal-in-rows focal. */
        NtCameraPose view = before;
        if (s->configured && nt_camera_rig_compose(&s->rig, &before, s->follow, NULL, &view) != NT_RESULT_OK) return 0;
        const double x = atof(tok[1]), y = atof(tok[2]), fov = 65;
        const double focal = s->view_rows * cos(fov * 3.14159265358979323846 / 360) / sin(fov * 3.14159265358979323846 / 360);
        const NtCameraPointer pointer = {.x = x, .y = y, .center_x = s->view_columns / 2.0, .center_y = s->view_rows / 2.0, .focal_x = focal, .focal_y = focal / 2, .orthographic = false};
        if (nt_camera_pointer_point(&view, &pointer, pick_depth(s, &view, x, y), NULL, &s->grabbed) != NT_RESULT_OK) return 0;
        if (s->rig.anchored) s->grabbed = s->rig.anchor;
        s->target = s->grabbed;
        s->grabbing = true;
        return 1;
    }
    if (!strcmp(op, "release") && count == 1) { s->grabbing = false; return 1; }
    if (!strcmp(op, "drag") && (count == 3 || count == 4)) {
        NtCameraRigInput input = {.delta = {atof(tok[1]), atof(tok[2]), 0}, .pan = count == 4, .pivot = s->grabbing ? s->grabbed : s->target, .locked = false};
        if (nt_camera_rig_input(&s->rig, &input, &body, NULL) != NT_RESULT_OK) return 0;
        if (!(s->rig.input_head && !input.pan)) manual(s, &before, &body);
        return 1;
    }
    if (!strcmp(op, "input") && (count == 4 || count == 5)) {
        NtCameraRigInput input = {.delta = {atof(tok[1]), atof(tok[2]), atof(tok[3])}, .pan = count == 5, .pivot = {0, 0, 0}, .locked = false};
        if (s->original) input.pivot = s->target;
        const bool head = s->rig.input_head && !input.pan;
        if (nt_camera_rig_input(&s->rig, &input, &body, NULL) != NT_RESULT_OK) return 0;
        if (!head) manual(s, &before, &body);
        return 1;
    }
    if (!strcmp(op, "turn") && count == 3) {
        NtCameraTurn turn = {.orbit = true, .target = s->target, .min_distance = .2, .pitch_min = -89, .pitch_max = 89};
        if (nt_camera_turn(&body, &turn, atof(tok[1]), atof(tok[2]), NULL) != NT_RESULT_OK) return 0;
        manual(s, &before, &body);
        return 1;
    }
    if (!strcmp(op, "move") && count == 4) {
        NtVec3 local;
        if (!vec(tok + 1, &local) || nt_camera_move(&body, local, &s->target, NULL) != NT_RESULT_OK) return 0;
        manual(s, &before, &body);
        return 1;
    }
    if (!strcmp(op, "dolly") && count == 2) {
        if (nt_camera_dolly(&body, s->target, atof(tok[1]), .25, 90000, NULL) != NT_RESULT_OK) return 0;
        manual(s, &before, &body);
        return 1;
    }
    if (!strcmp(op, "fit") && count >= 7 && (count - 4) % 3 == 0) {
        NtVec3 points[32];
        size_t n = 0;
        for (int i = 4; i + 2 < count && n < 32; i += 3) vec(tok + i, &points[n++]);
        NtCameraFit fit = {.points = points, .count = n, .fov_degrees = 0, .width = atof(tok[1]), .height = atof(tok[2]), .padding = atof(tok[3]), .min_distance = 8};
        fit.fov_degrees = 65;
        if (nt_camera_fit(&body, &fit, &s->target, NULL) != NT_RESULT_OK) return 0;
        manual(s, &before, &body);
        return 1;
    }
    if (!strcmp(op, "steps") && count == 2) {
        s->plan.step_count = 0;
        s->plan.profile = !strcmp(tok[1], "eased") ? NT_FLIGHT_EASED : NT_FLIGHT_CONSTANT_RATE;
        return 1;
    }
    if (!strcmp(op, "step") && (count == 7 || count == 12) && s->plan.step_count < 64) {
        NtFlightStep *m = &s->steps[s->plan.step_count];
        *m = (NtFlightStep){0};
        if (!step_named(tok[1], &m->kind)) return 0;
        m->duration_us = (NtTimeUs)(atof(tok[2]) * 1000 + .5);
        m->speed = atof(tok[3]);
        m->degrees = atof(tok[4]);
        m->bank = atof(tok[5]);
        m->coordinated = atoi(tok[6]) != 0;
        if (m->kind == NT_FLIGHT_ORBIT) {
            /* The original eased orbit: approach the radius over the first
             * fifth, aim over the first eighth; escape grows by 1.8 and a
             * fall shrinks by 0.8 of progress; bob is a fifth of pitch. */
            if (count != 12 || !vec(tok + 7, &m->target)) return 0;
            m->radius = atof(tok[10]);
            m->bob = atof(tok[11]) * .2;
            m->approach_rate = 5;
            m->aim_rate = 8;
            m->growth = !strcmp(tok[1], "escape") ? 1.8 : !strcmp(tok[1], "falling") ? -.8 : 0;
        }
        s->plan.step_count++;
        return 1;
    }
    if (!strcmp(op, "fly") && count == 1) { start_flight(s, NT_FLIGHT_PLAN_STEPS); return 1; }
    if (!strcmp(op, "cruise") && (count == 2 || count == 4)) {
        start_flight(s, NT_FLIGHT_PLAN_CRUISE);
        s->plan.cruise_speed = atof(tok[1]);
        if (count == 4) {
            s->plan.heading = true;
            s->plan.heading_yaw = atof(tok[2]);
            s->plan.heading_pitch = atof(tok[3]);
        }
        return 1;
    }
    if (!strcmp(op, "orbit") && count == 8) {
        start_flight(s, NT_FLIGHT_PLAN_ORBIT);
        NtFlightOrbit *o = &s->plan.orbit;
        o->law = !strcmp(tok[1], "escape") ? NT_FLIGHT_ORBIT_ESCAPE : !strcmp(tok[1], "falling") ?
                 NT_FLIGHT_ORBIT_FALLING : NT_FLIGHT_ORBIT_STABLE;
        vec(tok + 2, &o->target);
        o->period_seconds = atof(tok[5]);
        o->radial_rate = atof(tok[6]);
        o->bank = atof(tok[7]);
        o->min_radius = 2;
        return 1;
    }
    if (!strcmp(op, "look") && count == 4) {
        if (s->flying) {
            s->plan.look.x += atof(tok[1]);
            s->plan.look.y += atof(tok[2]);
            s->plan.look.z += atof(tok[3]);
        } else {
            s->body.yaw += atof(tok[1]);
            s->body.pitch = old_clamp(s->body.pitch + atof(tok[2]), -89.9, 89.9);
            s->body.roll += atof(tok[3]);
        }
        return 1;
    }
    if (!strcmp(op, "path") && count >= 11 && (count - 5) % 3 == 0) {
        NtVec3 points[64];
        size_t n = 0;
        for (int i = 5; i + 2 < count && n < 64; i += 3) vec(tok + i, &points[n++]);
        const NtRepeat boundary = !strcmp(tok[3], "loop") ? NT_LOOP : !strcmp(tok[3], "reverse") ? NT_PING_PONG : NT_ONCE;
        nt_spatial_path_destroy(s->path);
        s->path = NULL;
        if (nt_spatial_path_create(NULL, &(NtSpatialPathOptions){.points = points, .count = n, .closed = atoi(tok[4]) != 0, .boundary = boundary},
                                   &s->path) != NT_RESULT_OK) return 0;
        s->path_camera = !strcmp(tok[1], "camera");
        s->path_speed = atof(tok[2]);
        s->path_start = s->now;
        if (s->path_camera) s->flying = false;
        return 1;
    }
    if (!strcmp(op, "chase-path") && count == 1 && s->path) {
        s->follow_path = true;
        s->follow = path_position(s);
        if (s->rig.kind == NT_CAMERA_RIG_CHASE && nt_camera_rig_attach(&s->rig, s->follow, false, &body) != NT_RESULT_OK)
            return 0;
        manual(s, &before, &body);
        return 1;
    }
    if ((!strcmp(op, "print") || !strcmp(op, "print-path")) && count == 1) {
        if (s->follow_path) s->follow = path_position(s);
        if (!strcmp(op, "print-path")) before.position = path_position(s);
        NtCameraPose view = before;
        if (s->configured && nt_camera_rig_compose(&s->rig, &before, s->follow, NULL, &view) != NT_RESULT_OK)
            return 0;
        fprintf(out, "%llu %.9f %.9f %.9f %.9f %.9f %.9f %.9f %.9f %.9f %.9f %.9f %.9f\n",
                (unsigned long long)s->now, view.position.x, view.position.y, view.position.z, view.yaw,
                view.pitch, view.roll, before.position.x, before.position.y, before.position.z, before.yaw,
                before.pitch, before.roll);
        return 1;
    }
    return 0;
}

int camera_sky_poses(FILE *in, FILE *out)
{
    Scene s = {0};
    s.body = (NtCameraPose){.position = {0, 10, 48}, .yaw = 0, .pitch = -8, .roll = 0};
    char line[4096];
    int number = 0;
    while (fgets(line, sizeof line, in)) {
        ++number;
        char *tok[160];
        int count = 0;
        for (char *t = strtok(line, " \t\r\n"); t && count < 159; t = strtok(NULL, " \t\r\n")) tok[count++] = t;
        tok[count] = NULL;
        if (!count || tok[0][0] == '#') continue;
        if (!run_line(&s, tok, count, out)) {
            fprintf(stderr, "camera_sky: pose script line %d not understood\n", number);
            nt_spatial_path_destroy(s.path);
            return 0;
        }
    }
    nt_spatial_path_destroy(s.path);
    return 1;
}
