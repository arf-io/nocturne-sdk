package nocturne

/*
#include <nocturne/color.h>
#include <nocturne/frame.h>
#include <nocturne/numeric.h>

extern NtResult nocturneGoFrameColor(uintptr_t handle, NtFrameColor *color, NtRgba *out);

static NtResult go_frame_color(void *user, const NtFrameColor *color, NtRgba *out)
{
    return nocturneGoFrameColor((uintptr_t)user, (NtFrameColor *)color, out);
}

static NtResult go_frame_map_colors(NtFrame *frame, uintptr_t handle)
{
    return nt_frame_map_colors(frame, go_frame_color, (void *)handle);
}
*/
import "C"

import (
	"runtime/cgo"
)

// Hash32 is the stable lowbias32 avalanche, a bijection on 32 bits.
func Hash32(value uint32) uint32 { return uint32(C.nt_hash32(C.uint32_t(value))) }

// TableSin and TableCos read the SDK's 4096-segment sine table in degrees.
func TableSin(degrees float64) float64 { return float64(C.nt_table_sin(C.double(degrees))) }
func TableCos(degrees float64) float64 { return float64(C.nt_table_cos(C.double(degrees))) }

// Series functions evaluate fixed Taylor and Newton forms with no libm call.
func SeriesSin(radians float64) float64 { return float64(C.nt_series_sin(C.double(radians))) }
func SeriesCos(radians float64) float64 { return float64(C.nt_series_cos(C.double(radians))) }
func SeriesExpNegative(x float64) float64 {
	return float64(C.nt_series_exp_negative(C.double(x)))
}
func SeriesPow(x, power float64) float64 {
	return float64(C.nt_series_pow(C.double(x), C.double(power)))
}
func SeriesPowUnit(x, power float64) float64 {
	return float64(C.nt_series_pow_unit(C.double(x), C.double(power)))
}
func NewtonSqrt(x float64) float64 { return float64(C.nt_newton_sqrt(C.double(x))) }

type bundledMath struct{}

// Bundled evaluates the transcendental functions bundled from fdlibm, which
// give the same bits on every platform.
var Bundled bundledMath

func (bundledMath) Sin(x float64) float64      { return float64(C.nt_sin(C.double(x))) }
func (bundledMath) Cos(x float64) float64      { return float64(C.nt_cos(C.double(x))) }
func (bundledMath) Tan(x float64) float64      { return float64(C.nt_tan(C.double(x))) }
func (bundledMath) Atan(x float64) float64     { return float64(C.nt_atan(C.double(x))) }
func (bundledMath) Atan2(y, x float64) float64 { return float64(C.nt_atan2(C.double(y), C.double(x))) }
func (bundledMath) Exp(x float64) float64      { return float64(C.nt_exp(C.double(x))) }
func (bundledMath) Expm1(x float64) float64    { return float64(C.nt_expm1(C.double(x))) }
func (bundledMath) Log(x float64) float64      { return float64(C.nt_log(C.double(x))) }
func (bundledMath) Log1p(x float64) float64    { return float64(C.nt_log1p(C.double(x))) }
func (bundledMath) Pow(x, y float64) float64   { return float64(C.nt_pow(C.double(x), C.double(y))) }
func (bundledMath) Cbrt(x float64) float64     { return float64(C.nt_cbrt(C.double(x))) }
func (bundledMath) Hypot(x, y float64) float64 { return float64(C.nt_hypot(C.double(x), C.double(y))) }

type MathSource uint32

const (
	MathStock   MathSource = C.NT_MATH_STOCK
	MathTable   MathSource = C.NT_MATH_TABLE
	MathBundled MathSource = C.NT_MATH_BUNDLED
)

type AngleUnit uint32

const (
	AngleDegrees AngleUnit = C.NT_ANGLE_DEGREES
	AngleRadians AngleUnit = C.NT_ANGLE_RADIANS
)

// Math selects the source of the elementary functions a component evaluates
// (colour conversion, eased tracks, camera rigs, graph layouts, waves). The
// zero value is each component's stock. Replacing individual members with
// custom functions is reachable through NativeAPI.
type Math struct {
	Source MathSource
	Unit   AngleUnit
}

func (math Math) native() C.NtMath {
	return C.NtMath{source: C.NtMathSource(math.Source), unit: C.NtAngleUnit(math.Unit)}
}

