/* The Nocturne app kit: what the Studio and the Gallery share.
 *
 * Everything here is application code built on the public SDK: a colour
 * story, drawing helpers over a paint context, a braille plotter, springs
 * with a little state, and a run loop that drives the same tree in a
 * terminal, in a browser, or headless into frame dumps. Nothing in the kit
 * is private to the SDK; read it as an example of extending Nocturne. */
#ifndef NOCTURNE_APP_KIT_H
#define NOCTURNE_APP_KIT_H

#include <nocturne/animation.h>
#include <nocturne/component.h>
#include <nocturne/paint.h>
#include <nocturne/paint_mix.h>
#include <nocturne/shade.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- colour ---------------------------------------------------------- */

#define NK_RGB(hex) ((NtRgba){(uint8_t)((hex) >> 16), (uint8_t)((hex) >> 8), (uint8_t)(hex), 255})

/* A colour story: the handful of colours a whole application is drawn in,
 * one for each of the SDK's page palettes (<nocturne/page_palette.h>). */
typedef struct NkStory {
    const char *name, *subtitle;
    NtRgba ink;       /* the night itself */
    NtRgba deep;      /* a panel resting on it */
    NtRgba raised;    /* a panel lifted off it */
    NtRgba line;      /* hairlines */
    NtRgba faint, dim, text, bright;   /* four weights of type */
    NtRgba a, b, c, d, e;              /* the signature stops, in order */
    NtRgba good, warn, bad;
} NkStory;

enum { NK_STORY_VELVET, NK_STORY_TIDAL, NK_STORY_COPPER, NK_STORY_PEARL, NK_STORY_EMBER, NK_STORY_MOSS, NK_STORY_DUSK,
       NK_STORY_FROST, NK_STORY_COUNT };
const NkStory *nk_story(int index);
/* The story in force, cross-faded in OKLab while it changes. This is what a program draws its own words with, so the two
 * quiet weights of type are raised where the palette has them too dark to read: on a raised panel faint stands at
 * NK_FAINT_CONTRAST to 1 and dim at NK_DIM_CONTRAST to 1, or more. nk_story has the palette as it is, for a document. */
const NkStory *nk_now(void);
#define NK_FAINT_CONTRAST 4.5
#define NK_DIM_CONTRAST 6.0
/* The contrast of two opaque colours as WCAG 2 counts it, 1 to 21. */
double nk_contrast(NtRgba a, NtRgba b);
void nk_story_set(int index, NtTimeUs now);
void nk_story_tick(NtTimeUs now);
int nk_story_index(void);

NtRgba nk_alpha(NtRgba color, double alpha);
/* Perceptual mix (OKLab), t in [0,1]; alpha interpolates linearly. */
NtRgba nk_mix(NtRgba from, NtRgba to, double t);
NtRgba nk_oklch(double lightness, double chroma, double hue_degrees);
/* Lighten or darken in OKLab by a lightness delta. */
NtRgba nk_shift(NtRgba color, double lightness_delta);
/* The story's five stops as a continuous ramp, t wraps. */
NtRgba nk_ramp(const NkStory *story, double t);
/* Source-over in encoded sRGB. Nothing in the kit uses it now: every helper that
 * pre-flattens a translucent color (nk_thumb included) uses nk_flatten, so a
 * translucent color shows what the presenter would show. Kept for applications
 * that blend on purpose in encoded space. */
NtRgba nk_over(NtRgba below, NtRgba above);
/* Source-over in linear light, as the terminal presenter flattens a cell
 * (docs/CONTRACTS.md, presentation). What a frame dump and the web page
 * show for a translucent color must be this, not nk_over. */
NtRgba nk_flatten(NtRgba below, NtRgba above);

/* ---- drawing --------------------------------------------------------- */

typedef struct NkInk {
    NtPaintContext *paint;
    int ox, oy;                 /* added to every coordinate */
    int x0, y0, x1, y1;         /* clip, in the caller's coordinates (x1, y1 exclusive) */
    NtTimeUs now;
    double t;                   /* now in seconds */
    bool still;                 /* reduced motion */
} NkInk;

NkInk nk_ink(NtPaintContext *paint, NtCellSize assigned);
/* A sub-region: coordinates become relative to (x, y) and clip to it. */
NkInk nk_sub(const NkInk *ink, int x, int y, int w, int h);
int nk_w(const NkInk *ink);
int nk_h(const NkInk *ink);

