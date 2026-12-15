/* The colour picker: one sheet for a colour in any space the scene takes.
 *
 * A space with a hue has a field of its other two channels, two samples to a
 * cell in height, and every space has a track for each channel, painted with
 * the colours it leads to, and one for alpha. The sheet stands over the desk,
 * so that the stage beside it shows each change. What a screen cannot show is
 * drawn dark, and the nearest colour it can show is one key away.
 *
 * Under them stand the colours that go with it: the complement, the split
 * complement, the triad, the neighbours, a lighter and a darker step, worked
 * out in OKLCH at the same lightness with as much chroma as a screen shows,
 * and a text colour that can be read on it. One press takes any of them.
 *
 * The last tab has colours to choose from: the eight colour stories a screen can have, then the palettes the SDK
 * ships (palettes/nocturne.json). A press on one shows its colours, a press on a colour takes it, and u gives the
 * screen the story that is shown.
 *
 * The samples of the field and the tracks are kept: they are computed again
 * only when the colour, the size or the room's own colours change, so a picker
 * nobody moves computes nothing and draws the same cells. */
#include "studio.h"

#include <nocturne/page_palette.h>
#include <nocturne/palette.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HIT_BOX = 1, HIT_SPACE, HIT_FIELD, HIT_TRACK, HIT_VALUE, HIT_ENTRY, HIT_NEAREST, HIT_STORY, HIT_MATCH, HIT_KEEP, HIT_BACK, HIT_PALETTE,
       HIT_GIVE };
enum { PART_SPACES, PART_PALETTE, PART_STORY, PART_FIELD, PART_CHANNEL, PART_ALPHA = PART_CHANNEL + 4, PART_ENTRY, PART_MATCH, PARTS };
enum { ALPHA = 4, TAB_STORY = 7, TABS = 8 };

/* The tabs, OKLCH first; at is the letter of the name that is its key. A narrow window has the short names. */
static const struct { int space; const char *name, *brief; int at; char key; } tabs[TABS] = {
    {NT_COLOR_OKLCH, "OKLCH", "OKLCH", 0, 'o'}, {NT_COLOR_OKLAB, "OKLab", "OKLab", 2, 'l'}, {NT_COLOR_SRGB, "sRGB", "sRGB", 1, 'r'},
    {NT_COLOR_LINEAR_SRGB, "linear RGB", "linear", 1, 'i'}, {NT_COLOR_HSL, "HSL", "HSL", 0, 'h'}, {NT_COLOR_HSV, "HSV", "HSV", 2, 'v'},
    {NT_COLOR_CMYK, "CMYK", "CMYK", 0, 'c'}, {-1, "story colours", "story", 0, 's'},
};

/* The colours that go with one: the name over each group, how wide it is drawn, and the colours in it. */
enum { GROUPS = 7, MATCH_LIGHTER = 7, MATCH_DARKER = 8, MATCH_TEXT = 9, HUE_GROUPS = 4 };
static const struct { const char *name, *brief; int width, narrow, first, count; } groups[GROUPS] = {
    {"complement", "opposite", 10, 8, 0, 1}, {"split complement", "split", 16, 7, 1, 2}, {"triad", "triad", 7, 7, 3, 2},
    {"neighbours", "near", 10, 7, 5, 2}, {"lighter", "light", 7, 5, MATCH_LIGHTER, 1}, {"darker", "dark", 6, 4, MATCH_DARKER, 1},
    {"text on it", "text", 10, 8, MATCH_TEXT, 1},
};
/* How far round the hues each of the first seven is. */
static const double turns[MATCH_LIGHTER] = {180, 150, 210, 120, 240, -30, 30};

/* The channels a space's field has across and up, and the one it is drawn at; none: the space has tracks alone. */
static const struct { int across, up, fixed; } fields[7] = {
    [NT_COLOR_SRGB] = {-1, -1, -1}, [NT_COLOR_LINEAR_SRGB] = {-1, -1, -1}, [NT_COLOR_CMYK] = {-1, -1, -1},
    [NT_COLOR_HSL] = {1, 2, 0}, [NT_COLOR_HSV] = {1, 2, 0}, [NT_COLOR_OKLAB] = {1, 2, 0}, [NT_COLOR_OKLCH] = {1, 0, 2},
};

static int tab_of(int space)
{
    for (int i = 0; i < TAB_STORY; ++i) if (tabs[i].space == space) return i;
    return 0;
}

static bool perceptual(int space) { return space == NT_COLOR_OKLAB || space == NT_COLOR_OKLCH; }

/* ---- the colour ------------------------------------------------------ */

static double *channel_of(NtColor *color, int channel) { return channel == ALPHA ? &color->alpha : &color->channel[channel]; }

/* A channel's slider. Chroma, a and b go as far as a screen shows; a typed value may go beyond. */
static Slide slide_for(int space, int channel)
{
    double low = 0, high = 1;
    if (channel != ALPHA) {
        const Field *field = color_channel_field(space, channel);
        low = field->minimum;
        high = field->maximum;
        if (space == NT_COLOR_OKLCH && channel == 1) high = 0.34;
        if (space == NT_COLOR_OKLAB && channel > 0) { low = -0.34; high = 0.34; }
    }
    return slide_of(false, true, low, high, 0);
}

/* What a screen shows for it, opaque. */
static NtRgba shown(NtColor color, int gamut)
{
    NtRgba out = {0, 0, 0, 255};
    color.alpha = 1.0;
    (void)nt_color_to_rgba(color, gamut == 1 ? NT_GAMUT_REDUCE_CHROMA : NT_GAMUT_CLIP, &out);
    return out;
}

static bool in_gamut(NtColor color)
{
    NtColor rgb;
    return nt_color_convert(color, NT_COLOR_SRGB, NT_GAMUT_REJECT, &rgb) == NT_RESULT_OK;
}

/* Whether a screen shows something else. A colour on the very edge is written to four places, which may fall a hair
 * outside: what is shown is then that colour, and it is not marked. */
static bool outside(NtColor color)
{
    if (!perceptual((int)color.space) || in_gamut(color)) return false;
    NtColor lab, rgb, back;
    if (nt_color_convert(color, NT_COLOR_OKLAB, NT_GAMUT_CLIP, &lab) != NT_RESULT_OK ||
        nt_color_convert(color, NT_COLOR_SRGB, NT_GAMUT_CLIP, &rgb) != NT_RESULT_OK ||
        nt_color_convert(rgb, NT_COLOR_OKLAB, NT_GAMUT_CLIP, &back) != NT_RESULT_OK) return true;
    double far = 0;
    for (int k = 0; k < 3; ++k) far += (lab.channel[k] - back.channel[k]) * (lab.channel[k] - back.channel[k]);
    return sqrt(far) > 0.003;
}

static bool to_space(NtColor *color, int space, int gamut)
{
    NtColor out;
    if ((int)color->space == space) return true;
    if (nt_color_convert(*color, (NtColorSpace)space, gamut == 1 ? NT_GAMUT_REDUCE_CHROMA : NT_GAMUT_CLIP, &out) != NT_RESULT_OK) return false;
    *color = out;
    return true;
}

/* The nearest colour a screen shows: the same lightness and hue with less chroma. */
static NtColor nearest(NtColor color)
{
    NtColor rgb, out = color;
    if (nt_color_convert(color, NT_COLOR_SRGB, NT_GAMUT_REDUCE_CHROMA, &rgb) == NT_RESULT_OK) {
        out = rgb;
        (void)to_space(&out, (int)color.space, 0);
    }
    return out;
}

