# Mixed Materials

The nocturne-tui-sdk `material` atlas screen (recipe `mixed-materials`,
160 × 52), drawn entirely by SDK components and matching the old engine on
all 8,320 cells, in both atlas states and across the donuts' reveal.

![Old engine beside the SDK](../../docs/gallery/parity/material-frame.png)

```sh
cmake -S examples/mixed-materials -B build-mixed -DCMAKE_PREFIX_PATH=/path/to/nocturne-install
cmake --build build-mixed
./build-mixed/mixed_materials --time 1200
./build-mixed/mixed_materials --time 400 --dump frame.tsv
```

Bottom to top:

| Layer | SDK |
|---|---|
| Wave environment, 75 stars, hybrid sampling | `nt_backdrop_render` with camera-sky's sky art (`../camera-sky/sky.c`), in a cell field |
| Four text widgets | `nt_mix_text_mount` |
| Donuts in cell, half-block and braille sampling, revealing over 1.6 s | `nt_plot_mount`, `NT_PLOT_GROUND_BENEATH`, `NT_CELL_RULE_BLOCK`, smoothstep reveal |
| Progress 0.67 in cell sampling on a 0.1 fill | a horizontal-bar plot under a paint hook running `nt_paint_mix_fill` |
| Braille line of 80 samples | `nt_plot_mount`, `NT_LINE_BRESENHAM` |
| Prompt, status line, header bar | `nt_prompt_mount`, `nt_status_area_mount`, a paint hook (the weather catalog's chrome looks) |

Measured by `tools/parity/material_frame_parity.py`; results in
[PLOT.md](../../docs/parity/PLOT.md).
