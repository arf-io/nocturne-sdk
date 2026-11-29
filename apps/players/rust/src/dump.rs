//! The frame dump the players compare: `nk_dump_frame` of apps/kit/nk_app.c.
//! One line per cell, `x y scalar fg bg lead`, in decimal, with the colours
//! flattened over an opaque matte.
use nocturne::{raw, Point, Rgba};
use std::fs::File;
use std::io::{self, BufWriter, Write};

/// `nk_over`: `above` composited over `below`.
fn over(below: Rgba, above: Rgba) -> Rgba {
    if above.alpha == 255 {
        return above;
    }
    if above.alpha == 0 {
        return below;
    }
    let a = u32::from(above.alpha);
    let mix = |below: u8, above: u8| {
        ((u32::from(below) * (255 - a) + u32::from(above) * a + 127) / 255) as u8
    };
    Rgba {
        red: mix(below.red, above.red),
        green: mix(below.green, above.green),
        blue: mix(below.blue, above.blue),
        alpha: (u32::from(below.alpha) + (255 - u32::from(below.alpha)) * a / 255) as u8,
    }
}

fn packed(color: Rgba) -> u32 {
    u32::from(color.red) << 16 | u32::from(color.green) << 8 | u32::from(color.blue)
}

/// Write `frame` to `path`.
///
/// # Safety
/// `frame` must be a live frame, or null.
pub unsafe fn dump_frame(frame: *const raw::NtFrame, matte: Rgba, path: &str) -> io::Result<()> {
    if frame.is_null() {
        return Err(io::Error::other("no frame to dump"));
    }
    let mut out = BufWriter::new(File::create(path)?);
    let matte = Rgba {
        alpha: 255,
        ..matte
    };
    let size = unsafe { raw::nt_frame_size(frame) };
    for y in 0..size.rows as i32 {
        for x in 0..size.columns as i32 {
            let at = Point { x, y };
            let mut cell = raw::NtCellView::default();
            if unsafe { raw::nt_frame_cell(frame, at, &mut cell) } != raw::NT_RESULT_OK {
                continue;
            }
            let mut background = raw::NtCellBackground::default();
            let _ = unsafe { raw::nt_frame_background(frame, at, &mut background) };
            let bg = over(matte, background.color);
            let lead = cell.lead == at;
            let mut scalar = 0x20;
            if cell.glyph.count != 0 && cell.style.foreground.alpha != 0 && lead {
                let bytes = unsafe {
                    std::slice::from_raw_parts(cell.glyph.data.cast::<u8>(), cell.glyph.count)
                };
                if let Some(first) = std::str::from_utf8(bytes)
                    .ok()
                    .and_then(|glyph| glyph.chars().next())
                {
                    scalar = u32::from(first);
                }
            }
            writeln!(
                out,
                "{x} {y} {scalar} {} {} {}",
                packed(over(bg, cell.style.foreground)),
                packed(bg),
                u8::from(lead)
            )?;
        }
    }
    out.flush()
}