/* The colour goes to the row; where the row does not take it, the status line says why. */
static void put(Studio *studio)
{
    ColorSheet *c = &studio->colors;
    char *json = color_write(c->color, c->hex_only ? -1 : (int)c->color.space, c->hex_only ? -1 : c->gamut);
    if (json) (void)form_set(studio, &c->row, json);
    free(json);
}

static void set_channel(Studio *studio, int channel, double value)
{
    ColorSheet *c = &studio->colors;
    double *slot = channel_of(&c->color, channel);
    if (channel == ALPHA && c->hex_only) { studio_status(studio, false, "%s is written #rrggbb, which has no alpha.", c->row.label); return; }
    if (*slot == value) return;
    *slot = value;
    put(studio);
}

static void step_channel(Studio *studio, int channel, double presses, uint32_t modifiers)
{
    ColorSheet *c = &studio->colors;
    const int space = (int)c->color.space;
    const Slide slide = slide_for(space, channel);
    double value = *channel_of(&c->color, channel) + presses * slide_key(&slide, modifiers);
    const Field *field = channel == ALPHA ? color_alpha_field() : color_channel_field(space, channel);
    if (field->maximum == 360.0) value -= floor(value / 360.0) * 360.0;     /* a hue goes round */
    else value = nk_clamp(value, field->minimum, field->maximum);
    set_channel(studio, channel, value);
}

static bool has_field(const ColorSheet *c) { return c->tab != TAB_STORY && fields[c->color.space].across >= 0; }
static int first_part(const ColorSheet *c) { return c->tab == TAB_STORY ? PART_STORY : has_field(c) ? PART_FIELD : PART_CHANNEL; }

static bool part_there(const ColorSheet *c, int part)
{
    if (part == PART_SPACES || part == PART_ENTRY || part == PART_MATCH || part == PART_ALPHA) return true;
    if (part == PART_PALETTE || part == PART_STORY) return c->tab == TAB_STORY;
    if (c->tab == TAB_STORY) return false;
    if (part == PART_FIELD) return has_field(c);
    return part >= PART_CHANNEL && part < PART_CHANNEL + color_channel_count((int)c->color.space);
}

static void show_tab(Studio *studio, int tab)
{
    ColorSheet *c = &studio->colors;
    tab = (tab + TABS) % TABS;
    c->typing = false;
    if (tab == c->tab) return;
    if (tab != TAB_STORY && (int)c->color.space != tabs[tab].space) {
        /* The same look in the other space. A row written as #rrggbb stays so. */
        if (!to_space(&c->color, tabs[tab].space, c->gamut)) return;
        if (!c->hex_only) put(studio);
    }
    c->tab = tab;
    if (c->part != PART_SPACES) c->part = first_part(c);
}

/* ---- the palettes ----------------------------------------------------- */

enum { STORY_ROLES = 16, PALETTE_COLORS = 18, PALETTE_NAME = 48 };
extern const char embedded_palettes_json[];
static NtPaletteSet *shipped;

static int palette_count(void)
{
    if (!shipped) (void)nt_palette_set_decode_json((NtByteView){embedded_palettes_json, strlen(embedded_palettes_json)}, NULL, NULL, &shipped);
    return NK_STORY_COUNT + (int)nt_palette_set_count(shipped);
}

/* The colours of one of them, with what each is called, and its name: the stories first, then the shipped palettes, whose
 * colours are called by their #rrggbb, and after them the ground and the text it was made for. */
typedef struct Palette { int count, own; NtRgba color[PALETTE_COLORS]; char called[PALETTE_COLORS][12], name[PALETTE_NAME]; } Palette;

static Palette palette_at(int index)
{
    Palette p = {0};
    if (index < NK_STORY_COUNT) {
        const char *names[STORY_ROLES];
        p.count = p.own = story_colors(index, p.color, names);
        for (int k = 0; k < p.count; ++k) snprintf(p.called[k], sizeof p.called[k], "%s", names[k]);
        snprintf(p.name, sizeof p.name, "%s", nk_story(index)->name);
        return p;
    }
    NtNamedPalette named;
    if (nt_palette_set_entry(shipped, (size_t)(index - NK_STORY_COUNT), &named) != NT_RESULT_OK) return p;
    /* "Titanium", and of "Soft Gold / quiet money" the first half. */
    int n = 0;
    while (n < (int)named.name.count && strncmp(named.name.data + n, " / ", 3)) ++n;
    snprintf(p.name, sizeof p.name, "%.*s", n, (const char *)named.name.data);
    for (size_t k = 0; k < named.colors.count && p.count < STORY_ROLES; ++k, ++p.count) {
        const NtRgba at = named.colors.colors[k];
        p.color[p.count] = at;
        snprintf(p.called[p.count], sizeof p.called[0], "#%02x%02x%02x", at.red, at.green, at.blue);
    }
    p.own = p.count;
    if (named.background.alpha) { p.color[p.count] = named.background; snprintf(p.called[p.count++], sizeof p.called[0], "ground"); }
    if (named.ink.alpha) { p.color[p.count] = named.ink; snprintf(p.called[p.count++], sizeof p.called[0], "text"); }
    return p;
}

/* Another palette is shown, and the list moves so far that it is in sight. */
static void show_palette(ColorSheet *c, int index)
{
    const int count = palette_count();
    c->palette = index < 0 ? 0 : index >= count ? count - 1 : index;
    if (c->palette < c->palette_first) c->palette_first = c->palette;
    if (c->palette_rows > 0 && c->palette >= c->palette_first + c->palette_rows) c->palette_first = c->palette - c->palette_rows + 1;
    const int colors = palette_at(c->palette).count;
    if (c->story >= colors) c->story = colors - 1;
}

static void give_story(Studio *studio)
{
    ColorSheet *c = &studio->colors;
    if (c->palette < NK_STORY_COUNT) studio_take_story(studio, c->palette);
    else studio_status(studio, false, "%s is a list of colours, not a story a screen can have. The first %d are.", palette_at(c->palette).name, NK_STORY_COUNT);
}

static void take_story(Studio *studio, int index)
{
    ColorSheet *c = &studio->colors;
    const Palette palette = palette_at(c->palette);
    if (index < 0 || index >= palette.count) return;
    /* Another colour, as solid as the one before it. */
    const double alpha = c->color.alpha;
    c->story = index;
    c->color = nt_color_from_rgba(palette.color[index]);
    (void)to_space(&c->color, NT_COLOR_OKLCH, 0);
    c->color.alpha = alpha;
    put(studio);
}

/* ---- the colours that go with it ------------------------------------- */

static bool same_color(NtColor a, NtColor b)
{
    return a.space == b.space && a.channel[0] == b.channel[0] && a.channel[1] == b.channel[1] && a.channel[2] == b.channel[2] &&
           a.channel[3] == b.channel[3];
}

/* How much light a colour gives, 0 to 1, and how far apart two are: 1 to 21. Text is read from 4.5. */
static double luminance(NtRgba color)
{
    NtColor linear;
    color.alpha = 255;
    if (nt_color_convert(nt_color_from_rgba(color), NT_COLOR_LINEAR_SRGB, NT_GAMUT_CLIP, &linear) != NT_RESULT_OK) return 0;
    return 0.2126 * linear.channel[0] + 0.7152 * linear.channel[1] + 0.0722 * linear.channel[2];
}

static double apart(NtRgba a, NtRgba b)
{
    const double x = luminance(a), y = luminance(b);
    return (fmax(x, y) + 0.05) / (fmin(x, y) + 0.05);
}

/* A text colour for a ground: nearly white or nearly black with a little of its hue, whichever is further from it,
 * and white or black where that is not far enough. */
