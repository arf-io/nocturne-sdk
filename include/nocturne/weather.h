#ifndef NOCTURNE_WEATHER_H
#define NOCTURNE_WEATHER_H

#include <nocturne/deposit.h>
#include <nocturne/layer_view.h>
#include <nocturne/particle.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- The weather view ---------------------------------------------------
 *
 * Weather is placed in a world seen by a pinhole camera over the cell grid:
 * the camera turns by yaw about +Y, then pitch, then roll (degrees), and
 * looks down -Z at zero yaw. A world point projects to 2 x 4 sample
 * coordinates: the view axis at (columns, viewport_rows * 2) samples, a
 * vertical focal length of viewport_rows * 2 * cot(fov / 2) samples, or,
 * orthographic, columns * 2 / span samples a world unit. Points nearer than
 * near_depth or beyond far_depth do not project. */
typedef struct NtWeatherCamera {
    NtCameraPose pose;
    double fov_degrees, near_depth, far_depth;
    bool orthographic;
    double span;                    /* Orthographic: world units across the screen. */
} NtWeatherCamera;

typedef struct NtWeatherView {
    NtCellSize size;
    int32_t viewport_rows;          /* Rows the camera projects into. */
    NtWeatherCamera camera;
    NtTimeUs now;
} NtWeatherView;

/* Which sine builds the camera basis: nt_table_sin, or nt_series_sin. */
typedef enum NtWeatherTrig { NT_WEATHER_TRIG_TABLE, NT_WEATHER_TRIG_SERIES } NtWeatherTrig;

/* The study camera: at (24, 16, 36), yaw -33, pitch -12, a 67 degree field
 * of view, depths 0.15 to 500. */
NtWeatherCamera nt_weather_camera_default(void);
/* The view as a layer raster camera (table-sine basis). The camera has a
 * field of view in (0, 180), 0 < near_depth < far_depth, finite values, a
 * positive span when orthographic, and viewport_rows within +-2^20. */
NtResult nt_weather_view_camera(const NtWeatherView *view, NtLayerCamera *out);
/* A world point's sample coordinates and depth; visible is false when it
 * lies outside the depth range. */
NtResult nt_weather_view_project(const NtWeatherView *view, NtWeatherTrig trig, NtVec3 world, bool *visible, NtVec3 *out);

/* ---- Weather identities -------------------------------------------------
 *
 * 28 named weathers. A PAINTED weather is closed form: each particle is a
 * function of its index and the event's age, painted over resolved cells
 * at the emitter's projected cell (or projected particle by particle from
 * the emitter's space), in the hue wheel's inks. A STEPPED weather is
 * simulated at 120 steps a second in a box around the emitter: gravity,
 * drag toward a gusting wind and, for snow, flutter and lift; rain that
 * reaches the floor (y = 0) splashes into a ring for 0.6 s, snow settles as
 * deposits that past the floor's limit merge into 3 x 3 floor tiles, which
 * can release particles again. With the stock lifetimes (3 to 4 s) snow
 * melts before it reaches the floor; lifetimes of 10 s or more settle it.
 * It draws into a layer raster among the raster's other fragments.
 *
 * Select one by name with options; draw it with nt_weather_draw (the sample
 * stage) and nt_weather_paint (the cell stage), which are an NtLayerViewDraw
 * and an NtLayerViewPaint with the weather as user (nt_weather_layer fills
 * both). A painted weather draws nothing in the sample stage and a stepped
 * one paints nothing in the cell stage. Every stage is replaceable: wrap
 * the two functions; for a stepped weather, run nt_weather_simulate and
 * draw the particles of nt_weather_emitter and the deposits of
 * nt_weather_deposits yourself, with nt_weather_draw_tiles for the floor;
 * replace the inks with `inks` and the settled ink with `settle_ink`. */
typedef enum NtWeatherKind { NT_WEATHER_PAINTED, NT_WEATHER_STEPPED } NtWeatherKind;

/* The members of NtWeatherOptions that replace the weather's stock value
 * when their bit is in `set`. A weather takes the parameters its info lists
 * (`parameters`) and refuses the others; CAMERA, VIEWPORT, REPEAT and INKS
 * apply to every weather. */
