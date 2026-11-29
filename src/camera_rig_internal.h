#ifndef NOCTURNE_CAMERA_RIG_INTERNAL_H
#define NOCTURNE_CAMERA_RIG_INTERNAL_H

#include <nocturne/camera_rig.h>

#include "math_source_internal.h"

#define NT_CAMERA_PI 3.14159265358979323846

static inline NtVec3 v_add(NtVec3 a, NtVec3 b) { return (NtVec3){a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline NtVec3 v_sub(NtVec3 a, NtVec3 b) { return (NtVec3){a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline NtVec3 v_scale(NtVec3 a, double s) { return (NtVec3){a.x * s, a.y * s, a.z * s}; }
static inline double v_dot(NtVec3 a, NtVec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline NtVec3 v_cross(NtVec3 a, NtVec3 b)
{
    return (NtVec3){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

double nt_camera_sin(const NtMath *m, double degrees);
double nt_camera_cos(const NtMath *m, double degrees);
double nt_camera_atan2(const NtMath *m, double y, double x);
double nt_camera_sqrt(const NtMath *m, double value);
double nt_camera_rsin(const NtMath *m, double radians);
double nt_camera_rcos(const NtMath *m, double radians);
bool nt_camera_finite_vec(NtVec3 v);
bool nt_camera_pose_valid(const NtCameraPose *pose);
void nt_camera_basis(const NtCameraPose *c, const NtMath *m, NtVec3 *r, NtVec3 *u, NtVec3 *f);
void nt_camera_orient(NtCameraPose *c, NtVec3 right, NtVec3 forward, const NtMath *m);

#endif