static NtColor text_for(NtColor ground, NtRgba on, double *far)
{
    NtColor best = ground;
    *far = 0;
    for (int plain = 0; plain < 2 && *far < 4.5; ++plain)
        for (int dark = 0; dark < 2; ++dark) {
            NtColor text = {.space = NT_COLOR_OKLCH, .alpha = 1, .channel = {plain ? !dark : dark ? 0.2 : 0.97, 0, ground.channel[2], 0}};
            if (!plain) text.channel[1] = fmin(ground.channel[1], dark ? 0.04 : 0.02);
            text = nearest(text);
            const double ratio = apart(shown(text, 0), on);
            if (ratio > *far) { *far = ratio; best = text; }
        }
    return best;
}

/* Worked out again only for another colour. One of them taken leaves them as they are: they go with the colour they
 * were made for, so another can be tried. */
static void matches_for(ColorSheet *c)
{
    if (!(c->match_kept && same_color(c->color, c->match_took))) c->match_kept = false;
    const NtColor of = c->match_kept ? c->match_of : c->color;
    if (c->match_known && same_color(of, c->match_of)) return;
    c->match_of = of;
    c->match_known = true;
    NtColor base = of;
    base.alpha = 1;
    (void)to_space(&base, NT_COLOR_OKLCH, 0);
    c->match_grey = base.channel[1] < 0.02;
    for (int k = 0; k < MATCH_TEXT; ++k) {
        NtColor one = base;
        if (k < MATCH_LIGHTER) {
            one.channel[2] += turns[k];
            one.channel[2] -= floor(one.channel[2] / 360.0) * 360.0;
        } else one.channel[0] = nk_clamp(one.channel[0] + (k == MATCH_LIGHTER ? 0.1 : -0.1), 0, 1);
        c->match[k] = nearest(one);
    }
    c->match[MATCH_TEXT] = text_for(base, shown(of, c->gamut), &c->match_far);
    for (int k = 0; k < MATCHES; ++k) c->match_shown[k] = shown(c->match[k], 0);
}

/* The colour that match k is here: as solid as this one, in this space. A text colour is solid: it is there to be read. */
static NtColor match_color(const ColorSheet *c, int k)
{
    NtColor color = c->match[k];
    color.alpha = 1;
    (void)to_space(&color, (int)c->color.space, 0);
    if (k != MATCH_TEXT) color.alpha = c->color.alpha;
    return color;
}

static void take_match(Studio *studio, int k)
{
    ColorSheet *c = &studio->colors;
    if (k < 0 || k >= MATCHES) return;
    c->match_at = k;
    c->color = c->match_took = match_color(c, k);
    c->match_kept = true;
    put(studio);
}

static void copy_match(Studio *studio, int k)
{
    ColorSheet *c = &studio->colors;
    char *json = color_write(match_color(c, k), c->hex_only ? -1 : (int)c->color.space, -1), words[160] = "";
    color_words(json, words, sizeof words);
    free(json);
    int at = 0;
    while (at + 1 < GROUPS && k >= groups[at + 1].first) ++at;
    (void)studio_copy(studio, words, groups[at].name);
}

static void take_nearest(Studio *studio)
{
    ColorSheet *c = &studio->colors;
    if (!outside(c->color)) return;
    c->color = nearest(c->color);
    put(studio);
}

/* What was typed for the part in focus. */
static void take_typed(Studio *studio)
{
    ColorSheet *c = &studio->colors;
    c->typing = false;
    if (!c->typed[0]) return;
    if (c->part == PART_ENTRY) {
        char *json = color_typed(c->typed, c->hex_only);
        NtColor color;
        bool hex;
        if (!json || !color_read(json, &color, NULL, &hex)) {
            studio_status(studio, true, c->hex_only ? "%s takes a colour as #rrggbb." : "%s takes #rrggbb or #rrggbbaa, or a space and its channels: oklch 0.7 0.12 250, hsl 200 0.5 0.6 0.8.",
                          c->row.label);
            free(json);
            return;
        }
        free(json);
        /* #rrggbb goes into the space in use; a named space is gone to. */
        if (hex) (void)to_space(&color, (int)c->color.space, 0);
        c->color = color;
        c->tab = tab_of((int)color.space);
        c->part = first_part(c);
        put(studio);
        return;
    }
    const int channel = c->part - PART_CHANNEL;
    const Field *field = channel == ALPHA ? color_alpha_field() : color_channel_field((int)c->color.space, channel);
    double value;
    if (!sj_number(c->typed, &value) || !isfinite(value)) { studio_status(studio, true, "%s takes a number.", field->name); return; }
    set_channel(studio, channel, nk_clamp(value, field->minimum, field->maximum));
}

/* ---- painting -------------------------------------------------------- */

static NtRgba sample(ColorSheet *c, NtColor color, NtRgba ground)
{
    ++c->samples;
    const NtRgba out = shown(color, 0);
    return !perceptual((int)color.space) || in_gamut(color) ? out : nk_mix(ground, out, 0.2);
}

static bool same_rgba(NtRgba a, NtRgba b) { return a.red == b.red && a.green == b.green && a.blue == b.blue && a.alpha == b.alpha; }

static void field_samples(ColorSheet *c, int w, int rows, NtRgba ground)
{
    const int space = (int)c->color.space, across = fields[space].across, up = fields[space].up, fixed = fields[space].fixed;
    if (c->field_w == w && c->field_rows == rows && (int)c->field_color.space == space && c->field_color.channel[fixed] == c->color.channel[fixed] &&
        same_rgba(c->field_ground, ground)) return;
    const Slide x = slide_for(space, across), y = slide_for(space, up);
    NtColor color = c->color;
    for (int j = 0; j < rows; ++j)
        for (int i = 0; i < w; ++i) {
            color.channel[across] = x.low + (x.high - x.low) * i / (w - 1);
            color.channel[up] = y.high - (y.high - y.low) * j / (rows - 1);
            c->field[j * w + i] = sample(c, color, ground);
        }
    c->field_w = w;
    c->field_rows = rows;
    c->field_color = c->color;
    c->field_ground = ground;
}

static void track_samples(ColorSheet *c, int w, NtRgba ground)
{
    if (c->track_w == w && same_color(c->track_color, c->color) && same_rgba(c->track_ground, ground)) return;
    const int space = (int)c->color.space, count = color_channel_count(space);
    for (int k = 0; k < count; ++k) {
        const Slide slide = slide_for(space, k);
        NtColor color = c->color;
        for (int i = 0; i < w * 2; ++i) {
            color.channel[k] = slide.low + (slide.high - slide.low) * i / (w * 2 - 1);
            c->track[k][i] = sample(c, color, ground);
        }
    }
    c->track_w = w;
    c->track_color = c->color;
    c->track_ground = ground;
}

/* Black or white, whichever is read on it. */
static NtRgba on_color(NtRgba ground)
{
    return 0.299 * ground.red + 0.587 * ground.green + 0.114 * ground.blue > 140.0 ? (NtRgba){0, 0, 0, 255} : (NtRgba){255, 255, 255, 255};
}

/* The board a clear colour is seen on. */
static NtRgba board(int x, int y) { return ((x >> 1) + y) & 1 ? (NtRgba){96, 96, 96, 255} : (NtRgba){160, 160, 160, 255}; }

static void swatch(const NkInk *ink, int x, int y, int w, int h, NtRgba color)
{
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) nk_fill(ink, x + i, y + j, 1, 1, color.alpha == 255 ? color : nk_flatten(board(i, j), color));
}