typedef enum NtWeatherSet {
    NT_WEATHER_SET_SEED = 1u << 0, NT_WEATHER_SET_EMITTER = 1u << 1, NT_WEATHER_SET_ORIENTATION = 1u << 2,
    NT_WEATHER_SET_DURATION = 1u << 3, NT_WEATHER_SET_SPEED = 1u << 4, NT_WEATHER_SET_INTENSITY = 1u << 5,
    NT_WEATHER_SET_WIDTH = 1u << 6, NT_WEATHER_SET_GRAVITY = 1u << 7, NT_WEATHER_SET_SCALE = 1u << 8,
    NT_WEATHER_SET_OPACITY = 1u << 9, NT_WEATHER_SET_STRENGTH = 1u << 10, NT_WEATHER_SET_COUNT = 1u << 11,
    NT_WEATHER_SET_RINGS = 1u << 12, NT_WEATHER_SET_LIFETIME = 1u << 13, NT_WEATHER_SET_RUNNING = 1u << 14,
    NT_WEATHER_SET_VELOCITY = 1u << 15, NT_WEATHER_SET_DRAG = 1u << 16, NT_WEATHER_SET_DEPOSITS = 1u << 17,
    NT_WEATHER_SET_REEMIT = 1u << 18, NT_WEATHER_SET_SETTLE_INK = 1u << 19,
    NT_WEATHER_SET_CAMERA = 1u << 24, NT_WEATHER_SET_VIEWPORT = 1u << 25, NT_WEATHER_SET_REPEAT = 1u << 26,
    NT_WEATHER_SET_INKS = 1u << 27
} NtWeatherSet;

/* The ink a settled particle keeps: particle is its creation number from
 * one, now the time it settles. */
typedef NtResult (*NtWeatherSettleInk)(void *user, uint64_t particle, NtTimeUs now, NtRgba *ink);

/* A zero record is the weather's stock. Ranges (out of range or not finite
 * is refused):
 *   seed                   any; each weather mixes it its own way
 *   emitter, orientation   within +-1e6; orientation in degrees about X, Y, Z
 *   duration_ms            1..600000: the event's life
 *   speed                  0..1000 cells (world units) a second
 *   intensity              0..4      width     0.05..100 cells
 *   gravity                -1000..1000          scale     0.01..100
 *   opacity, strength      0..1      count     1..4096   rings  1..16
 *   lifetime_min_ms, lifetime_max_ms   1 <= min <= max <= 86400000
 *   running_ms             1..86400000: births spread evenly over it
 *   velocity               within +-1000        drag      0..100
 *   deposits               1..4096: the floor's individual deposits
 *   reemit                 at at_us in (0, 86400 s), count 1..4096 particles
 *                          of floor tile `tile` at velocity; the tile must
 *                          exist then, or the draw fails
 *   camera                 as nt_weather_view_camera checks it; stock
 *                          nt_weather_camera_default
 *   viewport_rows          0..1048576; stock is the frame's rows less four
 *                          (negative for a frame under four rows)
 *   repeat_us              1..86400 s: the weather's clock is now modulo it
 *   inks                   360 inks of the hue wheel, copied; stock is
 *                          nt_text_transition_wheel at lightness 0.83 and
 *                          chroma 0.1 */
typedef struct NtWeatherReemit {
    NtTimeUs at_us;
    uint32_t tile, count;
    NtVec3 velocity;
} NtWeatherReemit;

typedef struct NtWeatherOptions {
    uint32_t set;                   /* NtWeatherSet bits. */
    uint32_t seed;
    NtVec3 emitter, orientation;
    double duration_ms, speed, intensity, width, gravity, scale, opacity, strength;
    uint32_t count, rings;
    double lifetime_min_ms, lifetime_max_ms, running_ms;
    NtVec3 velocity;
    double drag;
    uint32_t deposits;
    NtWeatherReemit reemit;
    NtWeatherSettleInk settle_ink;
    void *settle_user;
    NtWeatherCamera camera;
    int32_t viewport_rows;
    NtTimeUs repeat_us;
    const NtRgba *inks;
} NtWeatherOptions;

typedef struct NtWeatherInfo {
    const char *name, *description;
    NtWeatherKind kind;
    uint32_t parameters;            /* The NtWeatherSet formula bits it takes. */
    NtVec3 emitter, orientation;    /* The stock emitter and orientation. */
    double duration_ms;             /* How long one event lasts; a stepped weather's particles may outlive it. */
} NtWeatherInfo;

