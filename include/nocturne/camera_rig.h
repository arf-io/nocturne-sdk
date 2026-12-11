#ifndef NOCTURNE_CAMERA_RIG_H
#define NOCTURNE_CAMERA_RIG_H

#include <nocturne/numeric.h>
#include <nocturne/spatial.h>

#ifdef __cplusplus
extern "C" {
#endif

/* An Euler camera pose. Angles are degrees. Forward is
 * (sin yaw cos pitch, sin pitch, -cos yaw cos pitch); right is
 * (cos yaw, 0, sin yaw) before roll; roll turns right and up about forward.
 * Zero is a camera at the origin looking down -Z with +Y up. */
typedef struct NtCameraPose {
    NtVec3 position;
    double yaw, pitch, roll;
} NtCameraPose;

/* Rigs, flight and backdrops take an NtMath (<nocturne/numeric.h>). Their
 * stock, which a NULL record gives, is the SDK's bundled math (nt_sin and
 * the rest, from fdlibm), degrees converting as x * pi / 180.
 * Applications that must reproduce another engine's rounding (a sine table,
 * a polynomial arc tangent) supply it there. Angles are degrees. */

/* Right, up and forward unit vectors of the pose. */
NtResult nt_camera_pose_basis(const NtCameraPose *pose, const NtMath *math,
                              NtVec3 *right, NtVec3 *up, NtVec3 *forward);
/* The pose as an NtSpatialCamera (backward = -forward). */
NtResult nt_camera_pose_to_spatial(const NtCameraPose *pose, const NtMath *math,
                                   NtSpatialCamera *out);
/* Recover yaw, pitch and roll from a right and forward vector. A vertical
 * forward keeps the pose's previous yaw. Yaw and roll wrap to [-180, 180). */
NtResult nt_camera_pose_orient(NtCameraPose *pose, NtVec3 right, NtVec3 forward,
                               const NtMath *math);
double nt_camera_wrap_degrees(double degrees);

/* ---- Rigs ------------------------------------------------------------- */

typedef enum NtCameraRigKind {
    NT_CAMERA_RIG_ORBIT,        /* Rotate the body about a pivot. */
    NT_CAMERA_RIG_HEAD,         /* Look only; the body does not translate. */
    NT_CAMERA_RIG_DOLLY,        /* Translate in the body's local frame. */
    NT_CAMERA_RIG_CRANE,        /* A boom from a movable pivot; orientation is kept. */
    NT_CAMERA_RIG_CHASE,        /* Carry an offset from a moving target, optionally aiming at it. */
    NT_CAMERA_RIG_SPACECRAFT    /* Fly; input drives the head mounted on the body. */
} NtCameraRigKind;

typedef enum NtCameraRigMode {
    NT_CAMERA_MODE_ORBIT, NT_CAMERA_MODE_PAN, NT_CAMERA_MODE_FLY
} NtCameraRigMode;

/* What one input axis drives. Orbit actions turn the body about the pivot
 * around world X, Y or Z; pan actions translate in the body's local frame;
 * look actions turn the orientation about local right, up or back. */
typedef enum NtCameraAction {
    NT_CAMERA_ACTION_NONE,
    NT_CAMERA_ACTION_ORBIT_X, NT_CAMERA_ACTION_ORBIT_Y, NT_CAMERA_ACTION_ORBIT_Z,
    NT_CAMERA_ACTION_PAN_X, NT_CAMERA_ACTION_PAN_Y, NT_CAMERA_ACTION_PAN_Z,
    NT_CAMERA_ACTION_LOOK_X, NT_CAMERA_ACTION_LOOK_Y, NT_CAMERA_ACTION_LOOK_Z
} NtCameraAction;

/* Input value times sensitivity (negated when inverted) is degrees for
 * orbit and look actions and world units for pan actions. A zero
 * sensitivity or NONE action ignores the axis. */
typedef struct NtCameraAxis {
    NtCameraAction action;
    bool disabled, invert;
    double sensitivity;
} NtCameraAxis;

/* Optional limits applied after every input. Pitch limits clamp the body
 * (or head) pitch; distance limits clamp the distance to the pivot of
 * orbit and crane rigs. Each pair applies only when enabled. */
typedef struct NtCameraLimits {
    bool pitch, distance;
    double pitch_min, pitch_max;
    double distance_min, distance_max;
} NtCameraLimits;

typedef struct NtCameraRig NtCameraRig;
/* Post-process the composed pose: shake, clamps, look-at overrides. */
typedef NtResult (*NtCameraPostProcess)(void *user, const NtCameraRig *rig, NtCameraPose *pose);

struct NtCameraRig {
    NtCameraRigKind kind;
    NtCameraRigMode mode;
    bool input_head;            /* Input drives the head instead of the body. */
    NtCameraAxis axes[3];       /* Input x, y and z. */
    NtVec3 pan_scale;           /* Explicit pan gain per axis; zero is (-1, 1, 1). */
    NtVec3 head_position;       /* Local to the body: right, up, forward. */
    NtVec3 head_rotation;       /* Pitch, yaw, roll of the head relative to the body. */
    NtVec3 crane_pivot, crane_boom;
    NtVec3 chase_offset;        /* Body position minus target at attachment. */
    NtVec3 chase_reference;     /* Target position the offset was measured at. */
    bool chase_free_aim;        /* Keep orientation instead of aiming at the target. */
    bool anchored;              /* Orbit about anchor instead of the input pivot. */
    NtVec3 anchor;
    NtCameraLimits limits;
    NtCameraPostProcess post_process;
    void *post_process_user;
};

/* Stock record for a rig kind: its mode, whether input drives the head, and
 * the axis mapping of that mode at sensitivity one. Orbit: x orbits about
 * Y, y about X (both inverted), z pans along the view. Pan: x, y and z pan
 * (x inverted). Fly: x looks about up, y about right (both inverted), z
 * rolls. The crane boom starts at body minus pivot (pivot zero) and the
 * chase offset at the body position. */
NtResult nt_camera_rig_init(NtCameraRigKind kind, const NtCameraPose *body, NtCameraRig *out);
/* The stock axis mapping for a mode, at sensitivity one. */
NtResult nt_camera_rig_axes(NtCameraRigMode mode, NtCameraAxis out[3]);

typedef struct NtCameraRigInput {
    NtVec3 delta;               /* Input axes x, y, z (pointer x, y and wheel). */
    bool pan;                   /* Explicit pan gesture: translate by pan_scale. */
    NtVec3 pivot;               /* Grab point or target; anchors and crane/chase override it. */
    bool locked;                /* Position owned elsewhere (path travel): rotate only. */
} NtCameraRigInput;

/* Apply one input event to the rig and its body pose. Crane, chase and head
 * state are updated so the next compose reproduces the new body. */
NtResult nt_camera_rig_input(NtCameraRig *rig, const NtCameraRigInput *input, NtCameraPose *body,
                             const NtMath *math);
/* Place a crane body on its boom from a new pivot and boom. */
NtResult nt_camera_rig_set_crane(NtCameraRig *rig, NtVec3 pivot, NtVec3 boom, NtCameraPose *body);
/* Attach a chase rig to a target position. Unless keep_offset, the offset
 * becomes the effective body position minus the target. The body moves to
 * target plus offset. */
NtResult nt_camera_rig_attach(NtCameraRig *rig, NtVec3 target, bool keep_offset, NtCameraPose *body);
/* Compose the viewing pose: chase carriage toward the current target, the
 * head mount, then post-processing. */
NtResult nt_camera_rig_compose(const NtCameraRig *rig, const NtCameraPose *body, NtVec3 target,
                               const NtMath *math, NtCameraPose *out);

/* ---- Direct camera actions ------------------------------------------- */

/* Turn by yaw and pitch. With an orbit target the camera keeps its
 * distance (at least min_distance) and looks at the target; otherwise it
 * turns in place. Pitch is clamped to [pitch_min, pitch_max] when they differ. */
typedef struct NtCameraTurn {
    bool orbit;
    NtVec3 target;
    double min_distance, pitch_min, pitch_max;
} NtCameraTurn;
NtResult nt_camera_turn(NtCameraPose *pose, const NtCameraTurn *turn, double yaw, double pitch,
                        const NtMath *math);
/* Translate in the local frame (right, up, forward). The target, when
 * given, travels with the camera. */
NtResult nt_camera_move(NtCameraPose *pose, NtVec3 local, NtVec3 *target, const NtMath *math);
/* Move toward the target by units; the distance stays in [min, max]. */
NtResult nt_camera_dolly(NtCameraPose *pose, NtVec3 target, double units, double min_distance,
                         double max_distance, const NtMath *math);
/* Frame points: aim at their box center and back away until every point
 * lies inside the horizontal field of view fov_degrees (vertical from the
 * viewport aspect) scaled by padding. The distance is at least min_distance. */
typedef struct NtCameraFit {
    const NtVec3 *points;
    size_t count;
    double fov_degrees, width, height, padding, min_distance;
} NtCameraFit;
NtResult nt_camera_fit(NtCameraPose *pose, const NtCameraFit *fit, NtVec3 *target,
                       const NtMath *math);

/* The world point under a pointer. The pointer (x, y) and the view center
 * are in screen units, y down; focal_x and focal_y convert screen offsets
 * to view slopes (perspective) or view units (orthographic). Perspective:
 * position + (forward + right (x - cx) / focal_x - up (y - cy) / focal_y)
 * * depth. Orthographic: the offset is added at depth along forward. The
 * depth usually comes from a pick: nt_spatial_pick, or the nearest drawn
 * fragment (nt_layer_raster_nearest). */
typedef struct NtCameraPointer {
    double x, y, center_x, center_y, focal_x, focal_y;
    bool orthographic;
} NtCameraPointer;
NtResult nt_camera_pointer_point(const NtCameraPose *pose, const NtCameraPointer *pointer, double depth,
                                 const NtMath *math, NtVec3 *out);

/* ---- Damping and inertia ----------------------------------------------- */

/* Exponential approach of a pose toward a target: after seconds the
 * remaining difference is scaled by exp(-rate * seconds). Angles take the
 * short way around. Two half steps equal one whole step. */
NtResult nt_camera_pose_damp(const NtCameraPose *current, const NtCameraPose *target, double rate,
                             double seconds, NtCameraPose *out);

/* Input inertia. Release a velocity in input units per second; each step
 * yields the input to apply and decays the velocity by exp(-friction * s). */
typedef struct NtCameraInertia {
    NtVec3 velocity;
    double friction;
} NtCameraInertia;
NtResult nt_camera_inertia_step(NtCameraInertia *inertia, double seconds, NtVec3 *delta);

/* ---- Scripted flight ---------------------------------------------------- */

typedef enum NtFlightStepKind {
    NT_FLIGHT_CRUISE, NT_FLIGHT_TURN, NT_FLIGHT_CLIMB, NT_FLIGHT_DIVE, NT_FLIGHT_ROLL,
    NT_FLIGHT_ORBIT            /* Circle a target (at constant rate in the constant-rate profile). */
} NtFlightStepKind;

/* One manoeuvre. degrees is the yaw change of a turn, the pitch change of
 * a climb or dive (sign ignored), the roll of a roll and the sweep of an
 * orbit (zero is a full circle). A coordinated turn banks by bank degrees
 * in the turn direction along a half sine. Orbit steps approach radius
 * at approach_rate (progress multiple), turn the view toward the target at
 * aim_rate, grow the radius by growth times progress, and bob vertically
 * by bob degrees of a half sine.
 *
 * yaw, pitch and roll are further changes in degrees over the step, made
 * at the same time as the kind's own and added to it: a cruise with all
 * three turns, climbs and rolls at once, and a climb with yaw is a
 * climbing turn. pitch is signed (positive climbs); yaw is positive to
 * the right, as the pose's yaw. A coordinated step with yaw banks as a
 * turn does, along the same half sine and on top of its roll: the
 * constant-rate profile leans into the total yaw change, the eased
 * profile banks by bank as given, as it does every coordinated step but a
 * roll without yaw (the caller gives the sign). On an orbit step they turn
 * the view away from the target, by yaw, pitch and roll degrees at the end
 * of the step (eased like the rest): a roll rolls the view as it orbits.
 * Zero is the manoeuvre of the kind alone, unchanged. */
typedef struct NtFlightStep {
    NtFlightStepKind kind;
    NtTimeUs duration_us;   /* zero: a jump, the whole change at once with no motion; refused as far back as 2.0.2. */
    double speed, degrees, bank;
    bool coordinated;
    NtVec3 target;
    double radius, approach_rate, aim_rate, growth, bob;
    double yaw, pitch, roll;
} NtFlightStep;

typedef enum NtFlightProfile {
    NT_FLIGHT_CONSTANT_RATE,   /* Constant turn rates; positions integrate exactly. */
    NT_FLIGHT_EASED            /* Rates follow `easing`; positions use Simpson quadrature. */
} NtFlightProfile;

typedef enum NtFlightPlanKind {
    NT_FLIGHT_PLAN_STEPS, NT_FLIGHT_PLAN_CRUISE, NT_FLIGHT_PLAN_ORBIT
} NtFlightPlanKind;

typedef enum NtFlightOrbitLaw {
    NT_FLIGHT_ORBIT_STABLE,    /* Constant radius. */
    NT_FLIGHT_ORBIT_ESCAPE,    /* radius + radial_rate * t. */
    NT_FLIGHT_ORBIT_FALLING    /* radius * exp(-radial_rate * t / radius), at least min_radius. */
} NtFlightOrbitLaw;

/* A falling orbit with a negative radial_rate grows its radius without
 * bound until the pose leaves its range. The catalogue vocabulary refuses
 * any negative radial_rate on a falling orbit when read. The scene
 * vocabulary refuses one whose pose leaves its range at the start of the
 * clock or at the largest time it probes, so a rate small enough to stay in
 * range there is accepted. nt_flight_pose itself still accepts the rate and
 * reports OUT_OF_RANGE once the pose is out of range. */
typedef struct NtFlightOrbit {
    NtFlightOrbitLaw law;
    NtVec3 target;
    double period_seconds, radial_rate, min_radius;
    double bank, bank_seconds; /* Roll eases toward bank over bank_seconds (zero: one second). */
} NtFlightOrbit;

/* A flight plan is a value: the pose follows from origin and elapsed time.
 * Steps run in order and the last pose holds after the script. A cruise
 * travels along the heading (the origin's when heading is false). An
 * orbit circles target from the origin's position, looking at it.
 * Constant-rate steps, cruise and orbit plans wrap yaw and roll to
 * [-180, 180); eased steps do not (a repeating plan, below, is reported
 * as its orientation in both). A constant-rate coordinated turn banks in
 * the sign of its yaw; an eased one banks by bank as given. Orbit step
 * targets are offset by target_offset. look is a head offset (yaw, pitch,
 * roll) added after the plan; the resulting pitch is clamped to
 * [look_pitch_min, look_pitch_max] when they differ.
 *
 * Pitch is never wrapped (but see repeat, below). A pitch past 90 or -90
 * carries the camera over the top: the view turns upside down and the
 * flight path loops, with yaw unchanged, and 360 degrees of pitch is a
 * whole loop. The constant-rate
 * profile turns yaw and pitch at constant rates and integrates the
 * position exactly for any combination of them; it does not apply
 * pitch_min and pitch_max. The eased profile clamps the step's total
 * pitch to them at every quadrature point when they differ, so a clamped
 * flight cannot loop; look_pitch_min and look_pitch_max clamp the view of
 * any flight, a looping one included. On a looping plan a clamp inside
 * +-90 turns the view half a circle where the pass goes over the top (below).
 *
 * With repeat, a steps plan does not hold its last pose: it plays again from
 * the pose it reached, indefinitely. A pass is a rigid motion from its
 * starting pose (the rotation that takes the orientation it began with to
 * the one it ended with, and a translation), and pass n is the first pass
 * moved by that motion n times. The pose is composed in closed form, at the
 * cost of one pass whatever n. Any pass may repeat, whatever pitch or roll
 * it ends at, and so may orbit steps: their target is carried by the motion
 * with everything else (a target fixed in the world would make every pass a
 * different motion, with no closed form). Playing the steps again with the
 * same Euler increments from a pose that ended tilted is a different flight
 * from moving the first pass; repeat means the second. The composition uses
 * the bundled sine, cosine and arc tangent and the pass the caller's math,
 * so the seam between two passes is as continuous as the pass itself.
 *
 * What yaw, pitch and roll mean over a long repeating flight: the angles of
 * the orientation, in both profiles from the first pass on. Yaw and roll lie
 * in [-180, 180) and pitch in [-90, 90], so none grows without bound. They
 * are not continuous where the orientation passes over the top or through a
 * whole turn (a loop reports the yaw turned by 180 and the pitch on the
 * other side of the vertical), although the orientation is; take the
 * orientation from the basis of the pose (nt_camera_pose_basis), not from
 * the angles. A cruise or orbit plan goes on by itself: repeat does
 * nothing to it.
 *
 * look in a repeating plan turns the composed orientation about the
 * camera's own axes (yaw about its up, then pitch about its right, then
 * roll about its forward), so the view is continuous through the vertical
 * and across every seam; in every other plan look is added to the angles,
 * as before. With a level origin (zero pitch and roll) the two give the same
 * orientation at the first frame, for any look. With a tilted origin they
 * differ, so turning repeat on changes the look from the first frame when the
 * camera is tilted (a pitch of 10 and a roll of 5 with a look yaw of 1 degree
 * give a roll of 4.8235 where the plain plan gives 5.0000). They cannot be the
 * same definition everywhere: adding to angles depends on which of the two
 * triples of angles one orientation has (past the vertical, yaw and roll
 * are half a turn off and pitch is mirrored), and a pass that ends tilted
 * has a different tilt to add to at each end, so a sum that equals the
 * non-repeating one in the first pass steps at the first seam. The pitch
 * clamp look_pitch_min/max limits the pitch of the resulting view; a clamp
 * inside +-90 on a plan that loops turns the view half a circle where the
 * pass goes over the top. In a repeating plan nt_flight_manual composes the
 * rotation from before to after onto look, so the pose after the call is
 * after at any attitude. A jump (a step of no duration) is made just after
 * its instant, and at the instant a pass of a repeating plan ends the pose
 * is a plain plan's there: its closing jumps are not yet made. A repeating
 * plan costs one pass a call in its first pass and two after it. */
typedef struct NtFlightPlan {
    NtFlightPlanKind kind;
    NtCameraPose origin;
    const NtFlightStep *steps;
    size_t step_count;
    NtFlightProfile profile;
    NtEasing easing;           /* Eased profile rate shape (NT_LINEAR is constant). */
    unsigned quadrature;       /* Even Simpson intervals; zero is 32. */
    double pitch_min, pitch_max; /* Eased profile pitch clamp when they differ. */
    double cruise_speed;
    bool heading;
    double heading_yaw, heading_pitch;
    NtFlightOrbit orbit;
    NtVec3 target_offset;
    NtVec3 look;
    double look_pitch_min, look_pitch_max;
    bool repeat;               /* Steps play again from the pose reached. */
} NtFlightPlan;

NtResult nt_flight_pose(const NtFlightPlan *plan, NtTimeUs elapsed_us, const NtMath *math,
                        NtCameraPose *out);
/* Total scripted duration; zero for cruise and orbit plans. A repeating
 * plan gives the duration of one pass. Jumps at the end of the steps are made
 * just after this time, not at it, in both profiles: the pose at this time is the
 * one before them, so a caller that clamps its time to this value never sees them. */
NtResult nt_flight_duration(const NtFlightPlan *plan, NtTimeUs *out);
/* Manual control during flight: the translation from before to after moves
 * the plan's origin (and orbit target). In a plan that does not repeat, the
 * rotation adds to look. In a repeating plan it is composed onto look about the
 * camera's own axes (see repeat), so with before the pose the plan gives at the
 * call, the pose after the call is after. */
NtResult nt_flight_manual(NtFlightPlan *plan, const NtCameraPose *before, const NtCameraPose *after);

/* Autopilot along a path. The position is the path sample at distance.
 * With orient, yaw and pitch follow the tangent and roll banks by bank_gain
 * degrees per degree of heading change across look_ahead units (clamped
 * to max_bank); without it the orientation of the given pose is kept. */
typedef struct NtFlightPathOptions {
    bool orient;
    double look_ahead, bank_gain, max_bank;
} NtFlightPathOptions;
NtResult nt_flight_path_pose(const NtSpatialPath *path, double distance,
                             const NtFlightPathOptions *options, const NtMath *math,
                             NtCameraPose *pose);

#ifdef __cplusplus
}
#endif
#endif