static void value_text(const ColorSheet *c, int channel, char *out, size_t capacity)
{
    double value = channel == ALPHA ? c->color.alpha : c->color.channel[channel];
    const double scale = channel != ALPHA && color_channel_field((int)c->color.space, channel)->maximum > 10 ? 100.0 : 10000.0;
    value = floor(value * scale + 0.5) / scale;
    sj_number_text(value == 0 ? 0 : value, out, capacity);
}

/* A channel's name, number and track: the track under them, or between them on one line. */
static void paint_track(ColorSheet *c, const NkInk *ink, int x, int y, int w, int channel, bool focus, bool line)
{
    const NkStory *s = nk_now();
    const int space = (int)c->color.space;
    const double value = *channel_of(&c->color, channel);
    const NtRgba opaque = shown(c->color, c->gamut);
    /* The name and the number, then the track under them. */
    const char *name = channel == ALPHA ? "alpha" : color_channel_field(space, channel)->name;
    if (focus) nk_glyph(ink, x, y, "\xe2\x96\xb8", s->c, (NtRgba){0, 0, 0, 0});
    nk_text(ink, x + 2, y, name, focus ? s->bright : s->text);
    if (channel == ALPHA && c->hex_only) {
        nk_text(ink, x + 9, y, "always 1 here: #rrggbb", s->dim);
        if (!line) nk_fill(ink, x, y + 1, w, 1, opaque);
        return;
    }
    char text[48], shape[72];
    value_text(c, channel, text, sizeof text);
    const bool typing = focus && c->typing;
    snprintf(shape, sizeof shape, typing ? "%s\xe2\x96\x8f" : "%s", typing ? c->typed : text);
    const int n = nk_measure(shape, 0);
    if (typing) nk_fill(ink, x + w - n - 1, y, n + 1, 1, s->ink);
    nk_text(ink, x + w - n, y, shape, focus ? s->bright : s->text);
    nk_hits_add(&c->hits, ink, x, y, w, 1, HIT_VALUE, channel);
    const Slide slide = slide_for(space, channel);
    const int ty = line ? y : y + 1;
    if (line) { x += 13; w -= 21; }
    if (w < 2) return;
    const int knob = slide_knob(&slide, value, w);
    for (int i = 0; i < w; ++i) {
        NtRgba left, right;
        if (channel == ALPHA) {
            NtRgba veil = opaque;
            veil.alpha = (uint8_t)(255.0 * (2 * i) / (2 * w - 1) + 0.5);
            left = nk_flatten(board(i, 0), veil);
            veil.alpha = (uint8_t)(255.0 * (2 * i + 1) / (2 * w - 1) + 0.5);
            right = nk_flatten(board(i, 0), veil);
        } else { left = c->track[channel][2 * i]; right = c->track[channel][2 * i + 1]; }
        if (i == knob) nk_glyph(ink, x + i, ty, "\xe2\x97\x8f", on_color(left), left);
        else nk_glyph(ink, x + i, ty, "\xe2\x96\x8c", left, right);
    }
    nk_hits_add(&c->hits, ink, x, ty, w, 1, HIT_TRACK, channel);
}

static void paint_field(ColorSheet *c, const NkInk *ink, int x, int y, int w, int h, NtRgba ground)
{
    const NkStory *s = nk_now();
    const int space = (int)c->color.space, across = fields[space].across, up = fields[space].up;
    field_samples(c, w, h * 2, ground);
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) nk_glyph(ink, x + i, y + j, "\xe2\x96\x80", c->field[2 * j * w + i], c->field[(2 * j + 1) * w + i]);
    const Slide sx = slide_for(space, across), sy = slide_for(space, up);
    const int kx = slide_knob(&sx, c->color.channel[across], w), ky = h - 1 - slide_knob(&sy, c->color.channel[up], h);
    const NtRgba here = shown(c->color, c->gamut);
    nk_glyph(ink, x + kx, y + ky, "\xe2\x97\x8f", on_color(here), here);
    nk_hits_add(&c->hits, ink, x, y, w, h, HIT_FIELD, 0);
    char caption[80];
    const char *over = color_channel_field(space, across)->name, *high = color_channel_field(space, up)->name;
    snprintf(caption, sizeof caption, "%s across, %s up", over, high);
    if ((int)strlen(caption) > w - 2) snprintf(caption, sizeof caption, "%s \xe2\x86\x92 %s \xe2\x86\x91", over, high);      /* what is beside the field begins where it ends */
    if (c->part == PART_FIELD) nk_glyph(ink, x, y + h, "\xe2\x96\xb8", s->c, (NtRgba){0, 0, 0, 0});
    nk_text(ink, x + 2, y + h, caption, c->part == PART_FIELD ? s->bright : s->dim);
}

static void paint_entry(ColorSheet *c, const NkInk *ink, int x, int y, int w)
{
    const NkStory *s = nk_now();
    const bool focus = c->part == PART_ENTRY, typing = focus && c->typing;
    if (focus) nk_glyph(ink, x, y, "\xe2\x96\xb8", s->c, (NtRgba){0, 0, 0, 0});
    nk_text(ink, x + 2, y, "hex", focus ? s->bright : s->text);
    char text[sizeof c->typed + 8];
    if (typing) snprintf(text, sizeof text, "%s\xe2\x96\x8f", c->typed);
    else {
        NtRgba rgba = shown(c->color, c->gamut);
        rgba.alpha = (uint8_t)(nk_clamp(c->color.alpha, 0, 1) * 255.0 + 0.5);
        snprintf(text, sizeof text, rgba.alpha == 255 ? "#%02x%02x%02x" : "#%02x%02x%02x%02x", rgba.red, rgba.green, rgba.blue, rgba.alpha);
    }
    /* The end of a long entry is what is being typed. */
    const char *tail = text;
    while (nk_measure(tail, 0) > w - 7) do ++tail; while ((*tail & 0xc0) == 0x80);
    nk_fill(ink, x + 7, y, w - 7, 1, typing ? s->ink : s->deep);
    nk_text(ink, x + 7, y, tail, focus ? s->bright : s->text);
    nk_hits_add(&c->hits, ink, x, y, w, 1, HIT_ENTRY, 0);
}

/* The colours that go with it, each group under its name. */
static void paint_matches(ColorSheet *c, const NkInk *ink, int x, int y, int w, int tall)
{
    const NkStory *s = nk_now();
    const bool wide = w >= 72;
    matches_for(c);
    int used = 0;
    for (int g = 0; g < GROUPS; ++g) used += wide ? groups[g].width : groups[g].narrow;
    int gap = (w - used) / (GROUPS - 1);
    gap = gap < 1 ? 1 : gap > 3 ? 3 : gap;
    for (int g = 0; g < GROUPS; ++g) {
        const int first = groups[g].first, count = groups[g].count, gw = wide ? groups[g].width : groups[g].narrow;
        const bool here = c->part == PART_MATCH && c->match_at >= first && c->match_at < first + count;
        if (g < HUE_GROUPS && c->match_grey) {
            /* No hue to turn. */
            if (!g) nk_text(ink, x, y, wide ? "a grey goes with every hue" : "a grey: every hue goes", s->dim);
            x += gw + gap;
            continue;
        }
        nk_text(ink, x, y, wide ? groups[g].name : groups[g].brief, here ? s->bright : s->text);
        const int each = count == 2 ? (gw - 1) / 2 : gw;
        for (int k = 0; k < count; ++k) {
            const int at = first + k, cx = x + k * (gw - each);
            const bool focus = here && c->match_at == at;
            NtRgba fill = c->match_shown[at];
            if (at == MATCH_TEXT) {
                /* Written on the colour it is for. */
                fill = shown(c->match_of, c->gamut);
                nk_fill(ink, cx, y + 1, each, tall, fill);
                char text[24];
                snprintf(text, sizeof text, gw >= 10 ? "%sAa %.1f:1" : "%sAa %.1f", focus ? "\xe2\x96\xb8" : " ", c->match_far);
                nk_text(ink, cx, y + 1, text, c->match_shown[at]);
            } else {
                fill.alpha = (uint8_t)(nk_clamp(c->color.alpha, 0, 1) * 255.0 + 0.5);
                swatch(ink, cx, y + 1, each, tall, fill);
                if (focus) nk_glyph(ink, cx, y + 1, "\xe2\x96\xb8", on_color(c->match_shown[at]), c->match_shown[at]);
            }
            nk_hits_add(&c->hits, ink, cx, y, each, 1 + tall, HIT_MATCH, at);
        }
        x += gw + gap;
    }
}

