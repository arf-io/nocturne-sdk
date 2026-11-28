#include "camera_rig_internal.h"

#include <math.h>
#include "nt_math.h"

static bool step_valid(const NtFlightStep *m, NtFlightProfile profile)
{
    return m->kind >= NT_FLIGHT_CRUISE && m->kind <= NT_FLIGHT_ORBIT && m->duration_us &&
           (m->kind != NT_FLIGHT_ORBIT || profile == NT_FLIGHT_EASED) && isfinite(m->speed) &&
           isfinite(m->degrees) && isfinite(m->bank) && nt_camera_finite_vec(m->target) &&
           isfinite(m->radius) && isfinite(m->approach_rate) && isfinite(m->aim_rate) &&
           isfinite(m->growth) && isfinite(m->bob);
}

static bool plan_valid(const NtFlightPlan *p)
{
    if (!p || p->kind < NT_FLIGHT_PLAN_STEPS || p->kind > NT_FLIGHT_PLAN_ORBIT ||
        !nt_camera_pose_valid(&p->origin) || !nt_camera_finite_vec(p->look) ||
        !nt_camera_finite_vec(p->target_offset) || !isfinite(p->look_pitch_min) ||
        !isfinite(p->look_pitch_max) || p->look_pitch_min > p->look_pitch_max)
        return false;
    if (p->kind == NT_FLIGHT_PLAN_STEPS) {
        if (!p->steps || !p->step_count || (p->profile != NT_FLIGHT_CONSTANT_RATE && p->profile != NT_FLIGHT_EASED) ||
            p->easing < NT_LINEAR || p->easing > NT_STEP_END || (p->quadrature & 1) ||
            !isfinite(p->pitch_min) || !isfinite(p->pitch_max) || p->pitch_min > p->pitch_max) return false;
        for (size_t i = 0; i < p->step_count; ++i) if (!step_valid(&p->steps[i], p->profile)) return false;
        return true;
    }
    if (p->kind == NT_FLIGHT_PLAN_CRUISE)
        return isfinite(p->cruise_speed) && isfinite(p->heading_yaw) && isfinite(p->heading_pitch);
    const NtFlightOrbit *o = &p->orbit;
    return o->law >= NT_FLIGHT_ORBIT_STABLE && o->law <= NT_FLIGHT_ORBIT_FALLING &&
           nt_camera_finite_vec(o->target) && isfinite(o->period_seconds) && o->period_seconds > 0 &&
           isfinite(o->radial_rate) && isfinite(o->min_radius) && isfinite(o->bank) &&
           isfinite(o->bank_seconds) && o->bank_seconds >= 0;
}

static NtCameraPose wrapped(NtCameraPose c)
{
    c.yaw = nt_camera_wrap_degrees(c.yaw);
    c.roll = nt_camera_wrap_degrees(c.roll);
    return c;
}

/* Exact integrals of sin and cos of a + k t over [0, t], radians. */
static double int_sin(const NtMath *m, double a, double k, double t)
{
    return fabs(k) < 1e-10 ? nt_camera_rsin(m, a) * t : (nt_camera_rcos(m, a) - nt_camera_rcos(m, a + k * t)) / k;
}
static double int_cos(const NtMath *m, double a, double k, double t)
{
    return fabs(k) < 1e-10 ? nt_camera_rcos(m, a) * t : (nt_camera_rsin(m, a + k * t) - nt_camera_rsin(m, a)) / k;
}