void nk_fill(const NkInk *ink, int x, int y, int w, int h, NtRgba color);
/* One glyph (a NUL-terminated cluster). A zero-alpha background keeps what is beneath. */
void nk_glyph(const NkInk *ink, int x, int y, const char *glyph, NtRgba fg, NtRgba bg);
void nk_scalar(const NkInk *ink, int x, int y, uint32_t scalar, NtRgba fg, NtRgba bg);

enum { NK_LEFT, NK_CENTER, NK_RIGHT };
typedef struct NkType {
    NtRgba fg, bg;              /* bg alpha 0: transparent */
    NtRgba fg_to;               /* with gradient: the far-end colour */
    bool gradient;
    int spacing;                /* blank cells between clusters (tracking) */
    int max;                    /* columns available; zero: to the clip. Longer text ends in an ellipsis */
    int align;                  /* within max */
    double reveal;              /* 0..1 of the clusters shown; zero means all (use reveal_on) */
    bool reveal_on;
} NkType;
/* Returns the columns the text occupies. */
int nk_type(const NkInk *ink, int x, int y, const char *text, const NkType *type);
int nk_text(const NkInk *ink, int x, int y, const char *text, NtRgba fg);
int nk_textf(const NkInk *ink, int x, int y, NtRgba fg, const char *format, ...);
int nk_spaced(const NkInk *ink, int x, int y, const char *text, NtRgba fg);
int nk_measure(const char *text, int spacing);

/* Frames. A sheen is a highlight travelling round the perimeter. */
typedef struct NkFrame {
    NtRgba line, line_to;       /* perimeter gradient from top-left to bottom-right */
    NtRgba sheen;               /* alpha 0: none */
    double sheen_at;            /* 0..1 round the perimeter */
    double sheen_width;         /* fraction of the perimeter; zero: 0.12 */
    bool square, heavy;
} NkFrame;
void nk_frame(const NkInk *ink, int x, int y, int w, int h, const NkFrame *frame);

/* Glass: what is beneath is pulled toward tint (ink too), so content behind
 * stays visible but quiet. veil is 0 (clear) to 1 (opaque tint). */
void nk_glass(const NkInk *ink, int x, int y, int w, int h, NtRgba tint, double veil);
/* A soft light: cells near (cx, cy) are lifted toward color. Radius in cells (x), aspect corrected. */
void nk_glow(const NkInk *ink, double cx, double cy, double radius, NtRgba color, double strength);

/* A horizontal bar with eighth-cell resolution. value in [0,1]. */
void nk_bar(const NkInk *ink, int x, int y, int w, double value, NtRgba fill, NtRgba track);

/* Erase every glyph in a region and fill it: an opaque backing. */
void nk_clear(const NkInk *ink, int x, int y, int w, int h, NtRgba color);
/* Copy a region of a frame, cell for cell, at an opacity (the SDK's panel projection). */
void nk_blit(const NkInk *ink, int x, int y, int w, int h, const NtFrame *source, double opacity);
/* A soft miniature of a whole frame in w by h cells: each half-cell is the
 * area average of the source cells it covers, so text reads as texture the
 * way an out-of-focus screen does. fade pulls the result toward fade_to.
 *
 * Translucent cell colors are flattened in linear light (nk_flatten), as the
 * presenter does. The rest is an estimate and is done on encoded sRGB values:
 * a glyph inks a guessed share of each half cell (glyph_cover), the foreground
 * is mixed with the background by that share, the shares are averaged over the
 * source cells, and fade is a mix toward fade_to. Those constants were chosen
 * by eye on encoded values, so the miniature is not a linear-light rendering
 * of the frame; only a cell with no glyph (a fill or a panel) is exact. */
void nk_thumb(const NkInk *ink, int x, int y, int w, int h, const NtFrame *source, NtRgba fade_to, double fade);

/* One line of source with enough colour to read at a glance (comments,
 * strings, numbers, keywords and calls), up to max columns. */
void nk_code(const NkInk *ink, int x, int y, const char *line, size_t n, int max);

/* ---- braille plotting ------------------------------------------------ */