/* The list of palettes: the one that is shown, marked; in a narrow window that one alone, between two arrows. */
static void paint_palettes(ColorSheet *c, const NkInk *ink, int x, int y, int w, int rows)
{
    const NkStory *s = nk_now();
    const int count = palette_count();
    const bool focus = c->part == PART_PALETTE;
    if (rows == 1) {
        c->palette_rows = 1;
        const Palette p = palette_at(c->palette);
        nk_text(ink, x, y, "\xe2\x80\xb9", focus ? s->c : s->dim);
        const int n = nk_text(ink, x + 2, y, p.name, focus ? s->bright : s->text);
        nk_text(ink, x + 3 + n, y, "\xe2\x80\xba", focus ? s->c : s->dim);
        nk_textf(ink, x + 6 + n, y, s->dim, "%d of %d", c->palette + 1, count);
        nk_hits_add(&c->hits, ink, x, y, 2, 1, HIT_PALETTE, c->palette ? c->palette - 1 : count - 1);
        nk_hits_add(&c->hits, ink, x + 2, y, n + 2, 1, HIT_PALETTE, (c->palette + 1) % count);
        return;
    }
    if (c->palette_rows != rows) {
        c->palette_rows = rows;
        show_palette(c, c->palette);
    }
    if (c->palette_first > count - rows) c->palette_first = count > rows ? count - rows : 0;
    for (int i = 0; i < rows && c->palette_first + i < count; ++i) {
        const int at = c->palette_first + i;
        const bool on = at == c->palette;
        const Palette p = palette_at(at);
        if (on) {
            nk_fill(ink, x, y + i, w, 1, s->line);
            nk_glyph(ink, x, y + i, "\xe2\x96\xb8", focus ? s->c : s->dim, (NtRgba){0, 0, 0, 0});
        }
        /* A story by its five accents, a palette by its first five colours. */
        for (int k = 0; k < 5 && k < p.own; ++k) nk_fill(ink, x + 2 + k, y + i, 1, 1, p.color[at < NK_STORY_COUNT ? NT_PAGE_A + k : k]);
        const NkType type = {.fg = on ? s->bright : s->text, .max = w - 9};
        nk_type(ink, x + 8, y + i, p.name, &type);
        nk_hits_add(&c->hits, ink, x, y + i, w, 1, HIT_PALETTE, at);
    }
    /* How far down the list this is. */
    if (count > rows) {
        const int thumb = rows * rows / count > 0 ? rows * rows / count : 1, at = c->palette_first * (rows - thumb) / (count - rows);
        for (int i = 0; i < rows; ++i) nk_glyph(ink, x + w, y + i, "\xe2\x94\x82", i >= at && i < at + thumb ? s->dim : s->line, (NtRgba){0, 0, 0, 0});
    }
}

static void paint_story(const Studio *studio, ColorSheet *c, const NkInk *ink, int x, int y, int w, int h)
{
    const NkStory *s = nk_now();
    const bool narrow = w < 70;
    const int list = narrow ? 0 : 31, top = narrow ? 2 : 0, room = h - 2 - top;
    paint_palettes(c, ink, x, y, narrow ? w : list - 2, narrow ? 1 : h - 2);
    const Palette p = palette_at(c->palette);
    /* Four to a row: over its name where there is room, otherwise beside it. */
    const int cx = x + list, cell = (w - list) / 4, rows = (p.count + 3) / 4, pitch = room >= rows * 3 ? 3 : !narrow && room >= rows * 2 ? 2 : 1;
    for (int k = 0; k < p.count; ++k) {
        const int at = cx + k % 4 * cell, row = y + top + k / 4 * pitch, under = row + pitch - 1;
        const bool focus = c->part == PART_STORY && c->story == k;
        if (pitch == 1) nk_fill(ink, at + 1, row, 2, 1, p.color[k]);
        else nk_fill(ink, at, row, cell - 2, pitch - 1, p.color[k]);
        if (focus) nk_glyph(ink, at, under, "\xe2\x96\xb8", s->c, (NtRgba){0, 0, 0, 0});
        nk_text(ink, at + (pitch == 1 ? 4 : 2), under, p.called[k], focus ? s->bright : s->text);
        nk_hits_add(&c->hits, ink, at, row, pitch == 1 ? cell : cell - 2, pitch, HIT_STORY, k);
    }
    if (c->palette < NK_STORY_COUNT) {
        const bool has = c->palette == studio->project.story;
        const char *give = has ? "the story this screen has" : " u: give the screen this story ";
        const int n = nk_measure(give, 0);
        if (!has) {
            nk_fill(ink, cx, y + h - 2, n, 1, s->line);
            nk_hits_add(&c->hits, ink, cx, y + h - 2, n, 1, HIT_GIVE, 0);
        }
        nk_text(ink, cx, y + h - 2, give, has ? s->dim : s->text);
    }
    char whose[200];
    snprintf(whose, sizeof whose, "The colours of %s. Click one for %s.", p.name, c->row.label);
    const NkType type = {.fg = s->dim, .max = w};
    nk_type(ink, x, y + h - 1, whose, &type);
}

