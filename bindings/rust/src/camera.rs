//! Camera poses, rigs and flight plans, and backdrop layers painted from
//! fields. Available with the `spatial` feature.

use crate::component::{callback, resolve, CallbackFailures, CallbackPhase};
use crate::spatial::SpatialCamera;
use crate::Vec3;
use crate::{raw, status, FrameMut, Math, NativeError, Rgba, Size};
use std::cell::RefCell;
use std::ffi::c_void;
use std::ptr;
use std::rc::Rc;

pub use raw::{
    NtBackdropSample as BackdropSample, NtBackdropView as BackdropRawView,
    NtCameraAxis as CameraAxis, NtCameraLimits as CameraLimits, NtCameraPose as CameraPose,
    NtCameraRigInput as CameraRigInput, NtFlightOrbit as FlightOrbit, NtFlightStep as FlightStep,
};

fn math_ptr(math: Option<&Math>) -> *const raw::NtMath {
    math.map_or(ptr::null(), ptr::from_ref)
}

/// `degrees` wrapped into `[-180, 180)`.
pub fn wrap_degrees(degrees: f64) -> f64 {
    unsafe { raw::nt_camera_wrap_degrees(degrees) }
}

impl CameraPose {
    /// The right, up and forward unit vectors of the pose. `math` selects the
    /// elementary functions; `None` is the stock.
    pub fn basis(&self, math: Option<&Math>) -> Result<(Vec3, Vec3, Vec3), NativeError> {
        let (mut right, mut up, mut forward) = Default::default();
        status(unsafe {
            raw::nt_camera_pose_basis(self, math_ptr(math), &mut right, &mut up, &mut forward)
        })?;
        Ok((right, up, forward))
    }

    /// The pose as a spatial camera.
    pub fn to_spatial(&self, math: Option<&Math>) -> Result<SpatialCamera, NativeError> {
        let mut out = SpatialCamera::default();
        status(unsafe { raw::nt_camera_pose_to_spatial(self, math_ptr(math), &mut out) })?;
        Ok(out)
    }

    /// Set the angles that give this pose the `right` and `forward` axes.
    pub fn orient(
        &mut self,
        right: Vec3,
        forward: Vec3,
        math: Option<&Math>,
    ) -> Result<(), NativeError> {
        status(unsafe { raw::nt_camera_pose_orient(self, right, forward, math_ptr(math)) })
    }

    /// Ease toward a target pose over `seconds` at `rate`.
    pub fn damp(
        &self,
        target: &CameraPose,
        rate: f64,
        seconds: f64,
    ) -> Result<CameraPose, NativeError> {
        let mut out = CameraPose::default();
        status(unsafe { raw::nt_camera_pose_damp(self, target, rate, seconds, &mut out) })?;
        Ok(out)
    }

    /// Turn by yaw and pitch degrees, orbiting `turn.target` when `turn.orbit`.
    pub fn turn(
        &mut self,
        turn: &raw::NtCameraTurn,
        yaw: f64,
        pitch: f64,
        math: Option<&Math>,
    ) -> Result<(), NativeError> {
        status(unsafe { raw::nt_camera_turn(self, turn, yaw, pitch, math_ptr(math)) })
    }

    /// Move in the pose's local axes, carrying `target` along when given.
    pub fn move_local(
        &mut self,
        local: Vec3,
        target: Option<&mut Vec3>,
        math: Option<&Math>,
    ) -> Result<(), NativeError> {
        status(unsafe {
            raw::nt_camera_move(
                self,
                local,
                target.map_or(ptr::null_mut(), ptr::from_mut),
                math_ptr(math),
            )
        })
    }

    /// Move toward or away from a target, clamped to a distance range.
    pub fn dolly(
        &mut self,
        target: Vec3,
        units: f64,
        min_distance: f64,
        max_distance: f64,
        math: Option<&Math>,
    ) -> Result<(), NativeError> {
        status(unsafe {
            raw::nt_camera_dolly(
                self,
                target,
                units,
                min_distance,
                max_distance,
                math_ptr(math),
            )
        })
    }

    /// Frame a set of points in a view of `width` by `height` at a field of
    /// view, returning the target the pose looks at.
    pub fn fit(
        &mut self,
        points: &[Vec3],
        fov_degrees: f64,
        (width, height): (f64, f64),
        padding: f64,
        min_distance: f64,
        math: Option<&Math>,
    ) -> Result<Vec3, NativeError> {
        let fit = raw::NtCameraFit {
            points: points.as_ptr(),
            count: points.len(),
            fov_degrees,
            width,
            height,
            padding,
            min_distance,
        };
        let mut target = Vec3::default();
        status(unsafe { raw::nt_camera_fit(self, &fit, &mut target, math_ptr(math)) })?;
        Ok(target)
    }
}