typedef struct NkDots {
    int w, h;                   /* cells; the dot grid is 2w by 4h */
    uint8_t *bits;
    NtRgba *color;
    uint8_t *weight;
} NkDots;
bool nk_dots_init(NkDots *dots, int w, int h);
void nk_dots_free(NkDots *dots);
void nk_dots_clear(NkDots *dots);
void nk_dot(NkDots *dots, int px, int py, NtRgba color);
void nk_dots_line(NkDots *dots, double x0, double y0, double x1, double y1, NtRgba color);
/* Draw the cells that hold dots over what is beneath. */
void nk_dots_draw(const NkDots *dots, const NkInk *ink, int x, int y);

/* ---- motion ---------------------------------------------------------- */

/* A critically damped spring that remembers its own clock. */
typedef struct NkSpring { NtSpring spring; bool live; double response; } NkSpring;
void nk_spring_set(NkSpring *spring, double value, double response_seconds, NtTimeUs now);
void nk_spring_to(NkSpring *spring, double target, NtTimeUs now);
double nk_spring_at(const NkSpring *spring, NtTimeUs now);
bool nk_spring_moving(const NkSpring *spring, NtTimeUs now);
double nk_clamp(double v, double lo, double hi);
double nk_smooth(double t);
/* A cheap value-noise in [0,1], smooth in x, y and t. */
double nk_noise(double x, double y, double t);
uint32_t nk_hash(uint32_t x);

/* ---- hit regions ----------------------------------------------------- */

/* Immediate-mode hit testing for a component that draws many targets: it
 * registers a rectangle per target while painting and asks which one a
 * pointer event landed on. */
typedef struct NkHit { int x, y, w, h; int id, data; } NkHit;
typedef struct NkHits { NkHit items[1024]; int count; } NkHits;
void nk_hits_clear(NkHits *hits);
void nk_hits_add(NkHits *hits, const NkInk *ink, int x, int y, int w, int h, int id, int data);
/* The topmost (last added) region containing the point, or NULL. */
const NkHit *nk_hits_at(const NkHits *hits, int x, int y);

/* A root component that lays every child over the whole window, in mount
 * order: a sky, then the application, then whatever floats above it. */
NtResult nk_shell_mount(NtTree *tree, NtNodeId *out);

/* ---- the run loop ---------------------------------------------------- */

typedef struct NkApp NkApp;
typedef struct NkAppOptions {
    const char *name;           /* window and page title */
    NtTree *tree;
    NtRgba matte;
    /* Called once per frame before the tree is ticked and published. */
    void (*frame)(void *user, NtTimeUs now, NtCellSize size);
    void *user;
    NtCellSize size;            /* headless, web-only and first window size; zero: 132x40 */
} NkAppOptions;

/* Parses the common flags, then runs until nk_app_quit (nk_run, in
 * nk_run.h, with the same flags):
 *   (none), --tui          the terminal on stdin/stdout
 *   --gui                  a native window (builds with GTK 4); with --tui,
 *                          the terminal and the window show one tree
 *   --serve [PORT]         also serve the same tree to browsers
 *   --web-only [PORT]      no terminal at all
 *   --size CxR             frame size for headless and web-only runs, and
 *                          the window's first size
 *   --script FILE          headless: run a script of input and dump steps
 *   --dump PATH            headless: write the last frame as cells
 *   --record DIR           headless: write every frame as DIR/frame-NNNN.cells
 *   --fps N --seconds S    headless clock (default 30 fps, 4 s)
 *   --reduced              reduced motion
 *   --color MODE           mono, indexed or truecolor for the terminal
 * --gui is refused in a build without GTK 4 and together with --serve or
 * --web-only. Unknown flags are left in argv (argc is updated) for the
 * application. */
int nk_app_run(const NkAppOptions *options, int *argc, char **argv);

/* The command line before anything opens: --help and -h print usage, and an
 * argument that is none of the kit's options and none of the program's own is
 * refused with a sentence. own lists the program's options, each with a '='
 * after it when it takes a value ("--exhibit="), and ends with NULL. Returns
 * -1 to go on, or the status to leave with. */
int nk_app_options(const char *program, const char *usage, const char *const *own, int argc, char **argv);
void nk_app_quit(void);
/* Ask the host to open an address: a page opens it; a terminal has nowhere to. */
void nk_app_open(const char *url);
/* Text to the clipboard of where the last key or press came from: the terminal's, the window's or the page's. False
 * where there is none. */
