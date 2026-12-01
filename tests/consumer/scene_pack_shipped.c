/* The packs that ship in packs/ (docs/PACKS.md): every pack registers in a
 * scene made with stock options, every component places in each of the
 * eight page palettes at its preview size and draws something, a component
 * draws differently in every palette from velvet (it re-themes), every
 * component that applies to a backdrop, a layer view or a model view merges
 * into one, and the counts are printed. */
#include <nocturne/json.h>
#include <nocturne/page_palette.h>
#include <nocturne/scene.h>
#include <nocturne/scene_spatial.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NOCTURNE_PACKS_DIR
#error NOCTURNE_PACKS_DIR names the packs directory
#endif

static int failures;
#define CHECK(condition) do { if (!(condition)) { ++failures; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

static const char *const pack_names[] = {"operations", "writing", "sky", "windows", "motion", "interaction"};

static char *slurp(const char *path, size_t *length)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *text = malloc((size_t)n + 1);
    if (text && fread(text, 1, (size_t)n, f) != (size_t)n) { free(text); text = NULL; }
    fclose(f);
    if (text) { text[n] = 0; *length = (size_t)n; }
    return text;
}

static NtScene *new_scene(char **texts, const size_t *lengths)
{
    NtScene *scene = NULL;
    if (nt_scene_create(NULL, NULL, &scene) || nt_scene_register_stock(scene) || nt_scene_register_spatial(scene)) return NULL;
    for (size_t i = 0; i < sizeof pack_names / sizeof *pack_names; i++)
        if (nt_scene_register_pack(scene, (NtByteView){texts[i], lengths[i]})) {
            fprintf(stderr, "%s: %s\n", pack_names[i], nt_scene_error(scene));
            ++failures;
        }
    return scene;
}

typedef struct Frame { size_t count; uint32_t *cells; } Frame;

static uint32_t rgb(NtRgba c) { return ((uint32_t)c.red << 16) | ((uint32_t)c.green << 8) | c.blue; }

/* Place one component in a palette over a screen of its ink; keep the frame's cells; count the drawn ones. */
static int place(char **texts, const size_t *lengths, const char *pack, const char *component, const char *palette,
                 int w, int h, double at_us, Frame *out)
{
    NtScene *scene = new_scene(texts, lengths);
    if (!scene) return -1;
    size_t index = 0;
    NtPagePalette p = {0};
    nt_page_palette_find(palette, &index);
    nt_page_palette_get(index, &p);
    const NtRgba ink = p.roles[NT_PAGE_INK];
    char command[512];
    snprintf(command, sizeof command,
             "[{\"op\": \"panel\", \"id\": \"screen\", \"fill\": \"#%06x\"},"
             " {\"op\": \"place\", \"pack\": \"%s\", \"component\": \"%s\", \"id\": \"c\", \"parent\": \"screen\", \"palette\": \"%s\"}]",
             (unsigned)rgb(ink), pack, component, palette);
    int drawn = -1;
    const NtFrame *frame;
    if (nt_scene_command(scene, (NtByteView){command, strlen(command)}) ||
        nt_scene_advance(scene, (NtTimeUs)at_us, NT_MOTION_FULL) ||
        nt_scene_render(scene, (NtCellSize){(uint32_t)w, (uint32_t)h}, &frame)) {
        fprintf(stderr, "%s/%s in %s: %s\n", pack, component, palette, nt_scene_error(scene));
    } else {
        drawn = 0;
        out->count = (size_t)w * (size_t)h * 3;
        out->cells = calloc(out->count, sizeof *out->cells);
        size_t k = 0;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                NtCellView cell;
                if (nt_frame_cell(frame, (NtCellPoint){x, y}, &cell)) continue;
                const uint32_t glyph = cell.glyph.count ? (uint32_t)(unsigned char)cell.glyph.data[0] | (uint32_t)cell.glyph.count << 8 : 32;
                out->cells[k++] = glyph;
                out->cells[k++] = rgb(cell.style.foreground);
                out->cells[k++] = rgb(cell.style.background);
                const bool blank = (glyph == 32 || (cell.glyph.count == 1 && cell.glyph.data[0] == ' ')) && rgb(cell.style.background) == rgb(ink);
                drawn += !blank;
            }
    }
    nt_scene_destroy(scene);
    return drawn;
}

