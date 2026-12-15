package nocturne

/*
#include <nocturne/modal.h>
#include <nocturne/paint_view.h>
#include <nocturne/window_chrome.h>

extern NtResult nocturneGoCellShade(uintptr_t handle, NtShadeSample *sample, NtShadeCell *out, bool *keep);
extern NtResult nocturneGoTextTransform(uintptr_t handle, NtTextEffectSample *sample, NtTextPose *pose);

static NtResult go_view_shade(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    return nocturneGoCellShade((uintptr_t)context, (NtShadeSample *)sample, out, keep);
}

static NtResult go_view_transform(void *context, const NtTextEffectSample *sample, NtTextPose *pose)
{
    return nocturneGoTextTransform((uintptr_t)context, (NtTextEffectSample *)sample, pose);
}

static void go_shade_view_callback(NtShadeViewOptions *options, uintptr_t handle)
{
    options->shade = go_view_shade;
    options->context = (void *)handle;
}

static void go_modal_backdrop(NtModalLayerOptions *options, uintptr_t handle)
{
    options->backdrop = go_view_shade;
    options->backdrop_context = (void *)handle;
}

static void go_text_view_transform(NtTextEffectViewOptions *options, uintptr_t handle)
{
    options->effect.transform = go_view_transform;
    options->effect.context = (void *)handle;
}
*/
import "C"

// TextEffectViewOptions mount a leaf that draws text through a text effect,
// laid out at paint and placed at Position. The effect's clock is the tree
// time minus StartUs; under full motion the node repaints every FrameUs
// (zero is 16 ms) until DoneUs after the start (zero: until the last cluster
// has settled, which for text without an effect is at once). Preferred is the
// size on an unbounded axis. The text, spans and alphabet are copied.
type TextEffectViewOptions struct {
	Text                     string
	Layout                   TextLayoutOptions
	Position                 Point
	Paint                    TextPaintOptions
	Effect                   TextEffect
	StartUs, DoneUs, FrameUs uint64
	Preferred                Size
}

func (options TextEffectViewOptions) native(state *treeState, held *lease) (C.NtTextEffectViewOptions, error) {
	arena := held.storage(state)
	text, err := arenaByteView(arena, options.Text)
	if err != nil {
		return C.NtTextEffectViewOptions{}, err
	}
	paint, err := options.Paint.native(arena)
	if err != nil {
		return C.NtTextEffectViewOptions{}, err
	}
	effect, err := options.Effect.native(arena)
	if err != nil {
		return C.NtTextEffectViewOptions{}, err
	}
	out := C.NtTextEffectViewOptions{text: text, layout: options.Layout.native(), position: options.Position.native(),
		paint: paint, effect: effect, start_us: C.NtTimeUs(options.StartUs), done_us: C.NtTimeUs(options.DoneUs),
		frame_us: C.NtTimeUs(options.FrameUs), preferred: options.Preferred.native()}
	if options.Effect.Transform != nil {
		call := &textTransformCall{arena: &state.scratch, transform: options.Effect.Transform}
		C.go_text_view_transform(&out, C.uintptr_t(held.handle(call)))
	}
	return out, nil
}

// MountTextEffectView mounts a text transition leaf. The tree keeps its
// transform until the next set or the node's removal.
func (tree *Tree) MountTextEffectView(parent Node, mount MountOptions, options TextEffectViewOptions) (Node, error) {
	return tree.mountLeased(parent, func(native *C.NtTree, parent C.NtNodeId, out *C.NtNodeId, held *lease) C.NtResult {
		record, err := options.native(tree.state, held)
		if err != nil {
			return nativeStatus(err)
		}
		return C.nt_text_effect_view_mount(native, parent, mount.native(), &record, out)
	})
}

func (tree *Tree) SetTextEffectView(node Node, options TextEffectViewOptions) error {
	return tree.setLeased(node, func(native *C.NtTree, id C.NtNodeId, held *lease) C.NtResult {
		record, err := options.native(tree.state, held)
		if err != nil {
			return nativeStatus(err)
		}
		return C.nt_text_effect_view_set(native, id, &record)
	})
}

// ShadeViewOptions mount a leaf that shades a region of itself (zero size:
// all of it) from what lies beneath: glass, dims and procedural fills.
// RepaintUs repaints it under full motion.
type ShadeViewOptions struct {
	Shade     CellShade
	Region    Rect
	RepaintUs uint64
	Preferred Size
}

func (options ShadeViewOptions) native(state *treeState, held *lease) (C.NtShadeViewOptions, error) {
	if options.Shade == nil {
		return C.NtShadeViewOptions{}, InvalidArgument
	}
	out := C.NtShadeViewOptions{region: options.Region.native(), repaint_us: C.NtTimeUs(options.RepaintUs),
		preferred: options.Preferred.native()}
	handle := held.handle(&callbackTarget{owner: state, tree: state, phase: "shade view", call: options.Shade})
	C.go_shade_view_callback(&out, C.uintptr_t(handle))
	return out, nil
}