bool nk_app_copy(const char *text, size_t bytes);
/* ---- what a host draws itself ---------------------------------------- *
 *
 * A host may have something finer than cells. A web page has the screen's own
 * pixels, so its presenter can draw a starry sky from a camera and a list of
 * stars, a word from the strokes of its pen, and hang other programs in the
 * places a program keeps for them. nk_app_draws says whether this host takes a
 * part. If it does, the program leaves that part out of its cells and hands
 * over its numbers; if not (every terminal and window, and a page that says
 * nothing), the program draws the part in cells. The picture is the same one
 * either way: the same camera, stars, strokes and clock. */
typedef enum NkPart {
    NK_PART_SKY,                /* what nk_sky.h says: the camera, the drift, the haze */
    NK_PART_STARS,              /* its stars, NK_STAR_NUMBERS each */
    NK_PART_HAZE,               /* its haze's colours, a table */
    NK_PART_WORD,               /* a word being written: the program's own numbers */
    NK_PART_STROKES,            /* the word's strokes */
    NK_PART_LIGHTS,             /* soft lights on the sky, NK_LIGHT_NUMBERS each: x, y and radius in cells, strength, red, green, blue */
    NK_PART_SCREENS,            /* places for other programs, NK_SCREEN_NUMBERS each */
    NK_PART_COUNT
} NkPart;
enum { NK_LIGHT_NUMBERS = 7, NK_SCREEN_NUMBERS = 9 };
/* NK_PART_STARS and NK_PART_HAZE go with NK_PART_SKY, NK_PART_STROKES and NK_PART_LIGHTS with NK_PART_WORD. */
bool nk_app_draws(NkPart part);
/* The part's numbers from now on. The host copies them, and draws again only if they differ from the last. */
void nk_app_part(NkPart part, const float *numbers, size_t count);
/* The names that numbers refer to by index (a screen's program). Borrowed for the program's life. */
void nk_app_names(const char *const *names, size_t count);
/* True for a key that types a character. The tree delivers a key's text only
 * when the key was not consumed, so a component that wants the text (it is
 * editing, or it forwards input to a scene) must leave such a key unconsumed.
 * Where the scene consumed the key itself (a modal editor inserts from it) the
 * text must not follow as well, or the character is typed twice. */
static inline bool nk_key_types(const NtEvent *event)
{
    const uint32_t chord = NT_MOD_ALT | NT_MOD_CONTROL | NT_MOD_SUPER | NT_MOD_HYPER | NT_MOD_META;
    return event->kind == NT_EVENT_KEY && event->data.key.state != NT_KEY_RELEASE && !(event->data.key.modifiers & chord) &&
           event->data.key.key >= 0x20 && event->data.key.key != 0x7f && event->data.key.key < 0x110000;
}
bool nk_app_reduced(void);
bool nk_app_headless(void);
/* Whether what is drawn goes out in true colour: false where the terminal says it shows fewer, or --color says so. */
bool nk_app_truecolor(void);
/* True while a check asks for every frame to be drawn whether or not anything changed: the page's nw_every_frame,
 * or NK_EVERY_FRAME=1 in a terminal program's environment. */
bool nk_app_every_frame(void);
/* How long a program waits between two steps of a motion it paces itself: usual, except where the host has a processor
 * to give it and asks for a step in every picture its display shows (NK_PACE=display in the program's environment, as
 * the exhibits on the front page have it). Then it is the shortest time there is. In a terminal it is a whole number of
 * the pictures that are shown, less a half so that it is over when the last of them comes, and one in each where they
 * come less often than sixty a second. */
NtTimeUs nk_app_step(NtTimeUs usual);
/* A scene's frame at size: nt_scene_render, except that under nk_app_every_frame the scene is painted whether or not
 * anything changed, as every render was before a scene kept its unchanged frame. The unchanged-frame checks compare
 * the two. */
struct NtScene;
NtResult nk_scene_render(struct NtScene *scene, NtCellSize size, const NtFrame **frame);
/* How many scene renders there have been, or how many of them kept the scene's last frame instead of painting: for
 * the speed measurement. */
unsigned long nk_scene_renders(bool kept);
/* Write a frame as "x y scalar fg bg lead" rows, colours flattened over matte. */
bool nk_dump_frame(const NtFrame *frame, NtRgba matte, const char *path);

#ifdef __cplusplus
}
#endif
#endif
