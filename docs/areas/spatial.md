# Spatial and 3D

The spatial library (`Nocturne::spatial`) holds 3D vectors and
transforms, distance-sampled paths, cameras, projection, clipping,
picking, meshes and a sample rasterizer that writes into cells. On top of
it sit a model view that shows an OBJ mesh in one call, a depth-tested
sample canvas for callers that project their own geometry, and a layer
raster that keeps several translucent fragments per sample.

![Copper Causeway from the scenic-art example at 1.2 s, and a torus knot through the stock model view](../gallery/areas/spatial.png)

## Headers and functions

| Header | What it gives you |
|---|---|
| [`<nocturne/spatial.h>`](../../include/nocturne/spatial.h) | Vectors, `nt_spatial_transform_*`, `nt_spatial_path_*`, cameras (`nt_spatial_camera_look_at`, `_orbit`, `_fly`), `nt_spatial_project`, `nt_spatial_unproject`, clipping and `nt_spatial_pick` |
| [`<nocturne/spatial_mesh.h>`](../../include/nocturne/spatial_mesh.h) | `nt_spatial_mesh_create`, `nt_spatial_mesh_decode_obj` (with per-vertex colours), and the sample raster: `nt_spatial_rasterize`, `nt_spatial_raster_frame`, `nt_spatial_raster_cell_hit` |
| [`<nocturne/model_view.h>`](../../include/nocturne/model_view.h) | `nt_model_view_options`, `nt_model_view_mount`, `nt_model_view_set`, `nt_model_view_hit` |
| [`<nocturne/canvas.h>`](../../include/nocturne/canvas.h) | The depth plane: `nt_canvas_depth_clear`, `nt_canvas_fragment` under an `NtDepthRule`, and `nt_canvas_render_with` with a chosen averaging rule |
| [`<nocturne/layer_raster.h>`](../../include/nocturne/layer_raster.h), [`<nocturne/layer_view.h>`](../../include/nocturne/layer_view.h) | `NtLayerRaster`: triangles, lines and points as owned fragments, resolved per cell by a replaceable rule; `nt_layer_raster_paint` and `nt_layer_view_mount` put it in a tree |
| [`<nocturne/spatial_surface.h>`](../../include/nocturne/spatial_surface.h) | Surface poses, point motion over a surface and swept point contact |