/* The cells of a frame as text, or NULL. */
static char *cells_of(const NtFrame *frame, int w, int h)
{
    char *out = calloc((size_t)w * (size_t)h, 24);
    size_t n = 0;
    for (int y = 0; out && y < h; y++)
        for (int x = 0; x < w; x++) {
            NtCellView cell;
            if (nt_frame_cell(frame, (NtCellPoint){x, y}, &cell)) continue;
            n += (size_t)snprintf(out + n, 24, "%.*s%06x%06x|", (int)(cell.glyph.count < 4 ? cell.glyph.count : 4), cell.glyph.data,
                                  (unsigned)rgb(cell.style.foreground), (unsigned)rgb(cell.style.background));
        }
    return out;
}

/* Apply a component to a host element of each kind it names: the host's frame must change. */
static int apply_targets(char **texts, const size_t *lengths, const NtJson *j, uint32_t c, const char *pack, const char *component)
{
    static const struct { const char *op, *host; } hosts[] = {
        {"backdrop", "{\"op\": \"backdrop\", \"id\": \"host\", \"frameUs\": 33000, \"layers\": [{\"kind\": \"stars\", \"stars\": {\"sky\": \"source\"}}],"
                     " \"view\": {\"background\": \"#0c0d16\", \"fovDegrees\": 70, \"nearDepth\": 0.1, \"farDepth\": 1000}}"},
        {"layer-view", "{\"op\": \"layer-view\", \"id\": \"host\", \"background\": \"#0c0d16\", \"frameUs\": 33000,"
                       " \"backdrop\": [{\"kind\": \"stars\", \"stars\": {\"source\": \"lattice\", \"cellSize\": 14, \"radius\": 70, \"perCell\": 2, \"output\": \"dots\"}}],"
                       " \"view\": {\"background\": \"#0c0d16\", \"fovDegrees\": 80, \"nearDepth\": 0.2, \"farDepth\": 200}}"},
        {"model-view", "[{\"op\": \"mesh\", \"id\": \"m\", \"obj\": \"v 0 1 0\\nv 1 0 1\\nv 1 0 -1\\nv -1 0 0\\nf 1 2 3\\nf 1 3 4\\nf 1 4 2\\nf 2 4 3\\n\"},"
                       " {\"op\": \"model-view\", \"id\": \"host\", \"mesh\": \"m\", \"distance\": 4.4, \"tint\": \"#69a9a5\", \"frameUs\": 33000,"
                       "  \"azimuth\": {\"expression\": {\"multiply\": [{\"time\": \"s\"}, 0.4]}}}]"},
    };
    int applied = 0;
    const uint32_t targets = nt_json_field(j, c, "targets");
    for (size_t i = 0; i < sizeof hosts / sizeof *hosts; i++) {
        if (nt_json_field(j, targets, hosts[i].op) == NT_JSON_NONE) continue;
        NtScene *plain = new_scene(texts, lengths);
        const NtFrame *before;
        char *still = NULL;
        if (plain && !nt_scene_command(plain, (NtByteView){hosts[i].host, strlen(hosts[i].host)}) && !nt_scene_advance(plain, 2000000, NT_MOTION_FULL) &&
            !nt_scene_render(plain, (NtCellSize){60, 16}, &before))
            still = cells_of(before, 60, 16);
        nt_scene_destroy(plain);
        NtScene *scene = new_scene(texts, lengths);
        char command[256];
        snprintf(command, sizeof command, "{\"op\": \"place\", \"pack\": \"%s\", \"component\": \"%s\", \"target\": \"host\", \"palette\": \"ember\"}", pack, component);
        const NtFrame *frame;
        const bool ok = scene && !nt_scene_command(scene, (NtByteView){hosts[i].host, strlen(hosts[i].host)}) &&
                        !nt_scene_command(scene, (NtByteView){command, strlen(command)}) && !nt_scene_advance(scene, 2000000, NT_MOTION_FULL) &&
                        !nt_scene_render(scene, (NtCellSize){60, 16}, &frame);
        if (!ok) { ++failures; fprintf(stderr, "%s/%s on a %s: %s\n", pack, component, hosts[i].op, scene ? nt_scene_error(scene) : "no scene"); }
        else {
            char *moved = cells_of(frame, 60, 16);
            if (!still || !moved || !strcmp(still, moved)) { ++failures; fprintf(stderr, "%s/%s does not change a %s\n", pack, component, hosts[i].op); }
            else ++applied;
            free(moved);
        }
        free(still);
        nt_scene_destroy(scene);
    }
    return applied;
}