NtResult colors_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Studio *studio = (Studio *)state;
    ColorSheet *c = &studio->colors;
    const NkStory *s = nk_now();
    NkInk ink = nk_ink(paint, assigned);
    const int w = nk_w(&ink), h = nk_h(&ink);
    nk_hits_clear(&c->hits);
    ++c->paints;
    /* Over the desk, so that the stage to the right of it shows the colour as it changes. The last row of the window is
     * the status line's, where a refusal is said. */
    const int bw = w >= 160 ? 96 : w >= 80 ? 78 : w - 2, bh = h >= 48 ? 33 : h >= 32 ? 28 : h > 24 ? 24 : h - 1;
    const int bx = w >= 110 ? 1 : (w - bw) / 2, by = h >= 32 ? 2 : h > 24 ? (h - bh) / 2 : 0, x = bx + 3, iw = bw - 6;
    const int y = by + (bh < 22 ? 3 : 4), ih = by + bh - 3 - y;
    /* The colours that go with it stand under the rest, across the sheet. */
    const bool narrow = iw < 70;
    const int match_tall = ih >= 26 ? 2 : 1, area = ih - 1 - match_tall - (ih >= 20 ? 1 : 0);
    nk_clear(&ink, bx, by, bw, bh, s->raised);
    nk_hits_add(&c->hits, &ink, bx, by, bw, bh, HIT_BOX, 0);
    const NkFrame frame = {.line = s->c, .line_to = s->b};
    nk_frame(&ink, bx, by, bw, bh, &frame);
    /* The row it is for, and the two ways out. */
    const char *keep = " enter: keep ", *back = " esc: put back ";
    const int kw = nk_measure(keep, 0), pw = nk_measure(back, 0);
    const int tx = x + nk_spaced(&ink, x, by + 1, "COLOUR", s->dim) + 3;
    const NkType title = {.fg = s->bright, .max = x + iw - kw - pw - 3 - tx};
    nk_type(&ink, tx, by + 1, c->row.label, &title);
    nk_fill(&ink, x + iw - kw - pw - 1, by + 1, kw, 1, s->line);
    nk_text(&ink, x + iw - kw - pw - 1, by + 1, keep, s->text);
    nk_hits_add(&c->hits, &ink, x + iw - kw - pw - 1, by + 1, kw, 1, HIT_KEEP, 0);
    nk_fill(&ink, x + iw - pw, by + 1, pw, 1, s->line);
    nk_text(&ink, x + iw - pw, by + 1, back, s->text);
    nk_hits_add(&c->hits, &ink, x + iw - pw, by + 1, pw, 1, HIT_BACK, 0);
    /* The spaces, each with its key picked out. */
    int at = x;
    if (c->part == PART_SPACES) nk_glyph(&ink, x - 1, by + 2, "\xe2\x96\xb8", s->c, (NtRgba){0, 0, 0, 0});
    for (int i = 0; i < TABS; ++i) {
        char name[32];
        snprintf(name, sizeof name, " %s ", narrow ? tabs[i].brief : tabs[i].name);
        const bool on = c->tab == i;
        const int n = nk_measure(name, 0);
        nk_fill(&ink, at, by + 2, n, 1, on ? nk_alpha(s->c, 0.92) : s->deep);
        nk_text(&ink, at, by + 2, name, on ? s->ink : s->text);
        if (!on) nk_glyph(&ink, at + 1 + tabs[i].at, by + 2, (char[2]){(narrow ? tabs[i].brief : tabs[i].name)[tabs[i].at], 0}, s->c, (NtRgba){0, 0, 0, 0});
        nk_hits_add(&c->hits, &ink, at, by + 2, n, 1, HIT_SPACE, i);
        at += n + (narrow ? 0 : 1);
    }
    if (c->tab == TAB_STORY) {
        paint_story(studio, c, &ink, x, y, iw, area - 3);
        paint_track(c, &ink, x, y + area - 3, iw, ALPHA, c->part == PART_ALPHA, false);
        paint_entry(c, &ink, x, y + area - 1, iw);
    } else {
        const int gap = 3;
        int fw = 0;
        if (has_field(c)) {
            fw = iw * 47 / 100;
            if (fw > COLOR_FIELD_W) fw = COLOR_FIELD_W;
            const int fh = area - 1 > COLOR_FIELD_H ? COLOR_FIELD_H : area - 1;
            if (fw > 3 && fh > 1) paint_field(c, &ink, x, y, fw, fh, s->deep);
            fw += gap;
        }
        const int rx = x + fw;
        int rw = iw - fw;
        if (rw > COLOR_TRACK_W) rw = COLOR_TRACK_W;
        /* A row for each channel, with air between them where there is room, and on one line where there is little. Over
         * them the colour now and as it was, then what a screen makes of it. */
        const int count = color_channel_count((int)c->color.space), rows = count + 1, left = area - 1;
        const int pitch = left - 4 >= rows * 3 ? 3 : left - 2 >= rows * 2 || rw < 40 ? 2 : 1;
        const int head = left - rows * pitch >= 4 ? 4 : left - rows * pitch < 2 ? 2 : left - rows * pitch;
        const bool out = outside(c->color);
        const int sw = (rw - 10) / 2, sh = out && head < 4 ? 1 : 2;
        NtRgba now = shown(c->color, c->gamut);
        const NtRgba plain = now;
        now.alpha = (uint8_t)(nk_clamp(c->color.alpha, 0, 1) * 255.0 + 0.5);
        nk_text(&ink, rx, y, "now", s->dim);
        swatch(&ink, rx + 4, y, sw, sh, now);
        nk_text(&ink, rx + sw + 6, y, "was", s->dim);
        if (c->had) swatch(&ink, rx + sw + 10, y, sw, sh, c->was);
        else nk_text(&ink, rx + sw + 10, y, "not set", s->dim);
        if (out) {
            const NtRgba near = shown(nearest(c->color), 0);
            int n;
            if (head < 4) n = nk_text(&ink, rx, y + 1, "outside sRGB, n: nearest", s->warn);
            else {
                nk_textf(&ink, rx, y + 2, s->warn, "outside sRGB, shown as #%02x%02x%02x", plain.red, plain.green, plain.blue);
                n = nk_textf(&ink, rx, y + 3, s->text, "n: take the nearest, #%02x%02x%02x", near.red, near.green, near.blue);
                nk_fill(&ink, rx + n + 1, y + 3, 3, 1, near);
            }
            nk_hits_add(&c->hits, &ink, rx, y + (head < 4 ? 1 : 3), n + 4, 1, HIT_NEAREST, 0);
        }
        else if (!nk_app_truecolor() && head > 2) nk_text(&ink, rx, y + 2, "this terminal shows fewer colours", s->dim);
        track_samples(c, pitch == 1 ? rw - 21 : rw, s->deep);
        for (int k = 0; k < count; ++k) paint_track(c, &ink, rx, y + head + k * pitch, rw, k, c->part == PART_CHANNEL + k, pitch == 1);
        paint_track(c, &ink, rx, y + head + count * pitch, rw, ALPHA, c->part == PART_ALPHA, pitch == 1);
        paint_entry(c, &ink, rx, y + area - 1, rw);
    }
    paint_matches(c, &ink, x, y + ih - 1 - match_tall, iw, match_tall);
    const NkType hint = {.fg = s->dim, .max = iw};
    nk_type(&ink, x, by + bh - 2,
            c->part == PART_MATCH ? narrow ? "arrows, then space or a click: take it" : "arrows, then space or a click: take it \xc2\xb7 ctrl+c or right-click: copy"
            : narrow ? "tab: next part \xc2\xb7 #: type it \xc2\xb7 m: what goes with it"
            : c->part == PART_PALETTE ? "up and down: another palette \xc2\xb7 right: its colours \xc2\xb7 u: give the screen it"
            : c->tab == TAB_STORY ? "arrows, then space or a click: take a colour \xc2\xb7 left: the palettes"
            : iw >= 90 ? "arrows move, shift far, alt fine \xc2\xb7 tab: next part \xc2\xb7 #: type it \xc2\xb7 m: what goes with it"
                       : "arrows, shift far \xc2\xb7 tab: next part \xc2\xb7 #: type it \xc2\xb7 m: what goes with it", &hint);
    return NT_RESULT_OK;
}

/* ---- input ----------------------------------------------------------- */

static void drag_to(Studio *studio, int x, int y)
{
    ColorSheet *c = &studio->colors;
    int cx = x - c->drag_hit.x, cy = y - c->drag_hit.y;
    cx = cx < 0 ? 0 : cx >= c->drag_hit.w ? c->drag_hit.w - 1 : cx;
    cy = cy < 0 ? 0 : cy >= c->drag_hit.h ? c->drag_hit.h - 1 : cy;
    if (cx == c->drag_x && cy == c->drag_y) return;
    const int space = (int)c->color.space;
    if (c->drag_hit.id == HIT_TRACK) {
        const Slide slide = slide_for(space, c->drag_hit.data);
        c->drag_x = cx;
        c->drag_y = cy;
        set_channel(studio, c->drag_hit.data, slide_value(&slide, 0, cx, c->drag_hit.w));
        return;
    }
    const int across = fields[space].across, up = fields[space].up, h = c->drag_hit.h;
    const Slide sx = slide_for(space, across), sy = slide_for(space, up);
    /* A channel whose cell has not changed keeps the value it has. */
    if (cx != c->drag_x) c->color.channel[across] = slide_value(&sx, 0, cx, c->drag_hit.w);
    if (cy != c->drag_y) c->color.channel[up] = slide_value(&sy, 0, h - 1 - cy, h);
    c->drag_x = cx;
    c->drag_y = cy;
    put(studio);
}