/// A camera rig: orbit, head, dolly, crane, chase or spacecraft input mapping
/// over a body pose.
#[derive(Clone, Copy)]
pub struct CameraRig(raw::NtCameraRig);

impl CameraRig {
    /// A rig of `raw::NT_CAMERA_RIG_ORBIT` and the other kinds, initialized for a body.
    pub fn new(kind: raw::NtCameraRigKind, body: &CameraPose) -> Result<Self, NativeError> {
        let mut rig = raw::NtCameraRig::default();
        status(unsafe { raw::nt_camera_rig_init(kind, body, &mut rig) })?;
        Ok(Self(rig))
    }

    /// The native record, to change its mode, axes, limits and anchor.
    pub fn record(&mut self) -> &mut raw::NtCameraRig {
        &mut self.0
    }

    /// Apply input to the body pose by the rig's axes.
    pub fn input(
        &mut self,
        input: &CameraRigInput,
        body: &mut CameraPose,
        math: Option<&Math>,
    ) -> Result<(), NativeError> {
        // A post-process hook of the record is a raw C hook, as set by the caller.
        status(unsafe { raw::nt_camera_rig_input(&mut self.0, input, body, math_ptr(math)) })
    }

    /// The camera the rig composes from a body pose and a target.
    pub fn compose(
        &self,
        body: &CameraPose,
        target: Vec3,
        math: Option<&Math>,
    ) -> Result<CameraPose, NativeError> {
        let mut out = CameraPose::default();
        status(unsafe {
            raw::nt_camera_rig_compose(&self.0, body, target, math_ptr(math), &mut out)
        })?;
        Ok(out)
    }

    /// Place a crane's pivot and boom, updating the body.
    pub fn set_crane(
        &mut self,
        pivot: Vec3,
        boom: Vec3,
        body: &mut CameraPose,
    ) -> Result<(), NativeError> {
        status(unsafe { raw::nt_camera_rig_set_crane(&mut self.0, pivot, boom, body) })
    }

    /// Attach the rig to a target, optionally keeping the current offset.
    pub fn attach(
        &mut self,
        target: Vec3,
        keep_offset: bool,
        body: &mut CameraPose,
    ) -> Result<(), NativeError> {
        status(unsafe { raw::nt_camera_rig_attach(&mut self.0, target, keep_offset, body) })
    }
}

/// A flight plan over steps, a constant cruise or an orbit.
pub struct FlightPlan<'a> {
    /// The native plan; its `steps` pointer is set from `steps`.
    pub plan: raw::NtFlightPlan,
    pub steps: &'a [FlightStep],
}

impl FlightPlan<'_> {
    pub fn new(kind: raw::NtFlightPlanKind, origin: CameraPose) -> Self {
        Self {
            plan: raw::NtFlightPlan {
                kind,
                origin,
                ..Default::default()
            },
            steps: &[],
        }
    }

    fn native(&self) -> raw::NtFlightPlan {
        let mut plan = self.plan;
        plan.steps = self.steps.as_ptr();
        plan.step_count = self.steps.len();
        plan
    }

    /// The pose `elapsed_us` into the plan.
    pub fn pose(&self, elapsed_us: u64, math: Option<&Math>) -> Result<CameraPose, NativeError> {
        let plan = self.native();
        let mut out = CameraPose::default();
        status(unsafe { raw::nt_flight_pose(&plan, elapsed_us, math_ptr(math), &mut out) })?;
        Ok(out)
    }

    /// The plan's duration in microseconds.
    pub fn duration(&self) -> Result<u64, NativeError> {
        let plan = self.native();
        let mut out = 0;
        status(unsafe { raw::nt_flight_duration(&plan, &mut out) })?;
        Ok(out)
    }
}

/// Where a backdrop is seen from and how large it is.
#[derive(Clone, Copy, Debug)]
pub struct BackdropView {
    pub size: Size,
    pub time: u64,
    pub background: Rgba,
    pub camera: CameraPose,
    pub fov_degrees: f64,
    pub near_depth: f64,
    pub far_depth: f64,
}

impl BackdropView {
    fn native(&self) -> raw::NtBackdropView {
        raw::NtBackdropView {
            size: self.size,
            time: self.time,
            background: self.background,
            camera: self.camera,
            fov_degrees: self.fov_degrees,
            near_depth: self.near_depth,
            far_depth: self.far_depth,
            ..Default::default()
        }
    }
}

