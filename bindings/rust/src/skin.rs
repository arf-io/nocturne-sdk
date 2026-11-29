//! Glyph skins: the glyphs, ramps, patterns, borders and control marks the
//! stock components draw with.
//!
//! Skins are plain values that copy with the options carrying them. A zero
//! field selects the component's stock look, so `Default::default()` of any
//! skin record always paints.

use crate::{bytes, raw};
use std::ffi::CString;

pub use raw::{
    NtBorderGlyphs as BorderGlyphs, NtControlMarks as ControlMarks, NtControlStyle as ControlStyle,
    NtGlyph as Glyph, NtGlyphPattern as GlyphPattern, NtGlyphRamp as GlyphRamp, NtMark as Mark,
};

/// The widest ramp and the longest pattern a skin carries.
pub const RAMP_STEPS: usize = raw::NT_GLYPH_RAMP_STEPS as usize;
pub const PATTERN_STEPS: usize = raw::NT_GLYPH_PATTERN_STEPS as usize;

impl Glyph {
    /// The empty glyph, which a skin field reads as "use the stock glyph".
    pub const EMPTY: Glyph = Glyph {
        utf8: [0; raw::NT_GLYPH_BYTES as usize],
        length: 0,
    };

    /// One single-column grapheme cluster. Empty text is the empty glyph;
    /// malformed, multi-cluster, wide, zero-width or oversized text is `None`.
    pub fn new(text: &str) -> Option<Glyph> {
        let glyph = unsafe { raw::nt_glyph_utf8(bytes(text)) };
        (glyph.length != 0 || text.is_empty()).then_some(glyph)
    }

    /// A glyph of one scalar value, or `None` for an unusable scalar.
    pub fn from_char(scalar: char) -> Option<Glyph> {
        let glyph = unsafe { raw::nt_glyph_scalar(u32::from(scalar)) };
        (glyph.length != 0).then_some(glyph)
    }

    pub fn is_empty(&self) -> bool {
        self.length == 0
    }

    /// True for the empty glyph and any glyph the constructors can return.
    pub fn is_valid(&self) -> bool {
        unsafe { raw::nt_glyph_valid(*self) }
    }

    pub fn as_str(&self) -> &str {
        let length = usize::from(self.length).min(self.utf8.len());
        // `nt_glyph_valid` guarantees UTF-8 for glyphs built by this module.
        let bytes = unsafe { std::slice::from_raw_parts(self.utf8.as_ptr().cast::<u8>(), length) };
        std::str::from_utf8(bytes).unwrap_or("")
    }
}

impl GlyphRamp {
    /// One of the SDK's ramps, such as `raw::NT_RAMP_BRAILLE_RIGHT`. An
    /// unknown kind returns the empty ramp, which selects the stock one.
    pub fn kind(kind: raw::NtGlyphRampKind) -> GlyphRamp {
        unsafe { raw::nt_glyph_ramp(kind) }
    }

    /// A ramp from its steps, first (untouched) to last (full). A ramp has
    /// two to `RAMP_STEPS` steps; each is a single-column glyph.
    pub fn new(steps: &[&str]) -> Option<GlyphRamp> {
        if steps.len() < 2 || steps.len() > RAMP_STEPS {
            return None;
        }
        let mut ramp = GlyphRamp::default();
        for (slot, step) in ramp.steps.iter_mut().zip(steps) {
            *slot = Glyph::new(step).filter(|glyph| !glyph.is_empty())?;
        }
        ramp.count = steps.len() as u8;
        Some(ramp)
    }

    pub fn steps(&self) -> impl Iterator<Item = &str> {
        self.steps[..usize::from(self.count).min(RAMP_STEPS)]
            .iter()
            .map(Glyph::as_str)
    }
}

impl GlyphPattern {
    /// A pattern of one glyph per scalar of `text`, at most `PATTERN_STEPS`.
    /// With a nonzero `step_us` it travels under full motion. Invalid or
    /// empty text is `None`.
    pub fn new(text: &str, step_us: u64) -> Option<GlyphPattern> {
        let text = CString::new(text).ok()?;
        let pattern = unsafe { raw::nt_glyph_pattern(text.as_ptr(), step_us) };
        (pattern.count != 0).then_some(pattern)
    }

    pub fn glyphs(&self) -> impl Iterator<Item = &str> {
        self.glyphs[..usize::from(self.count).min(PATTERN_STEPS)]
            .iter()
            .map(Glyph::as_str)
    }
}

impl BorderGlyphs {
    /// A preset such as `raw::NT_BORDER_ROUNDED`. An unknown style returns
    /// empty strokes, which select the stock ones.
    pub fn style(style: raw::NtBorderStyle) -> BorderGlyphs {
        unsafe { raw::nt_border_glyphs(style) }
    }
}

impl Mark {
    /// A short decoration of single-column scalars, possibly empty. Malformed,
    /// wide or oversized text is `None`.
    pub fn new(text: &str) -> Option<Mark> {
        let c_text = CString::new(text).ok()?;
        let mark = unsafe { raw::nt_mark_text(c_text.as_ptr()) };
        (mark.length != 0 || text.is_empty()).then_some(mark)
    }

    pub fn as_str(&self) -> &str {
        let length = usize::from(self.length).min(self.utf8.len());
        let bytes = unsafe { std::slice::from_raw_parts(self.utf8.as_ptr().cast::<u8>(), length) };
        std::str::from_utf8(bytes).unwrap_or("")
    }
}

impl ControlMarks {
    /// The stock ASCII marks, as a starting point to change.
    pub fn stock() -> ControlMarks {
        unsafe { raw::nt_control_marks_default() }
    }
}

impl ControlStyle {
    /// The stock control style: the stock palette and marks.
    pub fn stock() -> ControlStyle {
        unsafe { raw::nt_control_style_default() }
    }
}
