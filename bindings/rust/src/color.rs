//! Color conversion with the SDK's gamut and quantization rules, and color
//! effects.

use crate::{raw, status, Math, NativeError, Rgba};
use std::ffi::CString;
use std::ptr;

pub use raw::NtColor as Color;
pub use raw::NtColorEffect as ColorEffect;

impl ColorEffect {
    /// One adjustment: `kind` is a `raw::NT_EFFECT_*` (invert, opacity,
    /// grayscale, exposure, contrast, gamma, posterize, threshold, hue,
    /// saturate or brightness) and `amount` its strength.
    pub const fn new(kind: raw::NtColorEffectKind, amount: f64) -> Self {
        Self { kind, amount }
    }
}

fn effects_ptr(effects: &[ColorEffect]) -> *const ColorEffect {
    if effects.is_empty() {
        ptr::null()
    } else {
        effects.as_ptr()
    }
}

/// The color after every effect, in order. An invalid list returns it as given.
pub fn apply_effects(color: Rgba, effects: &[ColorEffect]) -> Rgba {
    unsafe { raw::nt_rgba_apply_effects(color, effects_ptr(effects), effects.len()) }
}

/// Whether every amount is in its effect's range; an empty list is valid.
pub fn color_effects_valid(effects: &[ColorEffect]) -> bool {
    unsafe { raw::nt_color_effects_valid(effects_ptr(effects), effects.len()) }
}

/// The effect kind of a lowercase name (`"posterize"`, ...).
pub fn parse_color_effect(name: &str) -> Result<raw::NtColorEffectKind, NativeError> {
    let name =
        CString::new(name).map_err(|_| crate::native_error(raw::NT_RESULT_INVALID_ARGUMENT))?;
    let mut out = raw::NtColorEffectKind::default();
    status(unsafe { raw::nt_color_effect_parse(name.as_ptr(), &mut out) })?;
    Ok(out)
}

impl Color {
    /// An OKLCH color: lightness and chroma in the unit scale, hue in degrees.
    pub fn oklch(lightness: f64, chroma: f64, hue: f64) -> Self {
        Self {
            space: raw::NT_COLOR_OKLCH,
            channel: [lightness, chroma, hue, 0.],
            alpha: 1.,
        }
    }

    /// Convert to encoded sRGB bytes. `gamut` is a `raw::NT_GAMUT_*` policy,
    /// `rounding` a `raw::NT_QUANTIZE_*` rule, `chroma_steps` the bisection
    /// steps of `NT_GAMUT_REDUCE_CHROMA` (zero is 40) and `math` the
    /// elementary functions of the OKLCH hue (`None` is stock).
    pub fn to_rgba(
        &self,
        gamut: raw::NtGamutPolicy,
        rounding: raw::NtQuantize,
        chroma_steps: u8,
        math: Option<&Math>,
    ) -> Result<Rgba, NativeError> {
        let conversion = raw::NtRgbaConversion {
            gamut,
            rounding,
            chroma_steps,
            math: math.map_or(ptr::null(), ptr::from_ref),
        };
        let mut out = Rgba::default();
        status(unsafe { raw::nt_color_to_rgba_with(*self, conversion, &mut out) })?;
        Ok(out)
    }
}
