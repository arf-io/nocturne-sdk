"""Backdrops: a sky or scene field rendered into cells beneath other components.

A `FieldLayer` paints a scalar field sampled in cell units, colored by a callback and reached into cells by a
grid (samples reduced by a sampling mode, half or vertical blocks, one sample per cell, or a braille dither).
`render` draws layers into an owned frame and `Tree.mount_backdrop` mounts them as a leaf that repaints on a
cadence. Callbacks receive plain values: `scalar(BackdropSample, view) -> float`, `color(scalar, view) ->
color`, `threshold(x, y, dot) -> float` and `contrast(pixels) -> bit mask of foreground samples`.
Starfield, cell and paint layers are in the raw layer.
"""

from dataclasses import dataclass, field
from enum import IntEnum

from ._bridge import Call, Hooks, run
from ._components import require
from ._values import cell_size, rgba, rgba_tuple, write_rgba
from .camera import CameraPose
from .canvas import SampleAverage, SamplingMode
from .raw import ffi, lib
from .surface import OffscreenFrame

require("spatial")


class BackdropGrid(IntEnum):
    """SAMPLES: 2 x 4 samples per cell reduced by `sampling` and `average`; HALF and VERTICAL: halves as
    U+2580 and U+258C; CELL: one sample per cell as the background; DITHER: a braille dot per sample where
    the scalar's fractional part exceeds the threshold."""

    SAMPLES = lib.NT_BACKDROP_SAMPLES
    HALF = lib.NT_BACKDROP_HALF
    VERTICAL = lib.NT_BACKDROP_VERTICAL
    CELL = lib.NT_BACKDROP_CELL
    DITHER = lib.NT_BACKDROP_DITHER


@dataclass(frozen=True)
class BackdropSample:
    """The top-left corner and extent of one sample, in cell units."""

    x: float
    y: float
    width: float
    height: float


@dataclass(frozen=True)
class BackdropView:
    """How the layers are seen: the size in cells, the clock, the background, the camera pose and its
    previous pose (for trails), the field of view and depth range."""

    size: tuple
    time: int = 0
    background: tuple = (0, 0, 0, 255)
    camera: CameraPose = field(default_factory=CameraPose)
    previous: CameraPose | None = None
    fov_degrees: float = 90.0
    near_depth: float = 0.1
    far_depth: float = 100.0

    def _record(self):
        return {"size": cell_size(self.size), "time": self.time, "background": rgba(self.background),
                "camera": self.camera._native()[0], "previous": (self.previous or CameraPose())._native()[0],
                "has_previous": self.previous is not None, "fov_degrees": self.fov_degrees,
                "near_depth": self.near_depth, "far_depth": self.far_depth}


@dataclass(frozen=True)
class FieldLayer:
    """A NULL scalar is zero everywhere and a NULL color is the view background."""

    scalar: object = None
    color: object = None
    threshold: object = None
    contrast: object = None
    grid: int = BackdropGrid.SAMPLES
    sampling: int = SamplingMode.CELL
    average: int = SampleAverage.LINEAR
    background: tuple = (0, 0, 0, 255)

    def _record(self, owner, keep):
        hooks = Hooks(owner, scalar=self.scalar, color=self.color, threshold=self.threshold,
                      contrast=self.contrast)
        keep.append(hooks)
        field_record = {"user": hooks.handle, "grid": self.grid, "sampling": self.sampling,
                        "average": self.average, "background": rgba(self.background)}
        for name in ("scalar", "color", "threshold", "contrast"):
            if getattr(self, name) is not None:
                field_record[name] = getattr(lib, f"nocturne_py_backdrop_{name}")
        return {"kind": lib.NT_BACKDROP_LAYER_FIELD, "field": field_record}


@ffi.def_extern(error=lib.NT_RESULT_CALLBACK_FAILED)
def nocturne_py_backdrop_scalar(user, view, sample, out):
    def body(hooks):
        out[0] = hooks.callables["scalar"](BackdropSample(sample.x, sample.y, sample.width, sample.height))

    return run(user, "backdrop scalar", body)


@ffi.def_extern(error=lib.NT_RESULT_CALLBACK_FAILED)
def nocturne_py_backdrop_color(user, view, scalar, out):
    def body(hooks):
        write_rgba(out[0], hooks.callables["color"](scalar))

    return run(user, "backdrop color", body)


@ffi.def_extern(error=lib.NT_RESULT_CALLBACK_FAILED)
def nocturne_py_backdrop_threshold(user, x, y, dot, out):
    def body(hooks):
        out[0] = hooks.callables["threshold"](int(x), int(y), int(dot))

    return run(user, "backdrop threshold", body)


@ffi.def_extern(error=lib.NT_RESULT_CALLBACK_FAILED)
def nocturne_py_backdrop_contrast(user, pixels, dots):
    def body(hooks):
        dots[0] = hooks.callables["contrast"]([rgba_tuple(pixels[i]) for i in range(8)])

    return run(user, "backdrop contrast", body)


def render(layers, view):
    """Render layers in order into an owned frame of `view.size` (`nt_backdrop_render`). Every callback failure
    stops the render and arrives as `CallError`."""
    call, keep = Call(), []
    records = ffi.new("NtBackdropLayer[]", [layer._record(call, keep) for layer in layers])
    native_view = ffi.new("NtBackdropView *", view._record())
    frame = OffscreenFrame(*view.size)
    call._finish(lib.nt_backdrop_render(records, len(layers), native_view, frame._frame()))
    return frame


class BackdropMixin:
    """Tree methods for the backdrop component."""

    def _backdrop_options(self, layers, view, repaint_us, keep):
        records = ffi.new("NtBackdropLayer[]", [layer._record(self, keep) for layer in layers])
        keep.append(records)
        native = ffi.new("NtBackdropOptions *", {"layers": records, "count": len(layers), "view": view._record(),
                                                  "repaint_us": repaint_us})
        keep.append(native)
        return native

    def mount_backdrop(self, layers, view, *, repaint_us=0, parent=None, enabled=True, focusable=False,
                       hit_testable=False):
        """A leaf that renders the layers into its own cells at every paint. The view's size becomes the node's
        assigned size and its time the tree time; a nonzero `repaint_us` repaints on that cadence."""
        keep = []
        native = self._backdrop_options(layers, view, repaint_us, keep)
        node = self._mount_stock(lib.nt_backdrop_mount, parent, (enabled, focusable, hit_testable), native)
        self.retain(node, "backdrop", *keep)
        return node

    def set_backdrop(self, node, layers, view, *, repaint_us=0):
        keep = []
        native = self._backdrop_options(layers, view, repaint_us, keep)
        self._update_stock(lib.nt_backdrop_set, node, native)
        self.retain(node, "backdrop", *keep)