// nativeMath stores the record in arena memory for records that borrow it.
func (math *Math) nativeIn(arena *RawArena) (*C.NtMath, error) {
	if math == nil {
		return nil, nil
	}
	record, err := nativeSlice[C.NtMath](arena, 1)
	if err != nil {
		return nil, err
	}
	record[0] = math.native()
	return &record[0], nil
}

func (math Math) Valid() bool {
	native := math.native()
	return bool(C.nt_math_valid(&native))
}

// Sin and Cos take degrees, with the C library as stock.
func (math Math) Sin(degrees float64) float64 {
	native := math.native()
	return float64(C.nt_math_sin(&native, C.double(degrees)))
}

func (math Math) Cos(degrees float64) float64 {
	native := math.native()
	return float64(C.nt_math_cos(&native, C.double(degrees)))
}

// Quantize selects how a color becomes bytes.
type Quantize uint32

const (
	QuantizeEncoded Quantize = C.NT_QUANTIZE_ENCODED
	QuantizeLinear  Quantize = C.NT_QUANTIZE_LINEAR
)

// RGBAConversion is how a color becomes bytes. The zero value is
// PaintColor.RGBA's rule with GamutClip. Zero ChromaSteps is 40.
type RGBAConversion struct {
	Gamut       GamutPolicy
	Rounding    Quantize
	ChromaSteps uint8
	Math        *Math
}

func (conversion RGBAConversion) native(arena *RawArena) (C.NtRgbaConversion, error) {
	math, err := conversion.Math.nativeIn(arena)
	return C.NtRgbaConversion{gamut: C.NtGamutPolicy(conversion.Gamut), rounding: C.NtQuantize(conversion.Rounding),
		chroma_steps: C.uint8_t(conversion.ChromaSteps), math: math}, err
}

// RGBAWith converts by an explicit rule.
func (color PaintColor) RGBAWith(conversion RGBAConversion) (Color, error) {
	var arena RawArena
	defer arena.close()
	native, err := conversion.native(&arena)
	if err != nil {
		return Color{}, err
	}
	var out C.NtRgba
	status := C.nt_color_to_rgba_with(color.native(), native, &out)
	return colorFromNative(out), check(status)
}

// RotateHue rotates by finite degrees in HSL or OKLCH, keeping alpha.
func RotateHue(color Color, degrees float64, space ColorSpace, gamut GamutPolicy, quantize Quantize) (Color, error) {
	var out C.NtRgba
	status := C.nt_rgba_rotate_hue(color.native(), C.double(degrees), C.NtColorSpace(space), C.NtGamutPolicy(gamut),
		C.NtQuantize(quantize), &out)
	return colorFromNative(out), check(status)
}

// NearestEncoded is the nearest entry by squared distance between encoded
// bytes, alpha ignored; ties select the lowest index.
func (palette Palette) NearestEncoded(color Color) (uint, error) {
	var arena RawArena
	defer arena.close()
	native, err := palette.native(&arena)
	if err != nil {
		return 0, err
	}
	var out C.size_t
	status := C.nt_palette_nearest_encoded(native, color.native(), &out)
	return uint(out), check(status)
}

// FrameColor is one color of a finished frame offered to a color map.
type FrameColor struct {
	Cell       Point
	Foreground bool
	Color      Color
}

// MapColors rewrites the foreground of every glyph and the background of
// every cell. A callback failure leaves the frame as it was.
func (frame *OffscreenFrame) MapColors(mapping func(FrameColor) (Color, error)) error {
	if mapping == nil {
		return InvalidArgument
	}
	owner := &callOwner{}
	err := frame.call(func(native *C.NtFrame) C.NtResult {
		handle := cgo.NewHandle(&callbackTarget{owner: owner, phase: "color map", call: mapping})
		defer handle.Delete()
		return C.go_frame_map_colors(native, C.uintptr_t(handle))
	})
	return owner.result(err)
}

//export nocturneGoFrameColor
func nocturneGoFrameColor(handle C.uintptr_t, color *C.NtFrameColor, out *C.NtRgba) C.NtResult {
	target := callbackFrom(handle)
	mapping := target.call.(func(FrameColor) (Color, error))
	return target.run(func() error {
		mapped, err := mapping(FrameColor{Cell: pointFromNative(color.cell), Foreground: bool(color.foreground),
			Color: colorFromNative(color.color)})
		if err == nil {
			*out = mapped.native()
		}
		return err
	})
}
