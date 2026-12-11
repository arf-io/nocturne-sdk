#include "camera_rig_internal.h"

#include <math.h>
#include <string.h>
#include "nt_math.h"

double nt_camera_sin(const NtMath *m, double degrees)
{
    double v;
    if (m && m->sine) return m->sine(m->user, nt_math_in(m, degrees, NT_ANGLE_DEGREES));
    if (m && nt_math_source_sin(m, degrees, NT_ANGLE_DEGREES, &v)) return v;
    return nt_sin(degrees * NT_CAMERA_PI / 180);
}
double nt_camera_cos(const NtMath *m, double degrees)
{
    double v;
    if (m && m->cosine) return m->cosine(m->user, nt_math_in(m, degrees, NT_ANGLE_DEGREES));
    if (m && nt_math_source_cos(m, degrees, NT_ANGLE_DEGREES, &v)) return v;
    return nt_cos(degrees * NT_CAMERA_PI / 180);
}
double nt_camera_atan2(const NtMath *m, double y, double x)
{
    double v;
    if (m && m->arc_tangent) return nt_math_out(m, m->arc_tangent(m->user, y, x), NT_ANGLE_DEGREES);
    if (m && nt_math_source_atan2(m, y, x, NT_ANGLE_DEGREES, &v)) return v;
    return nt_atan2(y, x) * 180 / NT_CAMERA_PI;
}
double nt_camera_sqrt(const NtMath *m, double value)
{
    return m && m->square_root ? m->square_root(m->user, value) : sqrt(value);
}
double nt_camera_rsin(const NtMath *m, double radians)
{
    double v;
    if (m && m->sine) return m->sine(m->user, nt_math_in(m, radians, NT_ANGLE_RADIANS));
    if (m && nt_math_source_sin(m, radians, NT_ANGLE_RADIANS, &v)) return v;
    return nt_sin(radians);
}
double nt_camera_rcos(const NtMath *m, double radians)
{
    double v;
    if (m && m->cosine) return m->cosine(m->user, nt_math_in(m, radians, NT_ANGLE_RADIANS));
    if (m && nt_math_source_cos(m, radians, NT_ANGLE_RADIANS, &v)) return v;
    return nt_cos(radians);
}

double nt_camera_wrap_degrees(double degrees)
{
    return degrees - 360 * floor((degrees + 180) / 360);
}