static NtCameraPose constant_rate(NtCameraPose c, const NtFlightStep *m, double seconds, const NtMath *math)
{
    const double duration = m->duration_us / 1e6, t = fmin(fmax(seconds, 0), duration), u = t / duration;
    const double d = m->degrees, rad = NT_CAMERA_PI / 180, y = c.yaw * rad, p = c.pitch * rad;
    const double ky = (m->kind == NT_FLIGHT_TURN ? d : 0) * rad / duration;
    const double kp = (m->kind == NT_FLIGHT_CLIMB ? fabs(d) : m->kind == NT_FLIGHT_DIVE ? -fabs(d) : 0) * rad / duration;
    c.position.x += .5 * (int_sin(math, y + p, ky + kp, t) + int_sin(math, y - p, ky - kp, t)) * m->speed;
    c.position.z -= .5 * (int_cos(math, y + p, ky + kp, t) + int_cos(math, y - p, ky - kp, t)) * m->speed;
    c.position.y += int_sin(math, p, kp, t) * m->speed;
    c.yaw += ky * t / rad;
    c.pitch += kp * t / rad;
    c.roll += m->kind == NT_FLIGHT_ROLL ? d * u :
              m->kind == NT_FLIGHT_TURN && m->coordinated ?
                  (d > 0 ? 1 : d < 0 ? -1 : 0) * m->bank * nt_camera_rsin(math, NT_CAMERA_PI * u) : 0;
    return c;
}

static double ease(NtEasing easing, double progress)
{
    double out = 0;
    nt_ease(easing, fmin(fmax(progress, 0), 1), &out);
    return out;
}

static double clamp_pitch(const NtFlightPlan *p, double pitch)
{
    return p->pitch_min < p->pitch_max ? fmin(fmax(pitch, p->pitch_min), p->pitch_max) : pitch;
}

static NtCameraPose eased(const NtFlightPlan *plan, NtCameraPose from, const NtFlightStep *m, double t,
                          const NtMath *math)
{
    NtCameraPose result = from;
    const double total = m->duration_us / 1e6, u = fmin(fmax(t / total, 0), 1);
    const NtEasing e = plan->easing;
    if (m->kind == NT_FLIGHT_ORBIT) {
        const NtVec3 target = v_add(m->target, plan->target_offset);
        const NtVec3 d = v_sub(from.position, target);
        double radial = nt_camera_sqrt(math, d.x * d.x + d.z * d.z);
        if (radial < .01) radial = m->radius;
        const double start = nt_camera_atan2(math, d.x, d.z), rotation = m->degrees ? m->degrees : 360;
        double r = radial + (m->radius - radial) * ease(e, u * (m->approach_rate ? m->approach_rate : 1));
        if (m->growth) r *= 1 + u * m->growth;
        const double a = start + rotation * u;
        result.position = v_add(target, (NtVec3){nt_camera_sin(math, a) * r,
                                                 d.y + nt_camera_sin(math, u * 180) * m->bob,
                                                 nt_camera_cos(math, a) * r});
        const NtVec3 f = v_sub(target, result.position);
        double diff = nt_camera_atan2(math, f.x, -f.z) - from.yaw;
        while (diff > 180) diff -= 360;
        while (diff < -180) diff += 360;
        result.yaw = from.yaw + diff * ease(e, u * (m->aim_rate ? m->aim_rate : 1));
        result.pitch = clamp_pitch(plan, nt_camera_atan2(math, f.y, nt_camera_sqrt(math, f.x * f.x + f.z * f.z)));
        result.roll = from.roll + nt_camera_sin(math, u * 180) * m->bank;
        return result;
    }
    const double yaw_delta = m->kind == NT_FLIGHT_TURN ? m->degrees : 0;
    const double pitch_delta = m->kind == NT_FLIGHT_CLIMB ? fabs(m->degrees) :
                               m->kind == NT_FLIGHT_DIVE ? -fabs(m->degrees) : 0;
    NtVec3 distance = {0, 0, 0};
    const unsigned n = plan->quadrature ? plan->quadrature : 32;
    for (unsigned i = 0; i <= n; ++i) {
        const double v = u * i / n;
        NtCameraPose a = from;
        a.yaw += yaw_delta * ease(e, v);
        a.pitch = clamp_pitch(plan, a.pitch + pitch_delta * ease(e, v));
        NtVec3 r, up, f;
        nt_camera_basis(&a, math, &r, &up, &f);
        const double w = (i == 0 || i == n) ? 1 : (i & 1) ? 4 : 2;
        distance = v_add(distance, v_scale(f, w));
    }
    distance = v_scale(distance, total * u * m->speed / (3 * n));
    result.position = v_add(from.position, distance);
    result.yaw = from.yaw + yaw_delta * ease(e, u);
    result.pitch = clamp_pitch(plan, from.pitch + pitch_delta * ease(e, u));
    result.roll = from.roll + (m->kind == NT_FLIGHT_ROLL ? m->degrees * ease(e, u) :
                               m->coordinated ? m->bank * nt_camera_sin(math, u * 180) : 0);
    return result;
}