size_t nt_weather_count(void);
NtResult nt_weather_info(size_t index, NtWeatherInfo *out);
/* The index of a weather by name; unknown names are INVALID_ARGUMENT. */
NtResult nt_weather_find(const char *name, size_t *index);

typedef struct NtWeather NtWeather;
/* Options are copied, inks included; NULL options are stock. */
NtResult nt_weather_create(const NtAllocator *allocator, const char *name, const NtWeatherOptions *options, NtWeather **out);
void nt_weather_destroy(NtWeather *weather);
/* Move the camera (a flight, an orbit) and the viewport between frames. */
NtResult nt_weather_set_camera(NtWeather *weather, const NtWeatherCamera *camera, int32_t viewport_rows);
/* The view a frame is drawn with: the frame's cells, the camera, the
 * viewport and the weather's clock. */
NtResult nt_weather_view(const NtWeather *weather, const NtLayerViewFrame *frame, NtWeatherView *out);
/* The sample stage (NtLayerViewDraw.draw) and the cell stage
 * (NtLayerViewPaint.paint); user is the weather. A weather is drawn by one
 * thread at a time. */
NtResult nt_weather_draw(void *weather, NtLayerRaster *raster, const NtLayerViewFrame *frame);
NtResult nt_weather_paint(void *weather, NtCellLayer *cells, const NtLayerViewFrame *frame);
NtResult nt_weather_layer(NtWeather *weather, NtLayerViewDraw *draw, NtLayerViewPaint *paint);

/* A stepped weather's simulation, run from the start to the frame's time
 * (re-emitting on the way); the emitter and the floor's deposits stay
 * readable until the next run or the weather's destruction. The fragment
 * owners the stock draw tags: 0x20000000 | slot + 1 for a particle,
 * 0x30000000 | slot + 1 for a deposit, 3 for every floor tile. */
NtResult nt_weather_simulate(NtWeather *weather, const NtLayerViewFrame *frame);
const NtParticleEmitter *nt_weather_emitter(const NtWeather *weather);
NtDeposits *nt_weather_deposits(NtWeather *weather);
/* The floor's merged tiles as the stock draw lays them: two half-block
 * triangles a tile 0.008 above the floor at 0.055 alpha a particle within
 * [0.08, 0.6], in the tile's ink. */
NtResult nt_weather_draw_tiles(NtWeather *weather, NtLayerRaster *raster, const NtLayerViewFrame *frame);

/* ---- Surface fields -----------------------------------------------------
 *
 * A field born at at_us that expands from a cell position (x, y) drifting
 * at (vx, vy) cells a second, optionally clipped to a declared surface
 * rectangle, live for life_us (or forever when continuous). Four
 * algorithms, each with a name: 0 silk-tide (a train of soft ripples in a
 * five-stop silk palette), 1 satin-rings (one Gaussian ring), 2 opal-fronts
 * (a ring of dots), 3 interference-tide (a linear band and a seeded spray).
 *
 * A field is drawn one of three ways:
 *   band    (optics 0, paint false) mixes the band curve into a raster's
 *           sample backgrounds: a band 2 * width wide around the radius
 *           2 * age * speed, under a falloff envelope (2: 1 / (1 + d^2), n:
 *           1 / (1 + |d|^n)), a cosine wave of the frequency with optional
 *           interference, in OKLCH ink drifting with distance and age;
 *           `rings` replaces the envelope with that many soft fronts.
 *   optics  (optics 1..4, paint false) mixes the curve of an algorithm's
 *           own optics instead (optics 3 only on its dotted ring).
 *   paint   (optics 1..4, paint true) paints the algorithm's painter on
 *           cells: an 80 x 44 tile centred on the field's position.
 * Each is the stock of a mode; nt_surface_field_stock fills one. */
typedef enum NtSurfaceFieldMode { NT_SURFACE_FIELD_BAND, NT_SURFACE_FIELD_OPTICS, NT_SURFACE_FIELD_PAINT } NtSurfaceFieldMode;