func (tree *Tree) MountShadeView(parent Node, mount MountOptions, options ShadeViewOptions) (Node, error) {
	return tree.mountLeased(parent, func(native *C.NtTree, parent C.NtNodeId, out *C.NtNodeId, held *lease) C.NtResult {
		record, err := options.native(tree.state, held)
		if err != nil {
			return nativeStatus(err)
		}
		return C.nt_shade_view_mount(native, parent, mount.native(), &record, out)
	})
}

func (tree *Tree) SetShadeView(node Node, options ShadeViewOptions) error {
	return tree.setLeased(node, func(native *C.NtTree, id C.NtNodeId, held *lease) C.NtResult {
		record, err := options.native(tree.state, held)
		if err != nil {
			return nativeStatus(err)
		}
		return C.nt_shade_view_set(native, id, &record)
	})
}

// ModalDismissIntent is emitted by the top layer when Escape asks a
// dismissible layer to close; answer with DismissModal.
const ModalDismissIntent uint32 = C.NT_INTENT_MODAL_DISMISS

// ModalLayer covers the stack above everything beneath it. Bounds is the
// content rectangle (zero size fills the stack); Backdrop shades everything
// beneath the layer, such as a dim.
type ModalLayer struct {
	Bounds      Rect
	Dismissible bool
	Backdrop    CellShade
}

func (layer ModalLayer) native(state *treeState, held *lease) C.NtModalLayerOptions {
	out := C.NtModalLayerOptions{bounds: layer.Bounds.native(), dismissible: C.bool(layer.Dismissible)}
	if layer.Backdrop != nil {
		handle := held.handle(&callbackTarget{owner: state, tree: state, phase: "modal backdrop", call: layer.Backdrop})
		C.go_modal_backdrop(&out, C.uintptr_t(handle))
	}
	return out
}

// MountModalStack mounts a stack whose direct children are the base content.
func (tree *Tree) MountModalStack(parent Node, mount MountOptions) (Node, error) {
	return tree.mountNative(parent, func(native *C.NtTree, parent C.NtNodeId, out *C.NtNodeId) C.NtResult {
		return C.nt_modal_stack_mount(native, parent, mount.native(), out)
	})
}

// PushModal pushes a layer, remembering the focus held now. Mount the
// layer's content as children of the returned node.
func (tree *Tree) PushModal(stack Node, layer ModalLayer) (Node, error) {
	held := &lease{}
	kept := false
	node, err := tree.mountNative(stack, func(native *C.NtTree, stack C.NtNodeId, out *C.NtNodeId) C.NtResult {
		record := layer.native(tree.state, held)
		status := C.nt_modal_push(native, stack, &record, out)
		if status == C.NT_RESULT_OK {
			kept = true
			tree.state.keep(*out, leaseOptions, held)
		}
		return status
	})
	if !kept {
		held.release()
	}
	return node, err
}

// SetModalLayer replaces a pushed layer's bounds, dismissibility and backdrop.
func (tree *Tree) SetModalLayer(layer Node, options ModalLayer) error {
	return tree.setLeased(layer, func(native *C.NtTree, id C.NtNodeId, held *lease) C.NtResult {
		record := options.native(tree.state, held)
		return C.nt_modal_layer_set(native, id, &record)
	})
}

// DismissModal removes the top layer if it is dismissible, or regardless when
// forced, and restores the focus remembered at its push.
func (tree *Tree) DismissModal(stack Node, force bool) (bool, error) {
	var removed C.bool
	err := tree.callNode(stack, func(native *C.NtTree, id C.NtNodeId) C.NtResult {
		status := C.nt_modal_dismiss(native, id, C.bool(force), &removed)
		tree.state.pruneLeases()
		return status
	})
	return bool(removed), err
}

// ModalDepth counts pushed layers; ModalTop is the top one or a zero node.
func (tree *Tree) ModalDepth(stack Node) (uint, error) {
	var out C.size_t
	err := tree.callNode(stack, func(native *C.NtTree, id C.NtNodeId) C.NtResult {
		return C.nt_modal_depth(native, id, &out)
	})
	return uint(out), err
}

func (tree *Tree) ModalTop(stack Node) (Node, error) {
	var out C.NtNodeId
	err := tree.callNode(stack, func(native *C.NtTree, id C.NtNodeId) C.NtResult {
		return C.nt_modal_top(native, id, &out)
	})
	return tree.state.node(out), err
}

// WindowChromeIntent is emitted when a press and release land on one
// control; the payload byte is the control's index.
const WindowChromeIntent uint32 = C.NT_INTENT_WINDOW_CHROME

type WindowAction uint32

