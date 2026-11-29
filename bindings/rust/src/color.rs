//! Color conversion with the SDK's gamut and quantization rules.

use crate::{raw, status, Math, NativeError, Rgba};
use std::ptr;

pub use raw::NtColor as Color;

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