static NtCameraPose plan_pose(const NtFlightPlan *p, NtTimeUs elapsed_us, const NtMath *math)
{
    NtCameraPose c = p->origin;
    if (p->kind == NT_FLIGHT_PLAN_STEPS && p->profile == NT_FLIGHT_CONSTANT_RATE) {
        double t = elapsed_us / 1e6;
        for (size_t i = 0; i < p->step_count; ++i) {
            const NtFlightStep *m = &p->steps[i];
            c = constant_rate(c, m, t, math);
            if (t <= m->duration_us / 1e6) break;
            t -= m->duration_us / 1e6;
        }
        return wrapped(c);
    }
    if (p->kind == NT_FLIGHT_PLAN_STEPS) {
        NtTimeUs elapsed = elapsed_us;
        for (size_t i = 0; i < p->step_count; ++i) {
            const NtFlightStep *m = &p->steps[i];
            const NtTimeUs dt = elapsed < m->duration_us ? elapsed : m->duration_us;
            c = eased(p, c, m, dt / 1e6, math);
            if (elapsed <= m->duration_us) break;
            elapsed -= m->duration_us;
        }
        return c;
    }
    const double t = elapsed_us / 1e6;
    if (p->kind == NT_FLIGHT_PLAN_CRUISE) {
        NtCameraPose travel = c;
        if (p->heading) {
            travel.yaw = p->heading_yaw;
            travel.pitch = p->heading_pitch;
        }
        NtVec3 r, u, f;
        nt_camera_basis(&travel, math, &r, &u, &f);
        c.position = v_add(c.position, v_scale(f, p->cruise_speed * t));
        return wrapped(c);
    }
    const NtFlightOrbit *o = &p->orbit;
    const NtVec3 d0 = v_sub(c.position, o->target);
    const double radius = nt_camera_sqrt(math, v_dot(d0, d0));
    const NtVec3 radial = v_scale(d0, 1 / radius);
    NtVec3 tangent = {radial.z, 0, -radial.x};
    double n = nt_camera_sqrt(math, v_dot(tangent, tangent));
    if (n < .01) {
        tangent = (NtVec3){1, 0, 0};
        n = 1;
    }
    tangent = v_scale(tangent, 1 / n);
    const double q = t * 2 * NT_CAMERA_PI / o->period_seconds;
    double r = radius;
    if (o->law == NT_FLIGHT_ORBIT_ESCAPE) r = radius + o->radial_rate * t;
    else if (o->law == NT_FLIGHT_ORBIT_FALLING) r = fmax(radius * nt_exp(-o->radial_rate * t / radius), o->min_radius);
    c.position = v_add(o->target, v_scale(v_add(v_scale(radial, nt_camera_rcos(math, q)),
                                                 v_scale(tangent, nt_camera_rsin(math, q))), r));
    c.position.y = o->target.y + r * radial.y * nt_camera_rcos(math, q);
    const NtVec3 d = v_sub(o->target, c.position);
    c.yaw = nt_camera_atan2(math, d.x, -d.z);
    c.pitch = nt_camera_atan2(math, d.y, nt_hypot(d.x, d.z));
    const double ramp = fmin(fmax(t / (o->bank_seconds ? o->bank_seconds : 1), 0), 1);
    c.roll += (o->bank - c.roll) * nt_camera_rsin(math, ramp * NT_CAMERA_PI / 2);
    return wrapped(c);
}

