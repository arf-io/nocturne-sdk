package main

import (
	"testing"

	nocturne "github.com/arf-io/nocturne-sdk/bindings/go/v2"
)

// decode runs raw terminal bytes through the SDK's input decoder, as the
// player does, and returns the events in order.
func decode(t *testing.T, raw string) []nocturne.Input {
	t.Helper()
	options := nocturne.DefaultInputDecoderOptions()
	decoder, err := nocturne.NewInputDecoder(&options)
	if err != nil {
		t.Fatal(err)
	}
	defer decoder.Close()
	var events []nocturne.Input
	bytes := []byte(raw)
	for offset, now := 0, uint64(1000); ; {
		result, err := decoder.Read(bytes[offset:], now)
		if err != nil {
			t.Fatal(err)
		}
		offset += result.Consumed
		if result.Status == nocturne.InputReady {
			events = append(events, result.Input)
		} else if offset >= len(bytes) {
			break
		}
	}
	return events
}

func TestQuitKeys(t *testing.T) {
	for _, raw := range []string{"\x11", "\x03"} {
		events := decode(t, raw)
		if len(events) != 1 || !isQuit(events[0]) {
			t.Errorf("%q decoded to %+v, want one quit key", raw, events)
		}
	}
	for _, raw := range []string{"q", "c", "x", "\x1b[A"} {
		for _, event := range decode(t, raw) {
			if isQuit(event) {
				t.Errorf("%q must not quit: %+v", raw, event)
			}
		}
	}
}

func TestPointerWheelPasteAndFocusLossAreDecoded(t *testing.T) {
	events := decode(t, "\x1b[<0;30;10M\x1b[<0;30;10m\x1b[<35;40;12M\x1b[<64;5;6M\x1b[200~pasted\x1b[201~\x1b[I\x1b[O")
	var kinds []nocturne.EventKind
	for _, event := range events {
		kinds = append(kinds, event.Kind)
	}
	// The decoder emits no event for focus gain and a host cancel for focus loss.
	want := []nocturne.EventKind{nocturne.PointerDownEvent, nocturne.PointerUpEvent, nocturne.PointerMoveEvent,
		nocturne.WheelEvent, nocturne.PasteEvent, nocturne.HostCancelEvent}
	if len(kinds) != len(want) {
		t.Fatalf("decoded %v, want %v", kinds, want)
	}
	for i := range want {
		if kinds[i] != want[i] {
			t.Fatalf("decoded %v, want %v", kinds, want)
		}
	}
	if at := events[0].Pointer.Position; at != (nocturne.Point{X: 29, Y: 9}) {
		t.Errorf("click at %+v, want 29,9 (zero-based)", at)
	}
	if events[4].Text != "pasted" {
		t.Errorf("paste text %q", events[4].Text)
	}
}
