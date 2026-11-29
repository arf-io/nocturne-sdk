package main

import (
	"bufio"
	"fmt"
	"os"
	"unicode/utf8"

	nocturne "github.com/arf-io/nocturne-sdk/bindings/go/v2"
)

// runHeadless plays the exhibit on an exact clock with no terminal. Frame k
// (k = 0, 1, ...) is fed, advanced and rendered at k * 1000000 / fps
// microseconds, rounded, while that time is within seconds; the last frame is
// written to dump when dump is not empty.
func runHeadless(e *exhibit, size nocturne.Size, fps, seconds float64, dump string) error {
	end := uint64(seconds*1e6 + 0.5)
	for k := 0; ; k++ {
		now := uint64(float64(k)*1e6/fps + 0.5)
		if now > end {
			break
		}
		if err := e.advance(now, size); err != nil {
			return err
		}
	}
	if dump == "" {
		return nil
	}
	return dumpFrame(e.frame, nocturne.Color{Alpha: 255}, dump)
}

// over composites above onto below, in whole bytes as nk_over does.
func over(below, above nocturne.Color) nocturne.Color {
	if above.Alpha == 255 {
		return above
	}
	if above.Alpha == 0 {
		return below
	}
	a := int(above.Alpha)
	mix := func(b, f uint8) uint8 { return uint8((int(b)*(255-a) + int(f)*a + 127) / 255) }
	return nocturne.Color{
		Red:   mix(below.Red, above.Red),
		Green: mix(below.Green, above.Green),
		Blue:  mix(below.Blue, above.Blue),
		Alpha: uint8(int(below.Alpha) + (255-int(below.Alpha))*a/255),
	}
}

func packRGB(c nocturne.Color) uint32 {
	return uint32(c.Red)<<16 | uint32(c.Green)<<8 | uint32(c.Blue)
}

// dumpFrame writes one line per cell, "x y scalar fg bg lead", in decimal,
// the format of nk_dump_frame: colours flattened over an opaque matte, a cell
// with no visible glyph is scalar 32, a continuation cell has lead 0.
func dumpFrame(frame nocturne.SceneFrame, matte nocturne.Color, path string) error {
	size, err := frame.Size()
	if err != nil {
		return err
	}
	file, err := os.Create(path)
	if err != nil {
		return err
	}
	out := bufio.NewWriter(file)
	matte.Alpha = 255
	for y := uint32(0); y < size.Rows; y++ {
		for x := uint32(0); x < size.Columns; x++ {
			at := nocturne.Point{X: int32(x), Y: int32(y)}
			cell, err := frame.Cell(at)
			if err != nil {
				continue
			}
			bg := over(matte, cell.Style.Background)
			scalar := rune(0x20)
			lead := cell.Lead == at
			if cell.Glyph != "" && cell.Style.Foreground.Alpha != 0 && lead {
				scalar, _ = utf8.DecodeRuneInString(cell.Glyph)
			}
			leadFlag := 0
			if lead {
				leadFlag = 1
			}
			fmt.Fprintf(out, "%d %d %d %d %d %d\n", x, y, scalar, packRGB(over(bg, cell.Style.Foreground)), packRGB(bg), leadFlag)
		}
	}
	if err := out.Flush(); err != nil {
		file.Close()
		return err
	}
	return file.Close()
}