NtResult nt_flight_pose(const NtFlightPlan *plan, NtTimeUs elapsed_us, const NtMath *math,
                        NtCameraPose *out)
{
    if (!plan_valid(plan) || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (plan->kind == NT_FLIGHT_PLAN_ORBIT) {
        const NtVec3 d = v_sub(plan->origin.position, plan->orbit.target);
        if (!(nt_camera_sqrt(math, v_dot(d, d)) > 0)) return NT_RESULT_INVALID_ARGUMENT;
    }
    NtCameraPose c = plan_pose(plan, elapsed_us, math);
    c.yaw += plan->look.x;
    c.pitch += plan->look.y;
    if (plan->look_pitch_min < plan->look_pitch_max)
        c.pitch = fmin(fmax(c.pitch, plan->look_pitch_min), plan->look_pitch_max);
    c.roll += plan->look.z;
    if (!nt_camera_pose_valid(&c)) return NT_RESULT_OUT_OF_RANGE;
    *out = c;
    return NT_RESULT_OK;
}

NtResult nt_flight_duration(const NtFlightPlan *plan, NtTimeUs *out)
{
    if (!plan_valid(plan) || !out) return NT_RESULT_INVALID_ARGUMENT;
    NtTimeUs total = 0;
    if (plan->kind == NT_FLIGHT_PLAN_STEPS)
        for (size_t i = 0; i < plan->step_count; ++i) {
            if (total > UINT64_MAX - plan->steps[i].duration_us) return NT_RESULT_OUT_OF_RANGE;
            total += plan->steps[i].duration_us;
        }
    *out = total;
    return NT_RESULT_OK;
}

NtResult nt_flight_manual(NtFlightPlan *plan, const NtCameraPose *before, const NtCameraPose *after)
{
    if (!plan_valid(plan) || !nt_camera_pose_valid(before) || !nt_camera_pose_valid(after))
        return NT_RESULT_INVALID_ARGUMENT;
    const NtVec3 delta = v_sub(after->position, before->position);
    plan->origin.position = v_add(plan->origin.position, delta);
    if (plan->kind == NT_FLIGHT_PLAN_ORBIT) plan->orbit.target = v_add(plan->orbit.target, delta);
    plan->target_offset = v_add(plan->target_offset, delta);
    plan->look = v_add(plan->look, (NtVec3){after->yaw - before->yaw, after->pitch - before->pitch,
                                            after->roll - before->roll});
    return NT_RESULT_OK;
}

NtResult nt_flight_path_pose(const NtSpatialPath *path, double distance, const NtFlightPathOptions *options,
                             const NtMath *math, NtCameraPose *pose)
{
    if (!path || !isfinite(distance) || !nt_camera_pose_valid(pose) ||
        (options && (!isfinite(options->look_ahead) || !isfinite(options->bank_gain) ||
                     !isfinite(options->max_bank) || options->max_bank < 0)))
        return NT_RESULT_INVALID_ARGUMENT;
    NtSpatialPathSample sample;
    NtResult result = nt_spatial_path_sample(path, distance, &sample);
    if (result != NT_RESULT_OK) return result;
    NtCameraPose c = *pose;
    c.position = sample.position;
    if (options && options->orient) {
        const NtVec3 t = sample.tangent;
        c.yaw = nt_camera_wrap_degrees(nt_camera_atan2(math, t.x, -t.z));
        c.pitch = nt_camera_atan2(math, t.y, nt_hypot(t.x, t.z));
        c.roll = 0;
        if (options->look_ahead && options->bank_gain) {
            NtSpatialPathSample ahead;
            result = nt_spatial_path_sample(path, distance + options->look_ahead, &ahead);
            if (result != NT_RESULT_OK) return result;
            const double turn = nt_camera_wrap_degrees(nt_camera_atan2(math, ahead.tangent.x, -ahead.tangent.z) - c.yaw);
            c.roll = fmin(fmax(turn * options->bank_gain, -options->max_bank), options->max_bank);
        }
    }
    if (!nt_camera_pose_valid(&c)) return NT_RESULT_OUT_OF_RANGE;
    *pose = c;
    return NT_RESULT_OK;
}