const (
	WindowClose      WindowAction = C.NT_WINDOW_ACTION_CLOSE
	WindowMinimize   WindowAction = C.NT_WINDOW_ACTION_MINIMIZE
	WindowMaximize   WindowAction = C.NT_WINDOW_ACTION_MAXIMIZE
	WindowBackground WindowAction = C.NT_WINDOW_ACTION_BACKGROUND
	WindowCustom     WindowAction = C.NT_WINDOW_ACTION_CUSTOM
)

type WindowChromeSide uint32

const (
	WindowChromeRight WindowChromeSide = C.NT_WINDOW_CHROME_RIGHT
	WindowChromeLeft  WindowChromeSide = C.NT_WINDOW_CHROME_LEFT
)

type WindowChromePlacement uint32

const (
	WindowChromeFramed   WindowChromePlacement = C.NT_WINDOW_CHROME_TEXT_FRAMED
	WindowChromeCentered WindowChromePlacement = C.NT_WINDOW_CHROME_TEXT_CENTERED
	WindowChromeMiddle   WindowChromePlacement = C.NT_WINDOW_CHROME_TEXT_MIDDLE
)

// WindowControl is one title-bar control: the glyph, a space and the label.
type WindowControl struct {
	Action WindowAction
	Glyph  Glyph
	Label  string
	Ink    Style
	Framed bool
	Border BorderGlyphs
}

// WindowChrome lays out up to eight controls from one side of a title bar.
type WindowChrome struct {
	Controls        []WindowControl
	Side            WindowChromeSide
	Control         Size
	Inset, Gap, Top uint32
	Placement       WindowChromePlacement
}

const WindowChromeMaxControls = C.NT_WINDOW_CHROME_MAX_CONTROLS

func (chrome WindowChrome) native(arena *RawArena) (C.NtWindowChrome, error) {
	out := C.NtWindowChrome{count: C.size_t(len(chrome.Controls)), side: C.NtWindowChromeSide(chrome.Side),
		control: chrome.Control.native(), inset: C.uint32_t(chrome.Inset), gap: C.uint32_t(chrome.Gap),
		top: C.uint32_t(chrome.Top), placement: C.NtWindowChromePlacement(chrome.Placement)}
	if len(chrome.Controls) > WindowChromeMaxControls {
		return out, OutOfRange
	}
	for i, control := range chrome.Controls {
		glyph, err := control.Glyph.native()
		if err != nil {
			return out, err
		}
		border, err := control.Border.native()
		if err != nil {
			return out, err
		}
		label, err := arenaByteView(arena, control.Label)
		if err != nil {
			return out, err
		}
		out.controls[i] = C.NtWindowControl{action: C.NtWindowAction(control.Action), glyph: glyph, label: label,
			ink: control.Ink.native(), framed: C.bool(control.Framed), border: border}
	}
	return out, nil
}

// Layout returns the control rectangles within a chrome of the given width.
func (chrome WindowChrome) Layout(width uint32) ([]Rect, error) {
	var arena RawArena
	defer arena.close()
	native, err := chrome.native(&arena)
	if err != nil {
		return nil, err
	}
	var out [WindowChromeMaxControls]C.NtCellRect
	if err := check(C.nt_window_chrome_layout(&native, C.uint32_t(width), &out[0])); err != nil {
		return nil, err
	}
	rects := make([]Rect, len(chrome.Controls))
	for i := range rects {
		rects[i] = rectFromNative(out[i])
	}
	return rects, nil
}

// Hit returns the control under a point and whether there is one.
func (chrome WindowChrome) Hit(width uint32, point Point) (uint, bool, error) {
	var arena RawArena
	defer arena.close()
	native, err := chrome.native(&arena)
	if err != nil {
		return 0, false, err
	}
	var index C.size_t
	err = check(C.nt_window_chrome_hit(&native, C.uint32_t(width), point.native(), &index))
	return uint(index), int(index) < len(chrome.Controls), err
}

// MountWindowChrome mounts a leaf that paints the chrome across its width.
func (tree *Tree) MountWindowChrome(parent Node, mount MountOptions, chrome WindowChrome) (Node, error) {
	return tree.mountNative(parent, func(native *C.NtTree, parent C.NtNodeId, out *C.NtNodeId) C.NtResult {
		var arena RawArena
		defer arena.close()
		record, err := chrome.native(&arena)
		if err != nil {
			return nativeStatus(err)
		}
		return C.nt_window_chrome_mount(native, parent, mount.native(), &record, out)
	})
}

func (tree *Tree) SetWindowChrome(node Node, chrome WindowChrome) error {
	return tree.callNode(node, func(native *C.NtTree, id C.NtNodeId) C.NtResult {
		var arena RawArena
		defer arena.close()
		record, err := chrome.native(&arena)
		if err != nil {
			return nativeStatus(err)
		}
		return C.nt_window_chrome_set(native, id, &record)
	})
}
