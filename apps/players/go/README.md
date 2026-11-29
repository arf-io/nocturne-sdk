# nocturne-play-go

The Go player for the Gallery's exhibits. It loads an exhibit's `scene.json`,
runs its Go feed (`apps/exhibits/<id>/feed.go`) and plays it in the terminal,
or headless to a cell dump that must match the reference player
(`apps/players/c`) cell for cell.

```
nocturne-play-go ID [--exhibits DIR] [--size CxR --fps N --seconds S --dump PATH]
nocturne-play-go --list [--exhibits DIR]
```

`--exhibits` defaults to `apps/exhibits` relative to the current directory.
Giving `--dump` or `--seconds` selects headless mode: frame k (k = 0, 1, ...)
is fed, advanced and rendered at `round(k * 1e6 / fps)` microseconds while
that time is within `--seconds`, and the last frame is written to `PATH`
(`x y scalar fg bg lead`, one line per cell). Defaults: 120x36, 30 fps, 4 s.
Without them it is an interactive terminal program: Ctrl+Q or Ctrl+C quits.

## Prerequisites

Go 1.23 or newer with cgo, a C compiler, and an installed Nocturne 2 C SDK
with the POSIX host, graph, spatial and simulation components (the `install/`
directory of this checkout is one). The player is a Go module in this
directory; it uses the binding in `bindings/go` through a `replace`
directive and needs no download.

## Build and run

From the root of the checkout:

```sh
sdk_profile=$(mktemp)
(cd bindings/go && go run ./cmd/nocturne-config -prefix "$OLDPWD/install" \
    -components posix_host,graph,spatial,simulation) > "$sdk_profile"
. "$sdk_profile"
rm "$sdk_profile"

go vet -C apps/players/go -tags "$NOCTURNE_GO_TAGS" ./...
go build -C apps/players/go -tags "$NOCTURNE_GO_TAGS" -ldflags=-extldflags=-Wl,-no_warn_duplicate_libraries -o nocturne-play-go .

apps/players/go/nocturne-play-go --list
apps/players/go/nocturne-play-go signal
apps/players/go/nocturne-play-go signal --size 120x36 --fps 30 --seconds 2 --dump out.cells
go test -C apps/players/go -tags "$NOCTURNE_GO_TAGS" ./...
```

`nocturne-config` prints the cgo flags for the installed SDK; the tags it
prints (`NOCTURNE_GO_TAGS`) must be passed to every `go` command. With Apple's
linker the profile makes `ld` warn about duplicate libraries (the same warning
appears for `bindings/go/examples`); silence it with
`-ldflags=-extldflags=-Wl,-no_warn_duplicate_libraries`.

To compare with the reference player (`nocturne-play`, built from `apps/players/c`):

```sh
nocturne-play signal --size 120x36 --fps 30 --seconds 2 --dump ref.cells
apps/players/go/nocturne-play-go signal --size 120x36 --fps 30 --seconds 2 --dump go.cells
cmp ref.cells go.cells
```

## How it is put together

| file | |
|---|---|
| `main.go` | arguments, `--list` |
| `exhibit.go` | the exhibit: document, feed, and the feed / advance / render order of `exhibit_advance` |
| `headless.go` | the exact clock and the dump format of `nk_dump_frame` |
| `terminal.go`, `tty.go`, `present.go` | the interactive loop, termios, and the differential presenter |
| `exhibits.go` | one import per exhibit that has a Go feed |
| `feed/` | the `Feed` interface (`Open`, `Feed`, `Close`) and its registry |
| `kit/` | `Clamp`, `Smooth`, `Hash`, `Noise` (as `nk_*`) and `Sin` (`nt_sin`) |
| `exhibits/<id>/feed.go` | symlinks to `apps/exhibits/<id>/feed.go` |

The document's `steps` array is sent as one command, byte for byte. An exhibit
with no Go feed still plays, and says so on stderr.

Terminal mode puts the tty in raw mode, enters the alternate screen, hides the
cursor and turns on bracketed paste, focus reports and SGR mouse reporting with
motion (1003 and 1006). Input goes through the SDK's own decoder
(`nocturne.InputDecoder`) and then `Scene.Dispatch` with focus traversal;
`SIGWINCH` resizes. Frames are paced at 60 fps. Each frame is one write,
wrapped in `ESC[?2026h` / `ESC[?2026l`, of only the cells that changed against
the previous frame. Colour is truecolor, xterm-256 or none, as the SDK's
terminal probe reports. Every way out (quit keys, `SIGINT`, `SIGTERM`, `SIGHUP`,
`SIGQUIT`, end of input, an error, a panic) leaves the alternate screen and
restores the tty first.

## Adding the feed of an exhibit

A feed only sends scene commands, so it is the C feed in Go, written as plainly:
the same throttle, the same arithmetic, the same JSON text. Read
`apps/exhibits/signal/feed.go` first.

1. Write `apps/exhibits/<id>/feed.go`, `package <id>`. It registers itself:

   ```go
   func init() { feed.Register("<id>", func() feed.Feed { return &myFeed{} }) }
   ```

   and implements `Open(scene)`, `Feed(scene, nowUs)` (the scene's own time;
   call `scene.Command(json)`) and `Close()`. Use `kit.Noise`, `kit.Smooth`,
   `kit.Hash`, `kit.Clamp`, and `kit.Sin` for sine: `math.Sin` is not
   deterministic across platforms, `nt_sin` is.
2. Link it into the player's module. Go will not build a package whose
   directory holds C sources unless it uses cgo, and `feed.c` sits next to
   `feed.go`, so the package directory is under the module and holds a symlink:

   ```sh
   mkdir apps/players/go/exhibits/<id>
   ln -s ../../../../exhibits/<id>/feed.go apps/players/go/exhibits/<id>/feed.go
   ```
3. Add `_ "github.com/arf-io/nocturne-sdk/apps/players/go/exhibits/<id>"` to
   `exhibits.go`.
4. Dump it at 120x36 and `cmp` it with the C player's dump.

## What the binding does not give this player yet

- A `Scene` does not lend out its tree or its published frame. So the
  POSIX host (`nt_posix_host_*`), `Frame.WriteANSI` and the differential
  presenter (`nt_ansi_diff_*`), which all take an `NtTree` or `NtFrame`,
  cannot drive a scene, and `present.go` re-implements the differencing over
  `SceneFrame.Cell`. A `Scene.Tree()` (or `SceneFrame.Frame()`) would remove
  it.
- `NewScene` registers the stock, graph and spatial vocabularies but not
  simulation (`nt_scene_register_simulation`), which the C Gallery registers.
  An exhibit document that uses simulation ops cannot load here until
  `scene_simulation.go` (build tag `nocturne_simulation`) adds the
  registration beside `scene_graph.go` and `scene_spatial.go`.
- `ProbeTerminal` and the decoder exist, but there is no wrapper for terminal
  mode: raw mode and the window size are done with termios in `tty.go`.