/// A scalar field over the view: the value at a sample, in cells.
pub type FieldScalarFn = dyn FnMut(&BackdropRawView, BackdropSample) -> Result<f64, NativeError>;
/// The color of a scalar.
pub type FieldColorFn = dyn FnMut(&BackdropRawView, f64) -> Result<Rgba, NativeError>;
/// The raise threshold of dot 0..8 of the cell at (x, y).
pub type FieldThresholdFn = dyn FnMut(i32, i32, u32) -> Result<f64, NativeError>;

/// A field layer: a scalar and its color over the view, reduced to cells by
/// a grid and a sampling rule.
pub struct FieldLayer {
    /// `raw::NT_BACKDROP_SAMPLES`, `NT_BACKDROP_HALF`, `NT_BACKDROP_VERTICAL`,
    /// `NT_BACKDROP_CELL` or `NT_BACKDROP_DITHER`.
    pub grid: raw::NtBackdropGrid,
    pub sampling: raw::NtSamplingMode,
    pub average: raw::NtSampleAverage,
    pub background: Rgba,
    scalar: Box<FieldScalarFn>,
    color: Box<FieldColorFn>,
    threshold: Option<Box<FieldThresholdFn>>,
}

impl FieldLayer {
    pub fn new(
        scalar: impl FnMut(&BackdropRawView, BackdropSample) -> Result<f64, NativeError> + 'static,
        color: impl FnMut(&BackdropRawView, f64) -> Result<Rgba, NativeError> + 'static,
    ) -> Self {
        Self {
            grid: raw::NT_BACKDROP_SAMPLES,
            sampling: raw::NT_SAMPLE_CELL,
            average: raw::NT_AVERAGE_LINEAR,
            background: Rgba::default(),
            scalar: Box::new(scalar),
            color: Box::new(color),
            threshold: None,
        }
    }

    /// The per-dot threshold of the dither and braille grids.
    pub fn threshold(
        mut self,
        threshold: impl FnMut(i32, i32, u32) -> Result<f64, NativeError> + 'static,
    ) -> Self {
        self.threshold = Some(Box::new(threshold));
        self
    }
}

struct FieldState {
    layer: FieldLayer,
    failures: CallbackFailures,
}

unsafe extern "C" fn field_scalar(
    user: *mut c_void,
    view: *const raw::NtBackdropView,
    sample: raw::NtBackdropSample,
    out: *mut f64,
) -> raw::NtResult {
    let state = unsafe { &mut *user.cast::<FieldState>() };
    let failures = state.failures.clone();
    callback(&failures, CallbackPhase::Hook, || {
        unsafe { *out = (state.layer.scalar)(&*view, sample)? };
        Ok(())
    })
}

unsafe extern "C" fn field_color(
    user: *mut c_void,
    view: *const raw::NtBackdropView,
    scalar: f64,
    out: *mut raw::NtRgba,
) -> raw::NtResult {
    let state = unsafe { &mut *user.cast::<FieldState>() };
    let failures = state.failures.clone();
    callback(&failures, CallbackPhase::Hook, || {
        unsafe { *out = (state.layer.color)(&*view, scalar)? };
        Ok(())
    })
}

unsafe extern "C" fn field_threshold(
    user: *mut c_void,
    x: i32,
    y: i32,
    dot: u32,
    out: *mut f64,
) -> raw::NtResult {
    let state = unsafe { &mut *user.cast::<FieldState>() };
    let failures = state.failures.clone();
    callback(&failures, CallbackPhase::Hook, || {
        if let Some(threshold) = state.layer.threshold.as_mut() {
            unsafe { *out = threshold(x, y, dot)? };
        }
        Ok(())
    })
}

/// Render one field layer over a view into a frame of the view's size.
pub fn render_field(
    layer: FieldLayer,
    view: &BackdropView,
    frame: &mut FrameMut<'_>,
) -> Result<(), NativeError> {
    let failures: CallbackFailures = Rc::new(RefCell::new(Vec::new()));
    let mut state = Box::new(FieldState {
        layer,
        failures: failures.clone(),
    });
    let user: *mut c_void = ptr::from_mut(&mut *state).cast();
    let mut native = raw::NtBackdropLayer {
        kind: raw::NT_BACKDROP_LAYER_FIELD,
        ..Default::default()
    };
    native.field = raw::NtBackdropField {
        scalar: Some(field_scalar),
        color: Some(field_color),
        threshold: state
            .layer
            .threshold
            .is_some()
            .then_some(field_threshold as _),
        contrast: None,
        user,
        grid: state.layer.grid,
        sampling: state.layer.sampling,
        average: state.layer.average,
        background: state.layer.background,
    };
    let view = view.native();
    let result = unsafe { raw::nt_backdrop_render(&native, 1, &view, frame.raw()) };
    resolve(&failures, result)
}