/* Ranges (refused otherwise): algorithm 0..3; optics 0..4, nonzero when
 * paint; finite x, y, vx, vy (velocity within +-100); width in (0, 2^31];
 * speed 0..1e6; strength 0..1; falloff 0..8; frequency 0..1000; phase
 * -3600..3600 degrees; interference 0..1; rings 0..16; a surface with a
 * positive width and height. inks, when set, are 360 inks of the hue wheel
 * the painters use (borrowed while drawn). */
typedef struct NtSurfaceField {
    uint32_t algorithm, optics;
    bool paint, continuous, surface;
    double x, y, width, speed, strength;
    NtTimeUs at_us, life_us;
    uint32_t falloff;
    double frequency, phase, interference, vx, vy;
    double surface_x, surface_y, surface_width, surface_height;
    uint32_t id, seed, rings;
    const NtRgba *inks;
} NtSurfaceField;

typedef struct NtSurfaceFieldInfo { const char *name, *description; } NtSurfaceFieldInfo;

size_t nt_surface_field_count(void);
NtResult nt_surface_field_info(size_t index, NtSurfaceFieldInfo *out);
NtResult nt_surface_field_find(const char *name, size_t *index);
/* The named field's stock in a mode, at (0, 0), born at zero, id 1:
 *   band    width 1.4, speed 8, strength 0.65, life 3 s
 *   optics  per algorithm width 1.5 / 1.7 / 0.25 / 1.2, speed 10 / 12 / 48
 *           / 20, strength 0.28 / 0.38 / 0.85 / 0.8, life 3.2 / 2.4 / 5 / 4.2 s
 *   paint   width as optics, speed 9 / 12 / 48 / 20, strength 1 / 0.6 / 0.85
 *           / 0.8, life 3.6 / 3.2 / 5 / 4.2 s, seed 1 / 1 / 2030 / 2030
 * with falloff 2 and frequency 100; band and optics seed nt_hash32(2031). */
NtResult nt_surface_field_stock(const char *name, NtSurfaceFieldMode mode, NtSurfaceField *out);
/* Whether the field is live at a time, and its centre then. */
NtResult nt_surface_field_live(const NtSurfaceField *field, NtTimeUs now, bool *live);
NtResult nt_surface_field_center(const NtSurfaceField *field, NtTimeUs now, double *x, double *y);
/* A band or optics field mixed into the raster's sample backgrounds; a
 * painted field draws nothing here. */
NtResult nt_surface_field_blend(const NtSurfaceField *field, NtTimeUs now, NtLayerRaster *raster);
/* A painted field on cells; other fields paint nothing here. */
NtResult nt_surface_field_paint(const NtSurfaceField *field, NtTimeUs now, NtCellLayer *cells);
/* The two as layer view stages; user is a const NtSurfaceField, borrowed. */
NtResult nt_surface_field_draw_layer(void *field, NtLayerRaster *raster, const NtLayerViewFrame *frame);
NtResult nt_surface_field_paint_layer(void *field, NtCellLayer *cells, const NtLayerViewFrame *frame);

/* ---- Electrical arcs ----------------------------------------------------
 *
 * A tree of up to 32 world points (the root's parent -1, every other's an
 * earlier point) whose leader grows from the root at speed from start_us +
 * delay_us, every branch starting when the leader reaches its parent; it
 * holds for hold_us, fades over fade_us, and repeats every period_us when
 * nonzero. Each segment is redrawn 30 times a second as twelve steps
 * jittered across it by up to jitter world units, and the whole arc
 * flickers on the same clock; drawn as layer raster lines at alpha, tagged
 * with owner 0x70000000 | id, braille sampled. */
typedef struct NtWeatherArcPoint { NtVec3 position; int32_t parent; } NtWeatherArcPoint;
typedef struct NtWeatherArc {
    uint32_t id, count;
    NtWeatherArcPoint points[32];
    double speed, jitter, alpha, flicker;     /* speed > 0; jitter >= 0; alpha, flicker 0..1 */
    NtTimeUs delay_us, hold_us, fade_us, period_us, start_us;
    uint32_t seed;
    NtRgba color;
} NtWeatherArc;
NtResult nt_weather_arc_draw(const NtWeatherView *view, const NtWeatherArc *arc, NtLayerRaster *raster);

#ifdef __cplusplus
}
#endif
#endif
