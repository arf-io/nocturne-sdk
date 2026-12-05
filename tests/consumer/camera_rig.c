#include <nocturne/camera_rig.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "camera rig line %d: %s\n", __LINE__, #condition); return 1; \
} } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static bool near(double a, double b, double tolerance) { return fabs(a - b) <= tolerance; }
static bool near_vec(NtVec3 a, NtVec3 b, double t) { return near(a.x, b.x, t) && near(a.y, b.y, t) && near(a.z, b.z, t); }
static double dot(NtVec3 a, NtVec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static NtVec3 sub(NtVec3 a, NtVec3 b) { return (NtVec3){a.x - b.x, a.y - b.y, a.z - b.z}; }
static double length(NtVec3 a) { return sqrt(dot(a, a)); }
static bool same_pose(NtCameraPose a, NtCameraPose b, double t)
{
    return near_vec(a.position, b.position, t) && near(a.yaw, b.yaw, t) && near(a.pitch, b.pitch, t) &&
           near(a.roll, b.roll, t);
}

static int calls;
static const double radians_per_degree = 0.01745329251994329577;
static double counted_sine(void *user, double degrees) { (void)user; ++calls; return sin(degrees * radians_per_degree); }
static double counted_cosine(void *user, double degrees) { (void)user; ++calls; return cos(degrees * radians_per_degree); }

static int basis_and_orientation(void)
{
    NtVec3 r, u, f;
    OK(nt_camera_pose_basis(&(NtCameraPose){0}, NULL, &r, &u, &f));
    CHECK(near_vec(r, (NtVec3){1, 0, 0}, 1e-15) && near_vec(u, (NtVec3){0, 1, 0}, 1e-15) &&
          near_vec(f, (NtVec3){0, 0, -1}, 1e-15));
    const NtCameraPose poses[] = {{.position = {1, 2, 3}, .yaw = 30, .pitch = 20, .roll = 10}, {.position = {0, 0, 0}, .yaw = -170, .pitch = -60, .roll = 175}, {.position = {5, 0, 0}, .yaw = 90, .pitch = 0, .roll = -45}};
    for (size_t i = 0; i < 3; ++i) {
        OK(nt_camera_pose_basis(&poses[i], NULL, &r, &u, &f));
        CHECK(near(dot(r, u), 0, 1e-14) && near(dot(r, f), 0, 1e-14) && near(dot(u, f), 0, 1e-14));
        CHECK(near(length(r), 1, 1e-14) && near(length(u), 1, 1e-14) && near(length(f), 1, 1e-14));
        NtCameraPose back = poses[i];
        back.yaw = back.pitch = back.roll = 0;
        OK(nt_camera_pose_orient(&back, r, f, NULL));
        CHECK(same_pose(back, poses[i], 1e-11));
    }
    NtSpatialCamera spatial;
    OK(nt_camera_pose_to_spatial(&poses[0], NULL, &spatial));
    OK(nt_camera_pose_basis(&poses[0], NULL, &r, &u, &f));
    CHECK(near_vec(spatial.backward, (NtVec3){-f.x, -f.y, -f.z}, 0));
    calls = 0;
    const NtMath math = {.sine = counted_sine, .cosine = counted_cosine, .arc_tangent = NULL, .square_root = NULL, .user = NULL};
    OK(nt_camera_pose_basis(&poses[0], &math, &r, &u, &f));
    CHECK(calls == 6);
    CHECK(near(nt_camera_wrap_degrees(190), -170, 1e-12) && nt_camera_wrap_degrees(-180) == -180);
    return 0;
}

static NtResult shake(void *user, const NtCameraRig *rig, NtCameraPose *pose)
{
    (void)rig;
    if (!user) return NT_RESULT_INVALID_ARGUMENT;
    pose->roll += *(const double *)user;
    return NT_RESULT_OK;
}

static int rigs(void)
{
    /* Zero record: an orbit rig with no axes mapped is inert but valid. */
    NtCameraRig zero = {0};
    NtCameraPose body = {.position = {0, 0, 10}, .yaw = 0, .pitch = 0, .roll = 0};
    OK(nt_camera_rig_input(&zero, &(NtCameraRigInput){.delta = {5, 5, 5}, .pan = false, .pivot = {0, 0, 0}, .locked = false}, &body, NULL));
    CHECK(same_pose(body, (NtCameraPose){.position = {0, 0, 10}, .yaw = 0, .pitch = 0, .roll = 0}, 0));

    /* Orbit keeps its distance to the pivot and keeps looking at it. */
    NtCameraRig orbit;
    OK(nt_camera_rig_init(NT_CAMERA_RIG_ORBIT, &body, &orbit));
    CHECK(orbit.mode == NT_CAMERA_MODE_ORBIT && orbit.axes[0].action == NT_CAMERA_ACTION_ORBIT_Y &&
          orbit.axes[0].invert && orbit.axes[2].action == NT_CAMERA_ACTION_PAN_Z);
    OK(nt_camera_rig_input(&orbit, &(NtCameraRigInput){.delta = {30, 20, 0}, .pan = false, .pivot = {0, 0, 0}, .locked = false}, &body, NULL));
    CHECK(near(length(body.position), 10, 1e-12));
    NtVec3 r, u, f;
    OK(nt_camera_pose_basis(&body, NULL, &r, &u, &f));
    CHECK(near_vec(f, (NtVec3){-body.position.x / 10, -body.position.y / 10, -body.position.z / 10}, 1e-12));

    /* An anchor replaces the input pivot. */
    NtCameraPose anchored_body = {.position = {0, 0, 10}, .yaw = 0, .pitch = 0, .roll = 0};
    NtCameraRig anchored = orbit;
    anchored.anchored = true;
    anchored.anchor = (NtVec3){0, 0, 5};
    OK(nt_camera_rig_input(&anchored, &(NtCameraRigInput){.delta = {-90, 0, 0}, .pan = false, .pivot = {0, 0, 0}, .locked = false}, &anchored_body, NULL));
    CHECK(near_vec(anchored_body.position, (NtVec3){5, 0, 5}, 1e-12));

    /* Limits clamp pitch and distance. */
    NtCameraPose limited = {.position = {0, 0, 10}, .yaw = 0, .pitch = 0, .roll = 0};
    NtCameraRig clamp = orbit;
    clamp.limits = (NtCameraLimits){.pitch = true, .distance = true, .pitch_min = -10, .pitch_max = 10, .distance_min = 2, .distance_max = 6};
    OK(nt_camera_rig_input(&clamp, &(NtCameraRigInput){.delta = {0, 40, 0}, .pan = false, .pivot = {0, 0, 0}, .locked = false}, &limited, NULL));
    CHECK(near(limited.pitch, -10, 1e-12) && near(length(limited.position), 6, 1e-12));

    /* A crane swings its boom but keeps the orientation. */
    NtCameraPose crane_body = {.position = {0, 5, 20}, .yaw = 10, .pitch = -5, .roll = 0};
    NtCameraRig crane;
    OK(nt_camera_rig_init(NT_CAMERA_RIG_CRANE, &crane_body, &crane));
    OK(nt_camera_rig_set_crane(&crane, (NtVec3){0, 0, 0}, (NtVec3){0, 5, 20}, &crane_body));
    OK(nt_camera_rig_input(&crane, &(NtCameraRigInput){.delta = {12, 0, 0}, .pan = false, .pivot = {99, 99, 99}, .locked = false}, &crane_body, NULL));
    CHECK(near(crane_body.yaw, 10, 1e-9) && near(crane_body.pitch, -5, 1e-9));
    CHECK(near(length(crane_body.position), length((NtVec3){0, 5, 20}), 1e-12));
    CHECK(near_vec(crane.crane_boom, crane_body.position, 1e-12));
    const NtVec3 swung = crane_body.position;
    OK(nt_camera_rig_input(&crane, &(NtCameraRigInput){.delta = {2, 0, 0}, .pan = true, .pivot = {0, 0, 0}, .locked = false}, &crane_body, NULL));
    CHECK(near_vec(sub(crane_body.position, swung), crane.crane_pivot, 1e-12) && length(crane.crane_pivot) > 1);

    /* A head rig only looks: pan input and pan actions do not translate it. */
    NtCameraPose head_body = {.position = {1, 2, 3}, .yaw = 0, .pitch = 0, .roll = 0};
    NtCameraRig head;
    OK(nt_camera_rig_init(NT_CAMERA_RIG_HEAD, &head_body, &head));
    OK(nt_camera_rig_input(&head, &(NtCameraRigInput){.delta = {10, 10, 0}, .pan = true, .pivot = {0, 0, 0}, .locked = false}, &head_body, NULL));
    OK(nt_camera_rig_input(&head, &(NtCameraRigInput){.delta = {-20, 5, 0}, .pan = false, .pivot = {0, 0, 0}, .locked = false}, &head_body, NULL));
    CHECK(near_vec(head_body.position, (NtVec3){1, 2, 3}, 0) && near(head_body.yaw, -20, 1e-9) &&
          near(head_body.pitch, -5, 1e-9));

    /* A spacecraft steers its head; the body pose is untouched until compose. */
    NtCameraPose craft = {.position = {0, 0, 0}, .yaw = 45, .pitch = 0, .roll = 0};
    NtCameraRig spacecraft;
    OK(nt_camera_rig_init(NT_CAMERA_RIG_SPACECRAFT, &craft, &spacecraft));
    CHECK(spacecraft.input_head && spacecraft.mode == NT_CAMERA_MODE_FLY);
    OK(nt_camera_rig_input(&spacecraft, &(NtCameraRigInput){.delta = {-30, 0, 0}, .pan = false, .pivot = {0, 0, 0}, .locked = false}, &craft, NULL));
    CHECK(near(craft.yaw, 45, 0) && near(spacecraft.head_rotation.y, -30, 1e-9));
    NtCameraPose view;
    OK(nt_camera_rig_compose(&spacecraft, &craft, (NtVec3){0, 0, 0}, NULL, &view));
    CHECK(near(view.yaw, 15, 1e-9) && near(view.pitch, 0, 1e-9));

    /* A chase rig carries its offset with the target and aims at it. */
    NtCameraPose chase_body = {.position = {0, 4, 12}, .yaw = 0, .pitch = 0, .roll = 0};
    NtCameraRig chase;
    OK(nt_camera_rig_init(NT_CAMERA_RIG_CHASE, &chase_body, &chase));
    OK(nt_camera_rig_attach(&chase, (NtVec3){0, 0, 0}, false, &chase_body));
    CHECK(near_vec(chase.chase_offset, (NtVec3){0, 4, 12}, 0));
    OK(nt_camera_rig_compose(&chase, &chase_body, (NtVec3){10, 0, 0}, NULL, &view));
    CHECK(near_vec(view.position, (NtVec3){10, 4, 12}, 1e-12));
    OK(nt_camera_pose_basis(&view, NULL, &r, &u, &f));
    const NtVec3 aim = sub((NtVec3){10, 0, 0}, view.position);
    CHECK(near_vec(f, (NtVec3){aim.x / length(aim), aim.y / length(aim), aim.z / length(aim)}, 1e-12));

    /* Post-processing runs last; a failing callback leaves the output alone. */
    double extra = 7;
    chase.post_process = shake;
    chase.post_process_user = &extra;
    NtCameraPose shaken;
    OK(nt_camera_rig_compose(&chase, &chase_body, (NtVec3){10, 0, 0}, NULL, &shaken));
    CHECK(near(shaken.roll, view.roll + 7, 1e-12));
    chase.post_process_user = NULL;
    const NtCameraPose kept = shaken;
    CHECK(nt_camera_rig_compose(&chase, &chase_body, (NtVec3){10, 0, 0}, NULL, &shaken) == NT_RESULT_CALLBACK_FAILED);
    CHECK(memcmp(&kept, &shaken, sizeof(kept)) == 0);

    /* Invalid records are rejected without touching the pose. */
    NtCameraRig bad = orbit;
    bad.axes[1].sensitivity = NAN;
    const NtCameraPose before = body;
    CHECK(nt_camera_rig_input(&bad, &(NtCameraRigInput){.delta = {1, 1, 1}, .pan = false, .pivot = {0, 0, 0}, .locked = false}, &body, NULL) ==
          NT_RESULT_INVALID_ARGUMENT);
    CHECK(memcmp(&before, &body, sizeof(body)) == 0);
    CHECK(nt_camera_rig_init((NtCameraRigKind)9, &body, &bad) == NT_RESULT_INVALID_ARGUMENT);
    return 0;
}

static int actions(void)
{
    NtCameraPose pose = {.position = {0, 0, 10}, .yaw = 0, .pitch = 0, .roll = 0};
    OK(nt_camera_turn(&pose, &(NtCameraTurn){.orbit = true, .target = {0, 0, 0}, .min_distance = .2, .pitch_min = -89, .pitch_max = 89}, 90, 100, NULL));
    CHECK(near(pose.pitch, 89, 0) && near(length(pose.position), 10, 1e-12));
    NtVec3 target = {0, 0, 0};
    pose = (NtCameraPose){.position = {0, 0, 10}, .yaw = 0, .pitch = 0, .roll = 0};
    OK(nt_camera_move(&pose, (NtVec3){1, 2, 3}, &target, NULL));
    CHECK(near_vec(pose.position, (NtVec3){1, 2, 7}, 1e-12) && near_vec(target, (NtVec3){1, 2, -3}, 1e-12));
    pose = (NtCameraPose){.position = {0, 0, 10}, .yaw = 0, .pitch = 0, .roll = 0};
    OK(nt_camera_dolly(&pose, (NtVec3){0, 0, 0}, 9.9, .25, 100, NULL));
    CHECK(near(pose.position.z, .25, 1e-12));
    const NtVec3 points[] = {{-4, -1, 0}, {4, 1, 0}};
    pose = (NtCameraPose){.position = {0, 0, 0}, .yaw = 0, .pitch = 0, .roll = 0};
    OK(nt_camera_fit(&pose, &(NtCameraFit){.points = points, .count = 2, .fov_degrees = 90, .width = 80, .height = 40, .padding = 1, .min_distance = 1}, &target, NULL));
    CHECK(near_vec(target, (NtVec3){0, 0, 0}, 0) && near(pose.position.z, 4, 1e-12));
    CHECK(nt_camera_fit(&pose, &(NtCameraFit){.points = points, .count = 0, .fov_degrees = 90, .width = 80, .height = 40, .padding = 1, .min_distance = 1}, &target, NULL) == NT_RESULT_INVALID_ARGUMENT);
    /* The pointer ray: the center at depth 10 is 10 units ahead; an offset
     * pointer lands on the plane at that forward depth. */
    pose = (NtCameraPose){.position = {1, 2, 3}, .yaw = 0, .pitch = 0, .roll = 0};
    NtVec3 point;
    OK(nt_camera_pointer_point(&pose, &(NtCameraPointer){.x = 40, .y = 12, .center_x = 40, .center_y = 12, .focal_x = 20, .focal_y = 10, .orthographic = false}, 10, NULL, &point));
    CHECK(near_vec(point, (NtVec3){1, 2, -7}, 1e-12));
    OK(nt_camera_pointer_point(&pose, &(NtCameraPointer){.x = 60, .y = 2, .center_x = 40, .center_y = 12, .focal_x = 20, .focal_y = 10, .orthographic = false}, 10, NULL, &point));
    CHECK(near_vec(point, (NtVec3){11, 12, -7}, 1e-12));
    OK(nt_camera_pointer_point(&pose, &(NtCameraPointer){.x = 60, .y = 2, .center_x = 40, .center_y = 12, .focal_x = 20, .focal_y = 10, .orthographic = true}, 10, NULL, &point));
    CHECK(near_vec(point, (NtVec3){2, 3, -7}, 1e-12));
    CHECK(nt_camera_pointer_point(&pose, &(NtCameraPointer){.x = 0, .y = 0, .center_x = 0, .center_y = 0, .focal_x = 0, .focal_y = 1, .orthographic = false}, 1, NULL, &point) ==
          NT_RESULT_INVALID_ARGUMENT);
    return 0;
}

static int damping(void)
{
    const NtCameraPose a = {.position = {0, 0, 0}, .yaw = 170, .pitch = 0, .roll = 0}, b = {.position = {10, -4, 2}, .yaw = -170, .pitch = 30, .roll = 20};
    NtCameraPose once, half, twice;
    OK(nt_camera_pose_damp(&a, &b, 3, .2, &once));
    OK(nt_camera_pose_damp(&a, &b, 3, .1, &half));
    OK(nt_camera_pose_damp(&half, &b, 3, .1, &twice));
    CHECK(same_pose(once, twice, 1e-12));
    /* The short way across +-180: 170 toward -170 passes 180, never 0. */
    CHECK(once.yaw > 170 || once.yaw < -170);
    OK(nt_camera_pose_damp(&a, &b, 3, 60, &once));
    CHECK(same_pose(once, b, 1e-9));
    CHECK(nt_camera_pose_damp(&a, &b, -1, .1, &once) == NT_RESULT_INVALID_ARGUMENT);

    NtCameraInertia one = {.velocity = {10, -6, 2}, .friction = 4}, two = one;
    NtVec3 d1, d2, d3;
    OK(nt_camera_inertia_step(&one, .5, &d1));
    OK(nt_camera_inertia_step(&two, .25, &d2));
    OK(nt_camera_inertia_step(&two, .25, &d3));
    CHECK(near_vec(d1, (NtVec3){d2.x + d3.x, d2.y + d3.y, d2.z + d3.z}, 1e-12));
    CHECK(near_vec(one.velocity, two.velocity, 1e-12) && near(one.velocity.x, 10 * exp(-2), 1e-12));
    NtCameraInertia free_flight = {.velocity = {2, 0, 0}, .friction = 0};
    OK(nt_camera_inertia_step(&free_flight, 3, &d1));
    CHECK(near(d1.x, 6, 0) && near(free_flight.velocity.x, 2, 0));
    return 0;
}

static int flight(void)
{
    const NtCameraPose origin = {.position = {0, 0, 0}, .yaw = -18, .pitch = 8, .roll = 12};
    /* Cruise: a step and a plan travel speed * t along forward. */
    const NtFlightStep cruise = {.kind = NT_FLIGHT_CRUISE, .duration_us = 4000000, .speed = 5};
    NtFlightPlan plan = {.kind = NT_FLIGHT_PLAN_STEPS, .origin = origin, .steps = &cruise, .step_count = 1};
    NtCameraPose pose;
    NtVec3 r, u, f;
    OK(nt_camera_pose_basis(&origin, NULL, &r, &u, &f));
    OK(nt_flight_pose(&plan, 2000000, NULL, &pose));
    CHECK(near_vec(pose.position, (NtVec3){f.x * 10, f.y * 10, f.z * 10}, 1e-12));
    OK(nt_flight_pose(&plan, 9000000, NULL, &pose));
    CHECK(near_vec(pose.position, (NtVec3){f.x * 20, f.y * 20, f.z * 20}, 1e-12));
    NtFlightPlan travel = {.kind = NT_FLIGHT_PLAN_CRUISE, .origin = origin, .cruise_speed = 5};
    OK(nt_flight_pose(&travel, 2000000, NULL, &pose));
    CHECK(near_vec(pose.position, (NtVec3){f.x * 10, f.y * 10, f.z * 10}, 1e-12));

    /* A coordinated turn: yaw reaches its change, bank peaks at the middle. */
    const NtFlightStep turn = {.kind = NT_FLIGHT_TURN, .duration_us = 18000000, .speed = 9, .degrees = -90,
                               .bank = 32, .coordinated = true};
    plan.steps = &turn;
    OK(nt_flight_pose(&plan, 9000000, NULL, &pose));
    CHECK(near(pose.roll, 12 - 32, 1e-9) && near(pose.yaw, -63, 1e-9));
    OK(nt_flight_pose(&plan, 18000000, NULL, &pose));
    CHECK(near(pose.yaw, -108, 1e-9) && near(pose.roll, 12, 1e-9));
    /* The exact integral agrees with Simpson quadrature of the same rates. */
    NtFlightPlan eased = plan;
    eased.profile = NT_FLIGHT_EASED;
    eased.quadrature = 512;
    NtCameraPose approx;
    OK(nt_flight_pose(&eased, 18000000, NULL, &approx));
    CHECK(near_vec(pose.position, approx.position, 1e-9));

    /* Steps chain: climb, roll, dive; continuity at the boundaries. */
    const NtFlightStep script[] = {
        {.kind = NT_FLIGHT_CLIMB, .duration_us = 9000000, .speed = 9, .degrees = 22},
        {.kind = NT_FLIGHT_ROLL, .duration_us = 6000000, .speed = 9, .degrees = 60},
        {.kind = NT_FLIGHT_DIVE, .duration_us = 12000000, .speed = 9, .degrees = 35}};
    plan.steps = script;
    plan.step_count = 3;
    NtCameraPose edge, after;
    OK(nt_flight_pose(&plan, 9000000, NULL, &edge));
    OK(nt_flight_pose(&plan, 9000001, NULL, &after));
    CHECK(near(edge.pitch, 30, 1e-9) && near_vec(edge.position, after.position, 1e-4));
    OK(nt_flight_pose(&plan, 27000000, NULL, &edge));
    OK(nt_flight_pose(&plan, 99000000, NULL, &after));
    CHECK(same_pose(edge, after, 0) && near(edge.pitch, -5, 1e-9) && near(edge.roll, 72, 1e-9));
    NtTimeUs total;
    OK(nt_flight_duration(&plan, &total));
    CHECK(total == 27000000);

    /* Eased orbit steps approach their radius around the target. */
    const NtFlightStep circle = {.kind = NT_FLIGHT_ORBIT, .duration_us = 10000000, .target = {0, 0, 0},
                                 .radius = 6, .approach_rate = 5, .aim_rate = 8};
    NtFlightPlan around = {.kind = NT_FLIGHT_PLAN_STEPS, .origin = {.position = {0, 0, 20}, .yaw = 0, .pitch = 0, .roll = 0}, .steps = &circle,
                           .step_count = 1, .profile = NT_FLIGHT_EASED, .easing = NT_SMOOTH};
    OK(nt_flight_pose(&around, 5000000, NULL, &pose));
    CHECK(near(hypot(pose.position.x, pose.position.z), 6, 1e-12));
    around.profile = NT_FLIGHT_CONSTANT_RATE;
    CHECK(nt_flight_pose(&around, 0, NULL, &pose) == NT_RESULT_INVALID_ARGUMENT);

    /* Orbit plans: constant radius, looking at the target; falling clamps. */
    NtFlightPlan orbit = {.kind = NT_FLIGHT_PLAN_ORBIT, .origin = {.position = {0, 0, 30}, .yaw = 0, .pitch = 0, .roll = 0},
                          .orbit = {.law = NT_FLIGHT_ORBIT_STABLE, .target = {0, 0, 0}, .period_seconds = 24, .radial_rate = 1.2, .min_radius = 2, .bank = 20, .bank_seconds = 0}};
    OK(nt_flight_pose(&orbit, 6000000, NULL, &pose));
    CHECK(near(length(pose.position), 30, 1e-12) && near(pose.roll, 20, 1e-12));
    OK(nt_camera_pose_basis(&pose, NULL, &r, &u, &f));
    CHECK(near_vec(f, (NtVec3){-pose.position.x / 30, -pose.position.y / 30, -pose.position.z / 30}, 1e-12));
    orbit.orbit.law = NT_FLIGHT_ORBIT_FALLING;
    orbit.orbit.radial_rate = 30;
    OK(nt_flight_pose(&orbit, 60000000, NULL, &pose));
    CHECK(near(length(pose.position), 2, 1e-12));

    /* Manual control moves the origin and adds the turn to look. */
    plan.steps = &cruise;
    plan.step_count = 1;
    plan.look_pitch_min = -90;
    plan.look_pitch_max = 90;
    OK(nt_flight_manual(&plan, &(NtCameraPose){.position = {0, 0, 0}, .yaw = 0, .pitch = 0, .roll = 0}, &(NtCameraPose){.position = {1, 0, 0}, .yaw = 5, .pitch = 100, .roll = 0}));
    OK(nt_flight_pose(&plan, 0, NULL, &pose));
    CHECK(near_vec(pose.position, (NtVec3){1, 0, 0}, 0) && near(pose.yaw, -13, 1e-12) && pose.pitch == 90);

    /* Validation. */
    NtFlightStep bad = cruise;
    bad.duration_us = 0;
    plan.steps = &bad;
    CHECK(nt_flight_pose(&plan, 0, NULL, &pose) == NT_RESULT_INVALID_ARGUMENT);
    plan.steps = &cruise;
    plan.quadrature = 3;
    plan.profile = NT_FLIGHT_EASED;
    CHECK(nt_flight_pose(&plan, 0, NULL, &pose) == NT_RESULT_INVALID_ARGUMENT);
    return 0;
}

static int autopilot(void)
{
    const NtVec3 points[] = {{-6, 2, -6}, {6, 2, -6}, {6, 2, 6}, {-6, 2, 6}};
    NtSpatialPath *path;
    OK(nt_spatial_path_create(NULL, &(NtSpatialPathOptions){.points = points, .count = 4, .closed = true, .boundary = NT_LOOP}, &path));
    NtCameraPose pose = {.position = {0, 0, 0}, .yaw = 3, .pitch = 4, .roll = 5};
    OK(nt_flight_path_pose(path, 3.6, NULL, NULL, &pose));
    CHECK(near_vec(pose.position, (NtVec3){-2.4, 2, -6}, 1e-12) && pose.yaw == 3 && pose.roll == 5);
    OK(nt_flight_path_pose(path, 48 + 15, &(NtFlightPathOptions){.orient = true, .look_ahead = 0, .bank_gain = 0, .max_bank = 0}, NULL, &pose));
    CHECK(near_vec(pose.position, (NtVec3){6, 2, -3}, 1e-12) && near(pose.yaw, -180, 1e-9) && near(pose.pitch, 0, 1e-12));
    OK(nt_flight_path_pose(path, 11, &(NtFlightPathOptions){.orient = true, .look_ahead = 2, .bank_gain = .5, .max_bank = 30}, NULL, &pose));
    CHECK(near(pose.yaw, 90, 1e-9) && near(pose.roll, 30, 1e-9));
    nt_spatial_path_destroy(path);
    return 0;
}

int main(void)
{
    if (basis_and_orientation() || rigs() || actions() || damping() || flight() || autopilot()) return 1;
    puts("camera rig: ok");
    return 0;
}