/* Closes the picker on the colour it has, and says what the row holds now when that is another one. */
static void keep(Studio *studio)
{
    ColorSheet *c = &studio->colors;
    c->close = true;
    if (edits_at(studio, c->mark)) return;
    /* The screen has another story and the colour is as it was: what was said of the story stays. */
    char *value = form_value(studio, &c->row);
    const bool same = value && c->before ? !strcmp(value, c->before) : value == c->before;
    free(value);
    if (same) return;
    char words[160] = "";
    char *json = color_write(c->color, c->hex_only ? -1 : (int)c->color.space, -1);
    color_words(json, words, sizeof words);
    free(json);
    if (words[0]) studio_status(studio, false, c->row.keyed ? "%s is %s at the playhead. Ctrl+Z goes back." : "%s is %s now. Ctrl+Z goes back.", c->row.label, words);
}

static void press(Studio *studio, int x, int y, bool secondary)
{
    ColorSheet *c = &studio->colors;
    const NkHit *hit = nk_hits_at(&c->hits, x, y);
    const int space = (int)c->color.space;
    bool refused = false;
    if (c->typing && (!hit || hit->id != HIT_BACK)) {
        studio->status_bad = false;
        take_typed(studio);
        refused = studio->status_bad;
    }
    if (!hit || hit->id == HIT_KEEP) {
        if (refused) c->close = true;       /* why it was not taken stays to be read */
        else keep(studio);
        return;
    }
    /* What was typed went to another space: what was pressed is no longer there. */
    if ((int)c->color.space != space) return;
    switch (hit->id) {
    case HIT_BACK: edits_back(studio, c->mark); c->close = true; break;
    case HIT_SPACE: show_tab(studio, hit->data); break;
    case HIT_NEAREST: take_nearest(studio); break;
    case HIT_PALETTE: c->part = PART_PALETTE; show_palette(c, hit->data); break;
    case HIT_GIVE: give_story(studio); break;
    case HIT_STORY: c->part = PART_STORY; c->story = hit->data; take_story(studio, hit->data); break;
    case HIT_MATCH:
        c->part = PART_MATCH;
        c->match_at = hit->data;
        if (secondary) copy_match(studio, hit->data);
        else take_match(studio, hit->data);
        break;
    case HIT_ENTRY: c->part = PART_ENTRY; c->typing = true; c->typed[0] = 0; break;
    case HIT_VALUE:
        if (c->part == PART_CHANNEL + hit->data && !(hit->data == ALPHA && c->hex_only)) { c->typing = true; c->typed[0] = 0; }
        c->part = PART_CHANNEL + hit->data;
        break;
    case HIT_FIELD: {
        const Slide sx = slide_for(space, fields[space].across), sy = slide_for(space, fields[space].up);
        c->part = PART_FIELD;
        c->drag_hit = *hit;
        c->drag_x = slide_knob(&sx, c->color.channel[fields[space].across], hit->w);
        c->drag_y = hit->h - 1 - slide_knob(&sy, c->color.channel[fields[space].up], hit->h);
        c->dragging = true;
        edits_hold(studio);
        drag_to(studio, x, y);
        break;
    }
    case HIT_TRACK: {
        const Slide slide = slide_for(space, hit->data);
        c->part = PART_CHANNEL + hit->data;
        c->drag_hit = *hit;
        c->drag_x = slide_knob(&slide, *channel_of(&c->color, hit->data), hit->w);
        c->drag_y = 0;
        c->dragging = true;
        edits_hold(studio);
        drag_to(studio, x, hit->y);
        break;
    }
    default: break;
    }
}

static void next_part(ColorSheet *c, int direction)
{
    do c->part = (c->part + direction + PARTS) % PARTS;
    while (!part_there(c, c->part));
}

/* Over the colours of the palette, four to a row, the last row as long as it is. */
static void step_story(ColorSheet *c, int dx, int dy)
{
    const int count = palette_at(c->palette).count, rows = (count + 3) / 4;
    if (dx < 0 && c->story % 4 == 0 && c->palette_rows > 1) { c->part = PART_PALETTE; return; }
    if (dx) c->story = (c->story + dx + count) % count;
    else if (dy) {
        int row = (c->story / 4 - dy + rows) % rows;
        if (row * 4 + c->story % 4 >= count) row = dy > 0 ? row - 1 : 0;
        c->story = row * 4 + c->story % 4;
    }
}

