"""Camera rigs: poses, input-driven rigs, turning, dollying and fitting.

A `CameraPose` is a position with yaw, pitch and roll in degrees. A `CameraRig` turns pointer and wheel input
into pose changes for an orbit, head, dolly, crane, chase or spacecraft camera, with axis mappings and limits;
`compose` yields the final pose. Every function takes an optional `Math` (see `nocturne.numeric`) as its source
of sine, cosine and square root, so poses are the same on every platform. Poses and vectors are plain values.
"""

from dataclasses import dataclass
from enum import IntEnum

from ._base import check
from ._bridge import Call
from ._components import require
from ._values import vec3, vec3_tuple
from .raw import ffi, lib
from .spatial import Camera

require("spatial")


class RigKind(IntEnum):
    ORBIT = lib.NT_CAMERA_RIG_ORBIT
    HEAD = lib.NT_CAMERA_RIG_HEAD
    DOLLY = lib.NT_CAMERA_RIG_DOLLY
    CRANE = lib.NT_CAMERA_RIG_CRANE
    CHASE = lib.NT_CAMERA_RIG_CHASE
    SPACECRAFT = lib.NT_CAMERA_RIG_SPACECRAFT


class RigMode(IntEnum):
    ORBIT = lib.NT_CAMERA_MODE_ORBIT
    PAN = lib.NT_CAMERA_MODE_PAN
    FLY = lib.NT_CAMERA_MODE_FLY


@dataclass(frozen=True)
class CameraPose:
    position: tuple = (0.0, 0.0, 0.0)
    yaw: float = 0.0
    pitch: float = 0.0
    roll: float = 0.0

    def _native(self):
        return ffi.new("NtCameraPose *", {"position": vec3(self.position), "yaw": self.yaw, "pitch": self.pitch,
                                          "roll": self.roll})

    @classmethod
    def _read(cls, native):
        return cls(vec3_tuple(native.position), native.yaw, native.pitch, native.roll)

    def basis(self, math=None):
        """(right, up, forward) unit vectors."""
        call, keep = Call(), []
        right, up, forward = (ffi.new("NtVec3 *") for _ in range(3))
        call._finish(lib.nt_camera_pose_basis(self._native(), _math(math, call, keep), right, up, forward))
        return vec3_tuple(right), vec3_tuple(up), vec3_tuple(forward)

    def to_spatial(self, math=None):
        """The pose as a `spatial.Camera`."""
        call, keep = Call(), []
        out = ffi.new("NtSpatialCamera *")
        call._finish(lib.nt_camera_pose_to_spatial(self._native(), _math(math, call, keep), out))
        return Camera._read(out)


def _math(math, call, keep):
    return math._native(call, keep) if math is not None else ffi.NULL


def wrap_degrees(degrees):
    return lib.nt_camera_wrap_degrees(degrees)


@dataclass(frozen=True)
class RigInput:
    """`delta` is the input axes x, y, z (pointer x, y and wheel); `pan` is an explicit pan gesture; `pivot` the
    grab point or target; `locked` rotates only (the position is owned elsewhere, as in path travel)."""

    delta: tuple = (0.0, 0.0, 0.0)
    pan: bool = False
    pivot: tuple = (0.0, 0.0, 0.0)
    locked: bool = False


