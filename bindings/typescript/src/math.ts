import type { Vec3 } from "./index.js";
import type { RawAPI, RawArena } from "./raw.js";
import { pointerSlot, setNativeField } from "./native.js";
import { field, readVector, writeVector, type SpatialCamera } from "./spatial.js";

/* Deterministic math (<nocturne/numeric.h>) and camera poses
 * (<nocturne/camera_rig.h>). */

/** Where a component's trigonometry comes from. Stock is each component's own; bundled is libm-free. */
export interface MathSource {
  readonly source?: "stock" | "table" | "bundled";
}

/** The bundled, platform-independent functions; every call is the same bits on every host. */
export interface DeterministicMath {
  hash32(value: number): number;
  /** A sine table by whole and fractional degrees. */
  tableSin(degrees: number): number;
  tableCos(degrees: number): number;
  seriesSin(radians: number): number;
  seriesCos(radians: number): number;
  seriesExpNegative(x: number): number;
  seriesPow(x: number, power: number): number;
  seriesPowUnit(x: number, power: number): number;
  newtonSqrt(x: number): number;
  sin(x: number): number;
  cos(x: number): number;
  tan(x: number): number;
  atan(x: number): number;
  atan2(y: number, x: number): number;
  exp(x: number): number;
  expm1(x: number): number;
  log(x: number): number;
  log1p(x: number): number;
  pow(x: number, y: number): number;
  cbrt(x: number): number;
  hypot(x: number, y: number): number;
  /** Sine and cosine of degrees through a math source. */
  sinDegrees(degrees: number, math?: MathSource): number;
  cosDegrees(degrees: number, math?: MathSource): number;
}

/** An Euler camera pose in degrees; zero looks down -Z with +Y up from the origin. */
export interface CameraPose {
  readonly position: Vec3;
  readonly yaw: number;
  readonly pitch: number;
  readonly roll: number;
}

export interface CameraPoses {
  cameraPoseBasis(pose: CameraPose, math?: MathSource): { readonly right: Vec3; readonly up: Vec3; readonly forward: Vec3 };
  cameraPoseToSpatial(pose: CameraPose, math?: MathSource): SpatialCamera;
  /** Recover yaw, pitch and roll from right and forward; a vertical forward keeps the previous yaw. */
  cameraPoseOrient(previous: CameraPose, right: Vec3, forward: Vec3, math?: MathSource): CameraPose;
  wrapDegrees(degrees: number): number;
}

type Failure = (code: number) => Error;

export function mathPointer(arena: RawArena, math: MathSource | undefined, failure: Failure): number {
  if (!math) return pointerSlot(arena, 0);
  const source = ["stock", "table", "bundled"].indexOf(math.source ?? "stock");
  if (source < 0) throw failure(1);
  const out = arena.value("NtMath");
  setNativeField(arena, out, "NtMath", "source", source);
  return pointerSlot(arena, out);
}

function real(arena: RawArena, value: number): number {
  const out = arena.value("double");
  arena.setFloat64(out, value);
  return out;
}