bool nt_camera_finite_vec(NtVec3 v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

bool nt_camera_pose_valid(const NtCameraPose *p)
{
    return p && nt_camera_finite_vec(p->position) && isfinite(p->yaw) && isfinite(p->pitch) &&
           isfinite(p->roll);
}

void nt_camera_basis(const NtCameraPose *c, const NtMath *m, NtVec3 *r, NtVec3 *u, NtVec3 *f)
{
    const double cy = nt_camera_cos(m, c->yaw), sy = nt_camera_sin(m, c->yaw);
    const double cp = nt_camera_cos(m, c->pitch), sp = nt_camera_sin(m, c->pitch);
    const double cr = nt_camera_cos(m, c->roll), sr = nt_camera_sin(m, c->roll);
    const NtVec3 a = {cy, 0, sy}, b = {-sy * sp, cp, cy * sp};
    *f = (NtVec3){sy * cp, sp, -cy * cp};
    *r = v_add(v_scale(a, cr), v_scale(b, sr));
    *u = v_add(v_scale(b, cr), v_scale(a, -sr));
}

NtResult nt_camera_pose_basis(const NtCameraPose *pose, const NtMath *math,
                              NtVec3 *right, NtVec3 *up, NtVec3 *forward)
{
    if (!nt_camera_pose_valid(pose) || !right || !up || !forward) return NT_RESULT_INVALID_ARGUMENT;
    nt_camera_basis(pose, math, right, up, forward);
    return NT_RESULT_OK;
}

NtResult nt_camera_pose_to_spatial(const NtCameraPose *pose, const NtMath *math,
                                   NtSpatialCamera *out)
{
    if (!nt_camera_pose_valid(pose) || !out) return NT_RESULT_INVALID_ARGUMENT;
    NtVec3 r, u, f;
    nt_camera_basis(pose, math, &r, &u, &f);
    *out = (NtSpatialCamera){.position = pose->position, .right = r, .up = u, .backward = v_scale(f, -1), .tolerance = 0};
    return NT_RESULT_OK;
}

void nt_camera_orient(NtCameraPose *c, NtVec3 right, NtVec3 forward, const NtMath *m)
{
    const double horizontal = nt_hypot(forward.x, forward.z);
    double yaw = c->yaw;
    if (horizontal > 1e-12) yaw = nt_camera_atan2(m, forward.x, -forward.z);   /* vertical to 1e-12: yaw is undefined, keep it */
    c->yaw = nt_camera_wrap_degrees(yaw);
    c->pitch = nt_camera_atan2(m, forward.y, horizontal);
    const double sy = nt_camera_sin(m, c->yaw), cy = nt_camera_cos(m, c->yaw);
    const double sp = nt_camera_sin(m, c->pitch), cp = nt_camera_cos(m, c->pitch);
    const NtVec3 a = {cy, 0, sy}, b = {-sy * sp, cp, cy * sp};
    c->roll = nt_camera_wrap_degrees(nt_camera_atan2(m, v_dot(right, b), v_dot(right, a)));
}

NtResult nt_camera_pose_orient(NtCameraPose *pose, NtVec3 right, NtVec3 forward, const NtMath *math)
{
    if (!nt_camera_pose_valid(pose) || !nt_camera_finite_vec(right) || !nt_camera_finite_vec(forward) ||
        (!forward.x && !forward.y && !forward.z))
        return NT_RESULT_INVALID_ARGUMENT;
    nt_camera_orient(pose, right, forward, math);
    return NT_RESULT_OK;
}

static NtVec3 rotated(NtVec3 v, NtVec3 axis, double degrees, const NtMath *m)
{
    const double c = nt_camera_cos(m, degrees), s = nt_camera_sin(m, degrees);
    return v_add(v_add(v_scale(v, c), v_scale(v_cross(axis, v), s)), v_scale(axis, v_dot(axis, v) * (1 - c)));
}

static NtVec3 rotated_xyz(NtVec3 v, NtVec3 d, const NtMath *m)
{
    v = rotated(v, (NtVec3){1, 0, 0}, d.x, m);
    v = rotated(v, (NtVec3){0, 1, 0}, d.y, m);
    return rotated(v, (NtVec3){0, 0, 1}, d.z, m);
}

static void rotate_about(NtCameraPose *c, NtVec3 pivot, NtVec3 degrees, bool position, bool rotation,
                         const NtMath *m)
{
    NtVec3 r, u, f;
    nt_camera_basis(c, m, &r, &u, &f);
    if (position) c->position = v_add(pivot, rotated_xyz(v_sub(c->position, pivot), degrees, m));
    if (rotation) nt_camera_orient(c, rotated_xyz(r, degrees, m), rotated_xyz(f, degrees, m), m);
}

static void look(NtCameraPose *c, int axis, double degrees, const NtMath *m)
{
    NtVec3 r, u, f;
    nt_camera_basis(c, m, &r, &u, &f);
    const NtVec3 a = axis == 0 ? r : axis == 1 ? u : v_scale(f, -1);
    nt_camera_orient(c, rotated(r, a, degrees, m), rotated(f, a, degrees, m), m);
}

static NtVec3 local(const NtCameraPose *c, NtVec3 v, const NtMath *m)
{
    NtVec3 r, u, f;
    nt_camera_basis(c, m, &r, &u, &f);
    return v_add(v_add(v_scale(r, v.x), v_scale(u, v.y)), v_scale(f, v.z));
}

/* ---- Rigs ---------------------------------------------------------- */

static bool kind_valid(NtCameraRigKind k) { return k >= NT_CAMERA_RIG_ORBIT && k <= NT_CAMERA_RIG_SPACECRAFT; }
static bool mode_valid(NtCameraRigMode m) { return m >= NT_CAMERA_MODE_ORBIT && m <= NT_CAMERA_MODE_FLY; }

NtResult nt_camera_rig_axes(NtCameraRigMode mode, NtCameraAxis out[3])
{
    if (!out || !mode_valid(mode)) return NT_RESULT_INVALID_ARGUMENT;
    static const NtCameraAction actions[3][3] = {
        {NT_CAMERA_ACTION_ORBIT_Y, NT_CAMERA_ACTION_ORBIT_X, NT_CAMERA_ACTION_PAN_Z},
        {NT_CAMERA_ACTION_PAN_X, NT_CAMERA_ACTION_PAN_Y, NT_CAMERA_ACTION_PAN_Z},
        {NT_CAMERA_ACTION_LOOK_Y, NT_CAMERA_ACTION_LOOK_X, NT_CAMERA_ACTION_LOOK_Z}};
    for (int i = 0; i < 3; ++i)
        out[i] = (NtCameraAxis){.action = actions[mode][i], .disabled = false, .invert = mode == NT_CAMERA_MODE_PAN ? i == 0 : i < 2, .sensitivity = 1};
    return NT_RESULT_OK;
}

NtResult nt_camera_rig_init(NtCameraRigKind kind, const NtCameraPose *body, NtCameraRig *out)
{
    if (!kind_valid(kind) || !nt_camera_pose_valid(body) || !out) return NT_RESULT_INVALID_ARGUMENT;
    NtCameraRig rig = {0};
    rig.kind = kind;
    rig.mode = kind == NT_CAMERA_RIG_HEAD || kind == NT_CAMERA_RIG_SPACECRAFT ? NT_CAMERA_MODE_FLY :
               kind == NT_CAMERA_RIG_DOLLY || kind == NT_CAMERA_RIG_CHASE ? NT_CAMERA_MODE_PAN :
               NT_CAMERA_MODE_ORBIT;
    rig.input_head = kind == NT_CAMERA_RIG_SPACECRAFT;
    nt_camera_rig_axes(rig.mode, rig.axes);
    rig.crane_boom = body->position;
    rig.chase_offset = body->position;
    *out = rig;
    return NT_RESULT_OK;
}

static bool limits_valid(const NtCameraLimits *l)
{
    return (!l->pitch || (isfinite(l->pitch_min) && isfinite(l->pitch_max) && l->pitch_min <= l->pitch_max)) &&
           (!l->distance || (isfinite(l->distance_min) && isfinite(l->distance_max) &&
                             l->distance_min >= 0 && l->distance_min <= l->distance_max));
}

static bool rig_valid(const NtCameraRig *k)
{
    if (!k || !kind_valid(k->kind) || !mode_valid(k->mode) || !limits_valid(&k->limits)) return false;
    for (int i = 0; i < 3; ++i)
        if (k->axes[i].action < NT_CAMERA_ACTION_NONE || k->axes[i].action > NT_CAMERA_ACTION_LOOK_Z ||
            !isfinite(k->axes[i].sensitivity)) return false;
    const NtVec3 v[] = {k->pan_scale, k->head_position, k->head_rotation, k->crane_pivot, k->crane_boom,
                        k->chase_offset, k->chase_reference, k->anchor};
    for (size_t i = 0; i < sizeof(v) / sizeof(v[0]); ++i) if (!nt_camera_finite_vec(v[i])) return false;
    return true;
}

static void apply_limits(const NtCameraRig *k, NtCameraPose *body, NtVec3 pivot, bool head)
{
    if (k->limits.pitch) body->pitch = fmin(fmax(body->pitch, k->limits.pitch_min), k->limits.pitch_max);
    if (!head && k->limits.distance && (k->kind == NT_CAMERA_RIG_ORBIT || k->kind == NT_CAMERA_RIG_CRANE)) {
        const NtVec3 d = v_sub(body->position, pivot);
        const double length = sqrt(v_dot(d, d));
        const double clamped = fmin(fmax(length, k->limits.distance_min), k->limits.distance_max);
        if (length > 0 && clamped != length) body->position = v_add(pivot, v_scale(d, clamped / length));
    }
}

NtResult nt_camera_rig_input(NtCameraRig *rig, const NtCameraRigInput *input, NtCameraPose *body,
                             const NtMath *math)
{
    if (!rig_valid(rig) || !input || !nt_camera_finite_vec(input->delta) ||
        !nt_camera_finite_vec(input->pivot) || !nt_camera_pose_valid(body))
        return NT_RESULT_INVALID_ARGUMENT;
    NtCameraRig k = *rig;
    NtCameraPose c = *body;
    const double inputs[] = {input->delta.x, input->delta.y, input->delta.z};
    NtVec3 pivot = k.anchored ? k.anchor : input->pivot;
    if (k.kind == NT_CAMERA_RIG_CRANE) pivot = k.crane_pivot;
    else if (k.kind == NT_CAMERA_RIG_CHASE) pivot = k.chase_reference;
    const bool head = k.input_head && !input->pan, owned = input->locked;
    if (head) {
        c.yaw = k.head_rotation.y;
        c.pitch = k.head_rotation.x;
        c.roll = k.head_rotation.z;
        c.position = k.head_position;
    }
    if (input->pan) {
        if (k.kind != NT_CAMERA_RIG_HEAD && !owned) {
            const NtVec3 s = k.pan_scale.x || k.pan_scale.y || k.pan_scale.z ? k.pan_scale : (NtVec3){-1, 1, 1};
            const NtVec3 d = local(&c, (NtVec3){inputs[0] * s.x, inputs[1] * s.y, inputs[2] * s.z}, math);
            c.position = v_add(c.position, d);
            if (k.kind == NT_CAMERA_RIG_CRANE) k.crane_pivot = v_add(k.crane_pivot, d);
        }
    } else for (int i = 0; i < 3; ++i) {
        const NtCameraAxis *a = &k.axes[i];
        if (a->disabled || a->action == NT_CAMERA_ACTION_NONE || !inputs[i] || !a->sensitivity) continue;
        const double n = inputs[i] * a->sensitivity * (a->invert ? -1 : 1);
        const int axis = ((int)a->action - 1) % 3;
        const NtVec3 v = {axis == 0 ? n : 0, axis == 1 ? n : 0, axis == 2 ? n : 0};
        if (a->action <= NT_CAMERA_ACTION_ORBIT_Z) {
            if (head || k.kind == NT_CAMERA_RIG_HEAD) look(&c, axis, n, math);
            else rotate_about(&c, pivot, v, !owned, k.kind != NT_CAMERA_RIG_CRANE, math);
        } else if (a->action <= NT_CAMERA_ACTION_PAN_Z) {
            if ((k.kind == NT_CAMERA_RIG_HEAD || owned) && !head) continue;
            c.position = v_add(c.position, local(&c, v, math));
            if (k.kind == NT_CAMERA_RIG_CRANE && !head) k.crane_pivot = v_add(k.crane_pivot, local(&c, v, math));
        } else look(&c, axis, n, math);
    }
    if (k.kind == NT_CAMERA_RIG_CRANE) pivot = k.crane_pivot;
    apply_limits(&k, &c, pivot, head);
    if (!nt_camera_pose_valid(&c)) return NT_RESULT_OUT_OF_RANGE;
    if (head) {
        k.head_position = c.position;
        k.head_rotation = (NtVec3){c.pitch, c.yaw, c.roll};
        *rig = k;
        return NT_RESULT_OK;
    }
    if (k.kind == NT_CAMERA_RIG_CRANE && !owned) k.crane_boom = v_sub(c.position, k.crane_pivot);
    if (k.kind == NT_CAMERA_RIG_CHASE && !owned) k.chase_offset = v_sub(c.position, k.chase_reference);
    *rig = k;
    *body = c;
    return NT_RESULT_OK;
}

NtResult nt_camera_rig_set_crane(NtCameraRig *rig, NtVec3 pivot, NtVec3 boom, NtCameraPose *body)
{
    if (!rig_valid(rig) || !nt_camera_finite_vec(pivot) || !nt_camera_finite_vec(boom) ||
        !nt_camera_pose_valid(body)) return NT_RESULT_INVALID_ARGUMENT;
    rig->crane_pivot = pivot;
    rig->crane_boom = boom;
    if (rig->kind == NT_CAMERA_RIG_CRANE) body->position = v_add(pivot, boom);
    return NT_RESULT_OK;
}

NtResult nt_camera_rig_attach(NtCameraRig *rig, NtVec3 target, bool keep_offset, NtCameraPose *body)
{
    if (!rig_valid(rig) || !nt_camera_finite_vec(target) || !nt_camera_pose_valid(body))
        return NT_RESULT_INVALID_ARGUMENT;
    if (!keep_offset) rig->chase_offset = v_sub(body->position, target);
    rig->chase_reference = target;
    body->position = v_add(target, rig->chase_offset);
    return NT_RESULT_OK;
}

NtResult nt_camera_rig_compose(const NtCameraRig *rig, const NtCameraPose *body, NtVec3 target,
                               const NtMath *math, NtCameraPose *out)
{
    if (!rig_valid(rig) || !nt_camera_pose_valid(body) || !nt_camera_finite_vec(target) || !out)
        return NT_RESULT_INVALID_ARGUMENT;
    NtCameraPose c = *body;
    if (rig->kind == NT_CAMERA_RIG_CHASE) {
        c.position = v_add(c.position, v_sub(target, rig->chase_reference));
        if (!rig->chase_free_aim) {
            const NtVec3 d = v_sub(target, c.position);
            const double h = nt_hypot(d.x, d.z);
            if (h > 1e-12 || fabs(d.y) > 1e-12) {
                c.yaw = nt_camera_atan2(math, d.x, -d.z);
                c.pitch = nt_camera_atan2(math, d.y, h);
            }
        }
    }
    NtVec3 r, u, f, hr, hu, hf;
    nt_camera_basis(&c, math, &r, &u, &f);
    c.position = v_add(c.position, local(&c, rig->head_position, math));
    NtCameraPose head = c;
    head.yaw = rig->head_rotation.y;
    head.pitch = rig->head_rotation.x;
    head.roll = rig->head_rotation.z;
    nt_camera_basis(&head, math, &hr, &hu, &hf);
    const NtVec3 right = v_add(v_add(v_scale(r, hr.x), v_scale(u, hr.y)), v_scale(f, -hr.z));
    const NtVec3 forward = v_add(v_add(v_scale(r, hf.x), v_scale(u, hf.y)), v_scale(f, -hf.z));
    nt_camera_orient(&c, right, forward, math);
    if (rig->post_process) {
        const NtResult result = rig->post_process(rig->post_process_user, rig, &c);
        if (result != NT_RESULT_OK) return NT_RESULT_CALLBACK_FAILED;
    }
    if (!nt_camera_pose_valid(&c)) return NT_RESULT_OUT_OF_RANGE;
    *out = c;
    return NT_RESULT_OK;
}

/* ---- Direct actions -------------------------------------------------- */

NtResult nt_camera_turn(NtCameraPose *pose, const NtCameraTurn *turn, double yaw, double pitch,
                        const NtMath *math)
{
    if (!nt_camera_pose_valid(pose) || !turn || !isfinite(yaw) || !isfinite(pitch) ||
        !nt_camera_finite_vec(turn->target) || !isfinite(turn->min_distance) ||
        !isfinite(turn->pitch_min) || !isfinite(turn->pitch_max) || turn->pitch_min > turn->pitch_max)
        return NT_RESULT_INVALID_ARGUMENT;
    NtCameraPose c = *pose;
    const NtVec3 d = v_sub(c.position, turn->target);
    double distance = nt_camera_sqrt(math, v_dot(d, d));
    if (distance < turn->min_distance) distance = turn->min_distance;
    c.yaw = nt_camera_wrap_degrees(c.yaw + yaw);
    c.pitch += pitch;
    if (turn->pitch_min < turn->pitch_max) c.pitch = fmin(fmax(c.pitch, turn->pitch_min), turn->pitch_max);
    c.roll = nt_camera_wrap_degrees(c.roll);
    if (turn->orbit) {
        NtVec3 r, u, f;
        nt_camera_basis(&c, math, &r, &u, &f);
        c.position = v_sub(turn->target, v_scale(f, distance));
    }
    if (!nt_camera_pose_valid(&c)) return NT_RESULT_OUT_OF_RANGE;
    *pose = c;
    return NT_RESULT_OK;
}

NtResult nt_camera_move(NtCameraPose *pose, NtVec3 local_move, NtVec3 *target, const NtMath *math)
{
    if (!nt_camera_pose_valid(pose) || !nt_camera_finite_vec(local_move) ||
        (target && !nt_camera_finite_vec(*target))) return NT_RESULT_INVALID_ARGUMENT;
    const NtVec3 next = v_add(pose->position, local(pose, local_move, math));
    if (!nt_camera_finite_vec(next)) return NT_RESULT_OUT_OF_RANGE;
    if (target) *target = v_add(*target, v_sub(next, pose->position));
    pose->position = next;
    return NT_RESULT_OK;
}

NtResult nt_camera_dolly(NtCameraPose *pose, NtVec3 target, double units, double min_distance,
                         double max_distance, const NtMath *math)
{
    if (!nt_camera_pose_valid(pose) || !nt_camera_finite_vec(target) || !isfinite(units) ||
        !isfinite(min_distance) || !isfinite(max_distance) || min_distance < 0 || min_distance > max_distance)
        return NT_RESULT_INVALID_ARGUMENT;
    NtVec3 r, u, f;
    nt_camera_basis(pose, math, &r, &u, &f);
    const NtVec3 d = v_sub(pose->position, target);
    const double distance = fmin(fmax(nt_camera_sqrt(math, v_dot(d, d)) - units, min_distance), max_distance);
    const NtVec3 next = v_sub(target, v_scale(f, distance));
    if (!nt_camera_finite_vec(next)) return NT_RESULT_OUT_OF_RANGE;
    pose->position = next;
    return NT_RESULT_OK;
}

NtResult nt_camera_fit(NtCameraPose *pose, const NtCameraFit *fit, NtVec3 *target, const NtMath *math)
{
    if (!nt_camera_pose_valid(pose) || !fit || !fit->points || !fit->count || !target ||
        !(fit->fov_degrees > 0 && fit->fov_degrees < 180) || !(fit->width > 0) || !(fit->height > 0) ||
        !(fit->padding > 0) || !isfinite(fit->width) || !isfinite(fit->height) || !isfinite(fit->padding) ||
        !isfinite(fit->min_distance)) return NT_RESULT_INVALID_ARGUMENT;
    NtVec3 lo = fit->points[0], hi = fit->points[0];
    for (size_t i = 0; i < fit->count; ++i) {
        const NtVec3 p = fit->points[i];
        if (!nt_camera_finite_vec(p)) return NT_RESULT_INVALID_ARGUMENT;
        lo = (NtVec3){fmin(lo.x, p.x), fmin(lo.y, p.y), fmin(lo.z, p.z)};
        hi = (NtVec3){fmax(hi.x, p.x), fmax(hi.y, p.y), fmax(hi.z, p.z)};
    }
    const NtVec3 center = v_scale(v_add(lo, hi), .5);
    NtVec3 right, up, forward;
    nt_camera_basis(pose, math, &right, &up, &forward);
    const double half = fit->fov_degrees / 2;
    const double horizontal = nt_camera_sin(math, half) / nt_camera_cos(math, half);
    const double vertical = horizontal * fit->height * 2 / fit->width;
    double distance = fit->min_distance;
    for (size_t i = 0; i < fit->count; ++i) {
        const NtVec3 d = v_sub(fit->points[i], center);
        const double z = v_dot(d, forward), x = fabs(v_dot(d, right)) * fit->padding / horizontal - z,
                     y = fabs(v_dot(d, up)) * fit->padding / vertical - z;
        if (x > distance) distance = x;
        if (y > distance) distance = y;
        if (1 - z > distance) distance = 1 - z;
    }
    const NtVec3 next = v_sub(center, v_scale(forward, distance));
    if (!nt_camera_finite_vec(next)) return NT_RESULT_OUT_OF_RANGE;
    pose->position = next;
    *target = center;
    return NT_RESULT_OK;
}

NtResult nt_camera_pointer_point(const NtCameraPose *pose, const NtCameraPointer *p, double depth,
                                 const NtMath *math, NtVec3 *out)
{
    if (!nt_camera_pose_valid(pose) || !p || !out || !isfinite(depth) || !isfinite(p->x) || !isfinite(p->y) ||
        !isfinite(p->center_x) || !isfinite(p->center_y) || !isfinite(p->focal_x) || !isfinite(p->focal_y) ||
        !p->focal_x || !p->focal_y) return NT_RESULT_INVALID_ARGUMENT;
    NtVec3 r, u, f;
    nt_camera_basis(pose, math, &r, &u, &f);
    const NtVec3 offset = v_add(v_scale(r, (p->x - p->center_x) / p->focal_x), v_scale(u, -(p->y - p->center_y) / p->focal_y));
    const NtVec3 point = p->orthographic ? v_add(pose->position, v_add(offset, v_scale(f, depth))) :
                                           v_add(pose->position, v_scale(v_add(f, offset), depth));
    if (!nt_camera_finite_vec(point)) return NT_RESULT_OUT_OF_RANGE;
    *out = point;
    return NT_RESULT_OK;
}

/* ---- Damping --------------------------------------------------------- */

NtResult nt_camera_pose_damp(const NtCameraPose *current, const NtCameraPose *target, double rate,
                             double seconds, NtCameraPose *out)
{
    if (!nt_camera_pose_valid(current) || !nt_camera_pose_valid(target) || !out || !isfinite(rate) ||
        rate < 0 || !isfinite(seconds) || seconds < 0) return NT_RESULT_INVALID_ARGUMENT;
    const double keep = nt_exp(-rate * seconds), move = 1 - keep;
    NtCameraPose c = *current;
    c.position = v_add(current->position, v_scale(v_sub(target->position, current->position), move));
    c.yaw = nt_camera_wrap_degrees(current->yaw + nt_camera_wrap_degrees(target->yaw - current->yaw) * move);
    c.pitch = current->pitch + (target->pitch - current->pitch) * move;
    c.roll = nt_camera_wrap_degrees(current->roll + nt_camera_wrap_degrees(target->roll - current->roll) * move);
    *out = c;
    return NT_RESULT_OK;
}

NtResult nt_camera_inertia_step(NtCameraInertia *inertia, double seconds, NtVec3 *delta)
{
    if (!inertia || !delta || !nt_camera_finite_vec(inertia->velocity) || !isfinite(inertia->friction) ||
        inertia->friction < 0 || !isfinite(seconds) || seconds < 0) return NT_RESULT_INVALID_ARGUMENT;
    if (!inertia->friction) {
        *delta = v_scale(inertia->velocity, seconds);
        return NT_RESULT_OK;
    }
    const double keep = nt_exp(-inertia->friction * seconds);
    *delta = v_scale(inertia->velocity, (1 - keep) / inertia->friction);
    inertia->velocity = v_scale(inertia->velocity, keep);
    return NT_RESULT_OK;
}