class CameraRig:
    """A camera rig. Its state lives in the native record; methods return new poses."""

    def __init__(self, kind, body=CameraPose()):
        out = ffi.new("NtCameraRig *")
        check(lib.nt_camera_rig_init(kind, body._native(), out))
        self._rig = out

    @property
    def kind(self):
        return RigKind(self._rig.kind)

    @property
    def mode(self):
        return RigMode(self._rig.mode)

    @mode.setter
    def mode(self, mode):
        self._rig.mode = mode

    def axes(self, mode):
        """The default (action, disabled, invert, sensitivity) of the three input axes for a mode."""
        out = ffi.new("NtCameraAxis[3]")
        check(lib.nt_camera_rig_axes(mode, out))
        return [(int(axis.action), bool(axis.disabled), bool(axis.invert), axis.sensitivity) for axis in out]

    def limit_pitch(self, minimum, maximum):
        self._rig.limits.pitch, self._rig.limits.pitch_min, self._rig.limits.pitch_max = True, minimum, maximum

    def limit_distance(self, minimum, maximum):
        limits = self._rig.limits
        limits.distance, limits.distance_min, limits.distance_max = True, minimum, maximum

    def input(self, rig_input, body, math=None):
        """Apply one input to the body pose and return the new body pose."""
        call, keep = Call(), []
        pose = body._native()
        native = ffi.new("NtCameraRigInput *", {"delta": vec3(rig_input.delta), "pan": rig_input.pan,
                                                "pivot": vec3(rig_input.pivot), "locked": rig_input.locked})
        call._finish(lib.nt_camera_rig_input(self._rig, native, pose, _math(math, call, keep)))
        return CameraPose._read(pose)

    def set_crane(self, pivot, boom, body):
        pose = body._native()
        check(lib.nt_camera_rig_set_crane(self._rig, vec3(pivot), vec3(boom), pose))
        return CameraPose._read(pose)

    def attach(self, target, body, *, keep_offset=True):
        """Attach to a moving target; returns the body pose."""
        pose = body._native()
        check(lib.nt_camera_rig_attach(self._rig, vec3(target), keep_offset, pose))
        return CameraPose._read(pose)

    def compose(self, body, target=(0.0, 0.0, 0.0), math=None):
        """The final camera pose: the body with the rig's head, boom or chase applied."""
        call, keep = Call(), []
        out = ffi.new("NtCameraPose *")
        call._finish(lib.nt_camera_rig_compose(self._rig, body._native(), vec3(target), _math(math, call, keep),
                                               out))
        return CameraPose._read(out)


def turn(pose, yaw, pitch, *, orbit=False, target=(0.0, 0.0, 0.0), min_distance=0.0, pitch_min=-90.0,
         pitch_max=90.0, math=None):
    """Turn a pose by yaw and pitch degrees, about `target` when `orbit` is set."""
    call, keep = Call(), []
    native = pose._native()
    options = ffi.new("NtCameraTurn *", {"orbit": orbit, "target": vec3(target), "min_distance": min_distance,
                                         "pitch_min": pitch_min, "pitch_max": pitch_max})
    call._finish(lib.nt_camera_turn(native, options, yaw, pitch, _math(math, call, keep)))
    return CameraPose._read(native)


def move(pose, local, target=None, math=None):
    """Move by a local (right, up, forward) vector; a `target` moves with the pose. Returns (pose, target)."""
    call, keep = Call(), []
    native = pose._native()
    moved = ffi.new("NtVec3 *", vec3(target)) if target is not None else ffi.NULL
    call._finish(lib.nt_camera_move(native, vec3(local), moved, _math(math, call, keep)))
    return CameraPose._read(native), (vec3_tuple(moved) if target is not None else None)


def dolly(pose, target, units, *, min_distance=0.0, max_distance=0.0, math=None):
    call, keep = Call(), []
    native = pose._native()
    call._finish(lib.nt_camera_dolly(native, vec3(target), units, min_distance, max_distance,
                                     _math(math, call, keep)))
    return CameraPose._read(native)


def fit(pose, points, *, fov_degrees, width, height, padding=0.0, min_distance=0.0, math=None):
    """Back the pose off along its forward axis until every point is in view; returns (pose, target)."""
    call, keep = Call(), []
    native = pose._native()
    vectors = ffi.new("NtVec3[]", [vec3(p) for p in points])
    options = ffi.new("NtCameraFit *", {"points": vectors, "count": len(points), "fov_degrees": fov_degrees,
                                        "width": width, "height": height, "padding": padding,
                                        "min_distance": min_distance})
    target = ffi.new("NtVec3 *")
    call._finish(lib.nt_camera_fit(native, options, target, _math(math, call, keep)))
    return CameraPose._read(native), vec3_tuple(target)