export function deterministicMath(raw: RawAPI, failure: Failure): DeterministicMath {
  const unary = (name: string) => (x: number) => raw.withArena(arena => arena.float64(arena.call(name, real(arena, x))));
  const binary = (name: string) => (x: number, y: number) =>
    raw.withArena(arena => arena.float64(arena.call(name, real(arena, x), real(arena, y))));
  const degrees = (name: string) => (value: number, math?: MathSource) =>
    raw.withArena(arena => arena.float64(arena.call(name, mathPointer(arena, math ?? { source: "stock" }, failure),
      real(arena, value))));
  return Object.freeze({
    hash32: (value: number) => raw.withArena(arena => {
      const input = arena.value("uint32_t");
      if (!Number.isInteger(value) || value < 0 || value > 0xffffffff) throw new RangeError("Expected an unsigned 32-bit integer");
      arena.setUnsigned(input, 4, BigInt(value));
      return Number(arena.unsigned(arena.call("nt_hash32", input), 4));
    }),
    tableSin: unary("nt_table_sin"), tableCos: unary("nt_table_cos"), seriesSin: unary("nt_series_sin"),
    seriesCos: unary("nt_series_cos"), seriesExpNegative: unary("nt_series_exp_negative"),
    seriesPow: binary("nt_series_pow"), seriesPowUnit: binary("nt_series_pow_unit"), newtonSqrt: unary("nt_newton_sqrt"),
    sin: unary("nt_sin"), cos: unary("nt_cos"), tan: unary("nt_tan"), atan: unary("nt_atan"), atan2: binary("nt_atan2"),
    exp: unary("nt_exp"), expm1: unary("nt_expm1"), log: unary("nt_log"), log1p: unary("nt_log1p"), pow: binary("nt_pow"),
    cbrt: unary("nt_cbrt"), hypot: binary("nt_hypot"),
    sinDegrees: degrees("nt_math_sin"), cosDegrees: degrees("nt_math_cos"),
  });
}

function posePointer(arena: RawArena, pose: CameraPose): number {
  const type = "NtCameraPose", out = arena.value(type);
  writeVector(arena, field(arena, out, type, "position"), pose.position);
  for (const angle of ["yaw", "pitch", "roll"] as const) arena.setFloat64(field(arena, out, type, angle), pose[angle]);
  return out;
}

export function cameraPoses(raw: RawAPI, failure: Failure): CameraPoses {
  const spatial = () => {
    if (!raw.signature("nt_camera_pose_to_spatial")) throw failure(7);
  };
  return Object.freeze({
    cameraPoseBasis: (pose: CameraPose, math?: MathSource) => raw.withArena(arena => {
      spatial();
      const right = arena.value("NtVec3"), up = arena.value("NtVec3"), forward = arena.value("NtVec3");
      arena.result("nt_camera_pose_basis", pointerSlot(arena, posePointer(arena, pose)), mathPointer(arena, math, failure),
        pointerSlot(arena, right), pointerSlot(arena, up), pointerSlot(arena, forward));
      return { right: readVector(arena, right), up: readVector(arena, up), forward: readVector(arena, forward) };
    }),
    cameraPoseToSpatial: (pose: CameraPose, math?: MathSource) => raw.withArena(arena => {
      spatial();
      const type = "NtSpatialCamera", out = arena.value(type);
      arena.result("nt_camera_pose_to_spatial", pointerSlot(arena, posePointer(arena, pose)), mathPointer(arena, math, failure),
        pointerSlot(arena, out));
      const camera = { position: readVector(arena, field(arena, out, type, "position")),
        right: readVector(arena, field(arena, out, type, "right")), up: readVector(arena, field(arena, out, type, "up")),
        backward: readVector(arena, field(arena, out, type, "backward")) };
      const tolerance = arena.float64(field(arena, out, type, "tolerance"));
      return tolerance ? { ...camera, tolerance } : camera;
    }),
    cameraPoseOrient: (previous: CameraPose, right: Vec3, forward: Vec3, math?: MathSource) => raw.withArena(arena => {
      spatial();
      const type = "NtCameraPose", pose = posePointer(arena, previous);
      const vector = (value: Vec3) => {
        const out = arena.value("NtVec3");
        writeVector(arena, out, value);
        return out;
      };
      arena.result("nt_camera_pose_orient", pointerSlot(arena, pose), vector(right), vector(forward), mathPointer(arena, math, failure));
      return { position: readVector(arena, field(arena, pose, type, "position")), yaw: arena.float64(field(arena, pose, type, "yaw")),
        pitch: arena.float64(field(arena, pose, type, "pitch")), roll: arena.float64(field(arena, pose, type, "roll")) };
    }),
    wrapDegrees: (degrees: number) => raw.withArena(arena => {
      spatial();
      return arena.float64(arena.call("nt_camera_wrap_degrees", real(arena, degrees)));
    }),
  });
}