/* True when the key's character is wanted as text. */
static bool key(Studio *studio, const NtEvent *event)
{
    ColorSheet *c = &studio->colors;
    const uint32_t code = event->data.key.key, modifiers = event->data.key.modifiers;
    if (c->typing) {
        if (code == NT_KEY_ENTER) take_typed(studio);
        else if (code == NT_KEY_TAB) { take_typed(studio); next_part(c, modifiers & NT_MOD_SHIFT ? -1 : 1); }
        else if (code == NT_KEY_ESCAPE) c->typing = false;
        else if (code == NT_KEY_BACKSPACE) text_drop_last(c->typed);
        else if (field_key(studio, event, c->typed)) return false;
        else return nk_key_types(event);
        return false;
    }
    if ((modifiers & NT_MOD_CONTROL) && (code == 'z' || code == 'y')) { colors_undo(studio, code == 'y'); return false; }
    if ((modifiers & NT_MOD_CONTROL) && (code == 'c' || code == 'x')) {
        if (c->part == PART_MATCH && code == 'c') { copy_match(studio, c->match_at); return false; }
        /* The colour as it is typed, to paste on another row. */
        char *json = color_write(c->color, c->hex_only ? -1 : (int)c->color.space, -1), words[160] = "";
        color_words(json, words, sizeof words);
        free(json);
        (void)studio_copy(studio, words, c->row.label);
        return false;
    }
    if ((modifiers & NT_MOD_CONTROL) && code == 'q') { (void)studio_leave(studio, LEAVE_QUIT, 0, NULL, NULL, false); return false; }
    if ((modifiers & NT_MOD_CONTROL) && code == 's') { studio_save(studio); return false; }
    if (modifiers & NT_MOD_CONTROL) return false;
    if (code == NT_KEY_ESCAPE) { edits_back(studio, c->mark); c->close = true; return false; }
    if (code == NT_KEY_TAB) { next_part(c, modifiers & NT_MOD_SHIFT ? -1 : 1); return false; }
    const int dx = code == NT_KEY_RIGHT ? 1 : code == NT_KEY_LEFT ? -1 : 0, dy = code == NT_KEY_UP ? 1 : code == NT_KEY_DOWN ? -1 : 0;
    const int channel = c->part - PART_CHANNEL, space = (int)c->color.space;
    const bool on_channel = c->part >= PART_CHANNEL && c->part <= PART_ALPHA;
    if (code == NT_KEY_ENTER) {
        if (c->part == PART_ENTRY) {
            /* What is there, as words, to change. */
            char *json = color_write(c->color, c->hex_only ? -1 : space, -1);
            color_words(json, c->typed, sizeof c->typed);
            free(json);
            c->typing = true;
        } else keep(studio);
        return false;
    }
    if (dx || dy) {
        if (c->part == PART_SPACES) show_tab(studio, c->tab + (dx ? dx : -dy));
        else if (c->part == PART_PALETTE) {
            /* In a list right goes on to the colours, and left comes back from them; a narrow window has no list. */
            if (dx > 0 && c->palette_rows > 1) c->part = PART_STORY;
            else if (dy || c->palette_rows <= 1) show_palette(c, c->palette + (dx ? dx : -dy));
        }
        else if (c->part == PART_STORY) step_story(c, dx, dy);
        else if (c->part == PART_MATCH) {
            /* Over the colours that are there: a grey has no hue to turn. */
            const int least = c->match_grey ? MATCH_LIGHTER : 0;
            c->match_at = least + (c->match_at - least + dx - dy + MATCHES - least) % (MATCHES - least);
        }
        else if (c->part == PART_FIELD) step_channel(studio, dx ? fields[space].across : fields[space].up, dx + dy, modifiers);
        else if (on_channel) step_channel(studio, channel, dx + dy, modifiers);
        return false;
    }
    if (c->part == PART_PALETTE) {
        const int page = c->palette_rows > 1 ? c->palette_rows - 1 : 8;
        if (code == NT_KEY_PAGE_UP || code == NT_KEY_PAGE_DOWN) { show_palette(c, c->palette + (code == NT_KEY_PAGE_UP ? -page : page)); return false; }
        if (code == NT_KEY_HOME || code == NT_KEY_END) { show_palette(c, code == NT_KEY_HOME ? 0 : palette_count() - 1); return false; }
        if (code == ' ') { c->part = PART_STORY; return false; }
    }
    if (code == 'u' && c->tab == TAB_STORY) { give_story(studio); return false; }
    if (code == ' ' && c->part == PART_STORY) { take_story(studio, c->story); return false; }
    if (code == ' ' && c->part == PART_MATCH) { take_match(studio, c->match_at); return false; }
    const bool digit = (code >= '0' && code <= '9') || code == '.' || code == '-' || code == '+';
    const bool hexadecimal = digit || (code >= 'a' && code <= 'f') || (code >= 'A' && code <= 'F');
    if (code == '#' || (c->part == PART_ENTRY && hexadecimal) || (on_channel && digit && !(channel == ALPHA && c->hex_only))) {
        if (code == '#') c->part = PART_ENTRY;
        c->typing = true;
        c->typed[0] = 0;
        return true;
    }
    if (code == 'n') { take_nearest(studio); return false; }
    if (code == 'm') {
        c->part = PART_MATCH;
        if (c->match_grey && c->match_at < MATCH_LIGHTER) c->match_at = MATCH_LIGHTER;
        return false;
    }
    for (int i = 0; i < TABS; ++i) if (code == (uint32_t)tabs[i].key) { show_tab(studio, i); return false; }
    return false;
}

static void text(Studio *studio, const char *data, size_t count, bool pasted)
{
    ColorSheet *c = &studio->colors;
    if (pasted && !c->typing) { c->part = PART_ENTRY; c->typing = true; c->typed[0] = 0; }
    if (!c->typing) return;
    field_take(c->typed, sizeof c->typed, data, count);
}

NtResult colors_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Studio *studio = state;
    ColorSheet *c = &studio->colors;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    reply->invalidate = NT_INVALIDATE_PAINT;
    reply->consume = true;
    NtCellPoint at = {0, 0};
    const bool positioned = nt_event_local_position(context, &at);
    switch (event->kind) {
    case NT_EVENT_KEY:
        if (event->data.key.state != NT_KEY_RELEASE && key(studio, event)) reply->consume = false;
        break;
    case NT_EVENT_TEXT: case NT_EVENT_PASTE: text(studio, event->data.text.data, event->data.text.count, event->kind == NT_EVENT_PASTE); break;
    case NT_EVENT_POINTER_DOWN:
        if (!positioned) break;
        reply->capture = NT_CAPTURE_TAKE;
        press(studio, at.x, at.y, (event->data.pointer.button & NT_BUTTON_SECONDARY) != 0);
        break;
    case NT_EVENT_POINTER_MOVE:
        if (c->dragging && positioned) drag_to(studio, at.x, at.y);
        else reply->invalidate = NT_INVALIDATE_NONE;
        break;
    case NT_EVENT_POINTER_UP: case NT_EVENT_POINTER_CANCEL: case NT_EVENT_HOST_CANCEL:
        if (event->kind == NT_EVENT_POINTER_UP) reply->capture = NT_CAPTURE_RELEASE;
        c->dragging = false;
        edits_release(studio);
        break;
    case NT_EVENT_WHEEL: {
        const NkHit *hit = positioned ? nk_hits_at(&c->hits, at.x, at.y) : NULL;
        if (hit && hit->id == HIT_PALETTE && c->palette_rows > 1) {
            const int last = palette_count() - c->palette_rows, first = c->palette_first + (event->data.wheel.dy > 0 ? 3 : -3);
            c->palette_first = first > last ? last : first;
            if (c->palette_first < 0) c->palette_first = 0;
        }
        if (hit && (hit->id == HIT_TRACK || hit->id == HIT_VALUE)) { c->part = PART_CHANNEL + hit->data; step_channel(studio, hit->data, -event->data.wheel.dy, event->data.wheel.modifiers); }
        break;
    }
    default: break;
    }
    return NT_RESULT_OK;
}

/* The colour the row has, read again. */
static void read_row(Studio *studio)
{
    ColorSheet *c = &studio->colors;
    char *value = form_value(studio, &c->row);
    NtColor color;
    bool hex;
    int gamut;
    if (value && color_read(value, &color, &gamut, &hex)) {
        c->color = color;
        c->gamut = gamut;
        (void)to_space(&c->color, hex ? NT_COLOR_OKLCH : (int)color.space, gamut);
        if (c->tab != TAB_STORY) c->tab = tab_of((int)c->color.space);
    }
    free(value);
}

void colors_undo(Studio *studio, bool redo)
{
    ColorSheet *c = &studio->colors;
    if (!redo && edits_at(studio, c->mark)) { studio_status(studio, false, "The colour is as it was when the picker opened."); return; }
    studio_undo(studio, redo);
    read_row(studio);
    if (!part_there(c, c->part)) c->part = first_part(c);
}

void colors_open(Studio *studio, const Row *row)
{
    ColorSheet *c = &studio->colors;
    edits_release(studio);
    c->row = *row;
    c->hex_only = row->screen || (row->field && row->field->hex_only);
    c->color = (NtColor){.space = NT_COLOR_OKLCH, .channel = {1, 0, 0, 0}, .alpha = 1};
    c->gamut = -1;
    c->tab = 0;
    c->typing = c->dragging = c->close = false;
    c->match_kept = c->match_known = false;
    c->match_at = 0;
    char *value = form_value(studio, row);
    c->had = value && color_rgba(value, &c->was);
    free(c->before);
    c->before = value;
    /* The list of palettes begins with the screen's own story. */
    c->palette_first = 0;
    show_palette(c, studio->project.story);
    read_row(studio);
    c->part = first_part(c);
    free(c->mark);
    c->mark = edits_mark(studio);
    c->want = true;
}

void colors_free(ColorSheet *c)
{
    free(c->mark);
    free(c->before);
    c->mark = c->before = NULL;
    nt_palette_set_destroy(shipped);
    shipped = NULL;
}
