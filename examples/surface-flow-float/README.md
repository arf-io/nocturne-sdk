# Surface, flow and float

The nocturne-tui-sdk atlas entries `surface`, `flow` and `float`, the
original waterfall assembly, three studies of the flow and foam operations,
and seven studies of the old floor and emitters. Each scene is an options
record of the SDK simulation view (`<nocturne/simulation_view.h>`), mounted
as a node under SDK chrome components.

```sh
cmake -S examples/surface-flow-float -B build-sff -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build build-sff
./build-sff/surface_flow_float waterfall --time 1200000 --dump waterfall.tsv
./build-sff/surface_flow_float surface --time 3000000 --state surface.state --particles surface.particles
./build-sff/surface_flow_float float --element float-element.json
```

| Scene | Original | What runs |
|---|---|---|
| `float` | `shared_ocean.py` | an 8 × 8 water grid lifted by three waves, curvature and rain foam, three floating spheres, rain splashing on the waves, the travelling node card |
| `surface` | `surface-lab` recipe | two collectors under leaves, rain and cinders; wetness and heat tint the visible one; leaves settle and merge into tiles; status line |
| `flow` | surface-water study | spray rain from a flow collecting on a cell and evaporating; floor grid |
| `waterfall` | `waterfall_scene.py` | channel ribbon and falling sheet as flow volumes, basin with water cells and a sink, spray from the flow |
| `channel` | `flow-rate`, `flow-sink`, `flow-surface` | a Catmull-Rom channel whose alpha follows its stage, two rate changes, a pool filling and evaporating |
| `thickness` | `flow-thickness`, `flow-thickness-settings` | a water volume over a ribbon whose depth follows the flow and two section changes |
| `foam` | `surface-foam-transport` | wave foam carried across the ocean grid by a current |
| `retention` | `surface` and `floor` retention | leaves kept 1.5 s on a collector and snow 2 s on the floor, fading out |
| `relift` | `floor` `reentrainWindSpeed` | leaves settling on the floor and lifted again by the wind |
| `floor` | `floor` collisions | rain splashing, cinders bouncing, snow settling into floor tiles |
| `rate` | emitter `rate`, `cycles`, `schedule` | births by rate and three seeded-jitter cycles |
| `endings` | emitter `endStyle`, `stop` | settle, dissolve, gust, quench and disperse, and a stop at 1.5 s |
| `ellipsoid` | `shape: sphere`, `distribution: uniform` | the uniform ellipsoid beside the sphere, disc and line |
| `late` | `flow-sink`, `flow-spray` after 0 | a sink made at 1 s and a spray started at 1.5 s |

Options:
- `--time US`: the view steps at 120 Hz on the tree's clock.
- `--size WxH`: the default is 160x52.
- `--dump PATH`: `x y scalar fg bg` per cell.
- `--state PATH`: bodies, surfaces, foam, water cells, flow ports,
  thickness and its faces, sinks, and the floor's wetness for the studies.
- `--particles PATH`: live particles, deposits and tiles.
- `--bare`: no chrome.
- `--element PATH`: writes the scene as a `simulation-view` element of a
  scene document instead (see `examples/scene-json`).

What is the original's art lives here; the simulation, the collisions, the
deposits and the drawing order are the SDK's:
- the old defaults as data (`stock_surface`, `stock_emitter`, the floor);
- the weather painters (`weather.c`: leaf blades and veins, rain streaks,
  snow stars, cooling cinders);
- the Taylor wave trigonometry, the degree table and the per-particle draw
  (`surfaces.c`);
- the OKLab conversion with its sRGB table (`color.c`);
- the chrome (`chrome.c`).
