# Graph 3D

A graph laid out and drawn in world space with stock SDK components only.
`nt_graph_spatial_layout` places the nodes. `nt_graph_scene_mount` draws
the scene: edges as layered fragments, environment stars in the same
raster, node cards over them, and an inspector overlay while a node is
selected. Header bar, compact prompt and status line are the stock
prompt and status components.

```sh
graph_3d frame TIME_US [--source] [--overlap] [--select ID@US] [--click X,Y@US] [--dump cells.tsv] [--hits hits.tsv]
graph_3d layout < spec.txt
```

The original look lives here, not in the SDK:
- the work-graph records, card rows and colours;
- the kind hue, an OKLCH formula over the table sine;
- the depth fade of cards;
- the star placement, brightness and twinkle;
- the choice of original kernels from `<nocturne/numeric.h>`.

All of it goes through public options and callbacks.

`--dump` writes `x y scalar fg bg` per cell, as `examples/widget-sheet`
does. `tools/parity/graph_parity.py` compares every scene with the
original engine.
