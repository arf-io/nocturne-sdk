"""Blend modes and Porter-Duff compositing options."""

from dataclasses import dataclass

from ._base import check
from ._values import rgba, rgba_tuple
from .raw import ffi, lib

def parse_blend_mode(name):
    out = ffi.new("NtBlendMode *")
    check(lib.nt_blend_mode_parse(name.encode("ascii"), out))
    return int(out[0])


def parse_composite_operator(name):
    out = ffi.new("NtCompositeOperator *")
    check(lib.nt_composite_operator_parse(name.encode("ascii"), out))
    return int(out[0])


@dataclass(frozen=True)
class Composite:
    """How a color joins the color behind it: blend mode, Porter-Duff operator and the space it mixes in.

    All fields are the native enumerators (`lib.NT_BLEND_*`, `lib.NT_COMPOSITE_*`, `lib.NT_COLOR_*`)."""

    blend: int = lib.NT_BLEND_NORMAL
    operation: int = lib.NT_COMPOSITE_SOURCE_OVER
    space: int = lib.NT_COLOR_LINEAR_SRGB
    gamut: int = 0
    hue: int = 0
    seed: int = 0
    sample_index: int = 0

    def _native(self, keep):
        native = ffi.new("NtCompositeOptions *", {
            "blend": self.blend, "operation": self.operation, "space": self.space, "gamut": self.gamut,
            "hue": self.hue, "seed": self.seed, "sample_index": self.sample_index})
        keep.append(native)
        return native


def composite_rgba(backdrop, source, options=None):
    """The straight RGBA8 of `source` composited over `backdrop` (nt_rgba_composite)."""
    keep = []
    out = ffi.new("NtRgba *")
    check(lib.nt_rgba_composite(rgba(backdrop), rgba(source), options._native(keep) if options else ffi.NULL,
                                out))
    return rgba_tuple(out)