int main(void)
{
    char *texts[6];
    size_t lengths[6];
    for (size_t i = 0; i < 6; i++) {
        char path[1024];
        snprintf(path, sizeof path, "%s/%s.json", NOCTURNE_PACKS_DIR, pack_names[i]);
        texts[i] = slurp(path, &lengths[i]);
        if (!texts[i]) { fprintf(stderr, "cannot read %s\n", path); return 1; }
    }
    int components = 0, placements = 0, applied = 0, inked = 0;
    for (size_t i = 0; i < 6; i++) {
        NtJson *j;
        const NtJsonLimits limits = {.bytes = 16u << 20, .tokens = 1u << 21, .depth = 40};
        if (nt_json_parse(NULL, (NtByteView){texts[i], lengths[i]}, &limits, &j, NULL)) { ++failures; continue; }
        const uint32_t list = nt_json_field(j, 0, "components");
        int here = 0;
        for (uint32_t c = nt_json_first(j, list); c != NT_JSON_NONE; c = nt_json_after(j, list, c)) {
            char name[64];
            nt_json_string(j, nt_json_field(j, c, "name"), name, sizeof name, NULL);
            ++components;
            ++here;
            const uint32_t preview = nt_json_field(j, c, "preview");
            uint32_t size = nt_json_field(j, preview, "size");
            if (size == NT_JSON_NONE) size = nt_json_field(j, c, "size");
            const int w = (int)nt_json_token(j, size + 1)->number, h = (int)nt_json_token(j, size + 2)->number;
            const uint32_t at = nt_json_field(j, preview, "atUs");
            const double at_us = at == NT_JSON_NONE ? 1500000.0 : nt_json_token(j, at)->number;
            if (nt_json_field(j, c, "commands") != NT_JSON_NONE) {
                Frame frames[8] = {{0, NULL}};
                bool inks_differ = false;
                for (size_t p = 0; p < nt_page_palette_count() && p < 8; p++) {
                    NtPagePalette palette;
                    nt_page_palette_get(p, &palette);
                    const int drawn = place(texts, lengths, pack_names[i], name, palette.name, w, h, at_us, &frames[p]);
                    if (drawn <= 0) { ++failures; fprintf(stderr, "%s/%s in %s draws %d cells\n", pack_names[i], name, palette.name, drawn); }
                    else ++placements;
                    /* Re-themed beyond its ground: some glyph's ink differs from velvet's. */
                    if (p && frames[0].cells && frames[p].cells && !inks_differ)
                        for (size_t k = 0; k + 2 < frames[0].count && !inks_differ; k += 3)
                            inks_differ = frames[0].cells[k] != 32 && frames[0].cells[k] == frames[p].cells[k] && frames[0].cells[k + 1] != frames[p].cells[k + 1];
                    if (p && frames[0].cells && frames[p].cells && !memcmp(frames[0].cells, frames[p].cells, frames[0].count * sizeof *frames[0].cells)) {
                        ++failures;
                        fprintf(stderr, "%s/%s draws the same in velvet and %s\n", pack_names[i], name, palette.name);
                    }
                }
                for (int p = 0; p < 8; p++) free(frames[p].cells);
                if (inks_differ) ++inked;
                else printf("  ground only: %s/%s\n", pack_names[i], name);
            }
            applied += apply_targets(texts, lengths, j, c, pack_names[i], name);
        }
        printf("%-12s %3d components\n", pack_names[i], here);
        nt_json_destroy(j);
    }
    printf("%d components, %d placements in 8 palettes, %d whose glyphs take the palette's inks (the rest only its ground), %d applied to a host, %d failures\n",
           components, placements, inked, applied, failures);
    CHECK(components >= 100);
    for (size_t i = 0; i < 6; i++) free(texts[i]);
    return failures ? 1 : 0;
}
