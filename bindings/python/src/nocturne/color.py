"""Color conversion with a deterministic math source, and color effects."""

from dataclasses import dataclass
from enum import IntEnum

from ._base import check
from ._bridge import Call
from ._values import rgba, rgba_tuple
from .numeric import Math
from .raw import ffi, lib


class ColorSpace(IntEnum):
    SRGB = lib.NT_COLOR_SRGB
    LINEAR_SRGB = lib.NT_COLOR_LINEAR_SRGB
    HSL = lib.NT_COLOR_HSL
    HSV = lib.NT_COLOR_HSV
    OKLAB = lib.NT_COLOR_OKLAB
    OKLCH = lib.NT_COLOR_OKLCH
    CMYK = lib.NT_COLOR_CMYK


class GamutPolicy(IntEnum):
    CLIP = lib.NT_GAMUT_CLIP
    REDUCE_CHROMA = lib.NT_GAMUT_REDUCE_CHROMA
    REJECT = lib.NT_GAMUT_REJECT


class Quantize(IntEnum):
    """ENCODED rounds each encoded channel to the nearest byte; LINEAR selects the byte whose decoded value
    is nearest in linear light."""

    ENCODED = lib.NT_QUANTIZE_ENCODED
    LINEAR = lib.NT_QUANTIZE_LINEAR


@dataclass(frozen=True)
class RgbaConversion:
    """How a color becomes bytes. A default record is `nt_color_to_rgba`'s rule; `chroma_steps` zero is 40."""

    gamut: int = GamutPolicy.CLIP
    rounding: int = Quantize.ENCODED
    chroma_steps: int = 0
    math: Math | None = None


def to_rgba(space, channels, alpha=1.0, conversion=RgbaConversion()):
    """The RGBA8 of a color given as a space and its channels (`nt_color_to_rgba_with`)."""
    call, keep = Call(), []
    color = ffi.new("NtColor *", {"space": space, "channel": list(channels) + [0.0] * (4 - len(channels)),
                                  "alpha": alpha})
    math = conversion.math._native(call, keep) if conversion.math is not None else ffi.NULL
    out = ffi.new("NtRgba *")
    call._finish(lib.nt_color_to_rgba_with(color[0], {"gamut": conversion.gamut, "rounding": conversion.rounding,
                                                      "chroma_steps": conversion.chroma_steps, "math": math}, out))
    return rgba_tuple(out)


def oklch(lightness, chroma, hue, alpha=1.0, conversion=RgbaConversion()):
    return to_rgba(ColorSpace.OKLCH, (lightness, chroma, hue), alpha, conversion)


class ColorEffectKind(IntEnum):
    """INVERT, OPACITY, GRAYSCALE and THRESHOLD take 0 to 1; EXPOSURE is in stops; CONTRAST, SATURATE and
    BRIGHTNESS are not negative (1 is unchanged); GAMMA is positive; POSTERIZE is 2 to 256 levels; HUE is degrees
    in OKLCH. Only OPACITY changes alpha."""

    INVERT = lib.NT_EFFECT_INVERT
    OPACITY = lib.NT_EFFECT_OPACITY
    GRAYSCALE = lib.NT_EFFECT_GRAYSCALE
    EXPOSURE = lib.NT_EFFECT_EXPOSURE
    CONTRAST = lib.NT_EFFECT_CONTRAST
    GAMMA = lib.NT_EFFECT_GAMMA
    POSTERIZE = lib.NT_EFFECT_POSTERIZE
    THRESHOLD = lib.NT_EFFECT_THRESHOLD
    HUE = lib.NT_EFFECT_HUE
    SATURATE = lib.NT_EFFECT_SATURATE
    BRIGHTNESS = lib.NT_EFFECT_BRIGHTNESS


@dataclass(frozen=True)
class ColorEffect:
    """One adjustment of a color; a list applies in order."""

    kind: int
    amount: float = 1.0


def effects_array(effects, keep):
    """A kept NtColorEffect[] for a list of `ColorEffect` (NULL when empty) and its count."""
    if not effects:
        return ffi.NULL, 0
    native = ffi.new("NtColorEffect[]", [{"kind": e.kind, "amount": e.amount} for e in effects])
    keep.append(native)
    return native, len(effects)


def apply_effects(color, effects):
    """The color after every effect in order (`nt_rgba_apply_effects`); an invalid list returns it unchanged."""
    keep = []
    native, count = effects_array(effects, keep)
    return rgba_tuple(lib.nt_rgba_apply_effects(rgba(color), native, count))


def color_effects_valid(effects):
    keep = []
    native, count = effects_array(effects, keep)
    return bool(lib.nt_color_effects_valid(native, count))


def parse_color_effect(name):
    """The `ColorEffectKind` of a lowercase name; an unknown name raises `NativeError`."""
    out = ffi.new("NtColorEffectKind *")
    check(lib.nt_color_effect_parse(name.encode("ascii"), out))
    return ColorEffectKind(out[0])


def nearest_encoded(palette, color):
    """The index in `palette` of the color nearest by squared encoded-sRGB distance (ties: lowest index)."""
    colors = ffi.new("NtRgba[]", [rgba(c) for c in palette])
    index = ffi.new("size_t *")
    check(lib.nt_palette_nearest_encoded({"colors": colors, "count": len(palette)}, rgba(color), index))
    return int(index[0])