Contract: [spatial transforms, paths and cameras](../CONTRACTS.md#spatial-transforms-paths-and-cameras),
including projection, picking, meshes, rasterization and surfaces.

## Options

- **Model view.** `draw` (faces, wire, both, points); tint, wire and
  background colours, a texture, per-vertex OBJ colours; an orbit camera
  fitted to the mesh, or any `NtSpatialCamera` and projection; turning
  speed; a light in world or view space; sampling mode and averaging rule;
  extra depth-tested lines and points; translucency layers; and a `shade`
  callback that recolours or discards each fragment.
- **A model view that flies.** In a scene document, `model-view` takes a
  `flight`: the same [flight plan](camera.md) a backdrop's `view.camera`
  takes, in the mesh's units, starting at `flightStartUs`. The camera can
  pass over, beside and through the mesh. The flight takes the place of
  `azimuth`, `elevation`, `distance` and `turnPerSecond`; set to `null` it
  gives them back. `customCamera` with a flight is refused. `fieldOfView`,
  `orthographic` and `frameUs` apply as they do without one, reduced motion
  holds the camera where it was, and a script that does not repeat stops
  asking for frames when it ends. `NtModelViewOptions` has no such member:
  from C, set the camera with `custom_camera`, or use the document.
- **Depth rule.** Which depth is nearer, how a fragment mixes (the stock
  compositor or an integer ratio rule), an opacity with any denominator, a
  threshold below which translucent fragments leave the depth unchanged,
  and a `blend` callback.
- **Coverage.** `NT_COVERAGE_CONTRAST` reads a sample still in the
  background colour as empty, so dots on a dark ground resolve cleanly.

## The examples

[`examples/scenic-art`](../../examples/scenic-art/README.md) draws five
landscapes (Pearl Cascade, Copper Causeway, Red Shift, Tidal Glass, Silt)
from world-space art. One route projects the art in fixed point into the
SDK depth canvas; the other draws its triangles, lines and points with
`nt_spatial_rasterize`.

```sh
cmake -S examples/scenic-art -B build-scenic -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build build-scenic
./build-scenic/scenic_art copper-causeway
./build-scenic/scenic_art tidal-glass --preset winter-swell --time 3000
./build-scenic/scenic_art silt --raster sdk --dump silt-sdk.tsv
./build-scenic/scenic_art silt --stars 150 --dump silt-stars.tsv
```

[`examples/model-view`](../../examples/model-view/README.md) shows any OBJ
file through `nt_model_view_mount`:

```sh
./build-model/model_view model.obj --draw wire --size 100x40
./build-model/model_view model.obj --animate 10
```

[`examples/model-bench`](../../examples/model-bench/README.md) puts an
editor beside an interactive textured mesh in a live terminal.

In a scene document the `mesh` resource takes the file's text as `obj` or
its bytes as `objBase64`. A file it cannot read is refused with the line and
the reason, such as `OBJ line 5: a face names a vertex, texture coordinate
or normal the file has not defined`. In the Studio, select a Model and type
a path into its "from an OBJ file" row, or drag an `.obj` file onto the
terminal (which pastes its path): the file becomes the Model's mesh and the
camera fits it (`distance` zero). On the web page, choose "open a file" or
drop the file on the Studio. Files up to 6 MiB are taken, because the
screen carries the file in its scene document as base64. Drawing time
grows with the faces: on an Apple M1 Max a 51,200-face sphere (a 3.4 MiB
file) took 0.28 s a frame at 96 x 28 cells, and a screen holding a cube and
a 3,072-face sphere 0.05 s.

## Tests

| Test | What it checks |
|---|---|
| `spatial`, `spatial_projection` | Vectors, transforms, paths, cameras, projection, clipping, picking, and camera bases accepted within a stated tolerance |
| `spatial_mesh` ([`tests/consumer/spatial_mesh.c`](../../tests/consumer/spatial_mesh.c)) | Meshes, OBJ decoding, rasterization, lines and points, translucency and shading |
| `depth` ([`tests/consumer/depth.c`](../../tests/consumer/depth.c)) | The canvas depth plane, depth rules and fragment mixing |
| `layer_raster` ([`tests/consumer/layer_raster.c`](../../tests/consumer/layer_raster.c)) | Fragments, custom resolve rules, background reads, the nearest fragment for picking, painting into a tree and projection |
| `model_view` ([`tests/consumer/model_view.c`](../../tests/consumer/model_view.c)) | The mounted model view's modes, camera and hits |
| `scene_model_view` ([`tests/consumer/scene_model_view.c`](../../tests/consumer/scene_model_view.c)) | The model-view op's ranges, a refused OBJ's line and reason, an exporter's file (CRLF, groups, vt, vn, negative indices, quads), and `distance` zero fitting a model far from the origin |
| `scene_model_flight` ([`tests/consumer/scene_model_flight.c`](../../tests/consumer/scene_model_flight.c)) | A model view's flight draws, at six times in four draw modes and both projections, what a fixed camera draws at the pose a backdrop receives from the same flight; what it replaces and gives back, its refusals, reduced motion, cadence and snapshots |
| `studio_models` (`apps/studio/test/run.py --test models`) | A cube and a 3,072-face sphere read into Models through the desk row and a pasted path, six bad files refused with their reason, the saved project and every export carrying the meshes, and the exported C program drawing the Studio's frame |
| `spatial_surface` ([`tests/consumer/spatial_surface.c`](../../tests/consumer/spatial_surface.c)) | Surface poses, motion and swept contact |
| [`tools/scenes/check_documents.py`](../../tools/scenes/check_documents.py) | `model-view-knot.json` renders the same cells as `model_view` on the same OBJ at 0, 0.9 and 1.8 s |
