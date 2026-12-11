/* The level gauge as the scene op "level", and a small runner for a scene
 * document that uses it.
 *
 *   level_scene DOCUMENT.json [--dump PATH]
 *
 * The document is {"size": [columns, rows], "steps": [command, ...]}. Each
 * step is one transaction; the frame is rendered after each, so pointer
 * commands land on what was drawn. The last frame is printed as text, or
 * written to PATH as cells for tools/render/cells2png.py. */
#include "level.h"

#include <nocturne/scene.h>
#include <nocturne/text.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Every field is property-backed, so a change of one of them alone is
 * written to the live node without calling apply, and input-made values
 * survive in snapshots. */
static const NtSceneField level_fields[] = {
    {"value", NT_SCENE_NUMBER, NT_SCENE_BOUNDED, 0, 1, NULL, NULL, "The level, 0 to 1.", NULL, 0, 0, 0, NT_PROPERTY_VALUE},
    {"ink", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, "The colour at the top of the fill; absent is the stock ink.", NULL, 0, 0, 0,
     NT_PROPERTY_FOREGROUND},
    {"empty", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, "The colour behind the fill; absent is stock.", NULL, 0, 0, 0,
     NT_PROPERTY_BACKGROUND},
    {"caption", NT_SCENE_STRING, NT_SCENE_BOUNDED, 0, 64, NULL, NULL, "Words under the gauge, at most 64 bytes.", NULL, 0, 0, 0,
     NT_PROPERTY_TEXT},
};

/* Mount on the first realization, update in place after. */
static NtResult apply_level(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    NtTree *tree = nt_scene_context_tree(c);
    const LevelOptions o = {nt_scene_number(nt_scene_get(a, "value")), nt_scene_color(nt_scene_get(a, "ink")),
                            nt_scene_color(nt_scene_get(a, "empty")), nt_scene_text(nt_scene_get(a, "caption")), 0};
    NtNodeId node = nt_scene_context_node(c);
    (void)user;
    if (node.tree) {
        const NtPropertyAssignment set[] = {
            {{node, NT_PROPERTY_VALUE}, {.kind = NT_VALUE_REAL, .as.real = o.value}},
            {{node, NT_PROPERTY_FOREGROUND}, {.kind = NT_VALUE_RGBA, .as.rgba = o.ink}},
            {{node, NT_PROPERTY_BACKGROUND}, {.kind = NT_VALUE_RGBA, .as.rgba = o.empty}},
            {{node, NT_PROPERTY_TEXT}, {.kind = NT_VALUE_TEXT, .as.text = o.caption}},
        };
        return nt_tree_properties_apply(tree, set, sizeof set / sizeof *set);
    }
    /* nt_scene_context_mount reads an absent focusable or hitTestable as
     * false; an interactive op supplies its own default. */
    NtMountOptions mount = nt_scene_context_mount(c);
    if (!nt_scene_present(nt_scene_get(a, "focusable"))) mount.focusable = true;
    if (!nt_scene_present(nt_scene_get(a, "hitTestable"))) mount.hit_testable = true;
    const NtResult result = level_mount(tree, nt_scene_context_parent(c), mount, &o, &node);
    return result != NT_RESULT_OK ? result : nt_scene_context_bind(c, node);
}

/* After each dispatch and advance: raise "/element/<id>/changed" with the
 * new value when input changed it. (The gauge's own intent reaches rules as
 * "/element/<id>/intent-4c564c31" with value 0.) */
typedef struct Seen { double value; bool known; } Seen;
static NtResult collect_level(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    Seen *seen;
    NtValue now;
    (void)a;
    (void)user;
    NtResult result = nt_scene_context_memory(c, sizeof *seen, NULL, (void **)&seen);
    if (result == NT_RESULT_OK)
        result = nt_tree_property_get(nt_scene_context_tree(c), (NtPropertyRef){nt_scene_context_node(c), NT_PROPERTY_VALUE}, &now);
    if (result != NT_RESULT_OK || (seen->known && seen->value == now.as.real)) return result;
    const bool first = !seen->known;
    *seen = (Seen){now.as.real, true};
    return first ? NT_RESULT_OK : nt_scene_context_emit(c, "changed", now.as.real, (NtByteView){NULL, 0});
}

static const NtSceneOp level_op = {"level", "A vertical level gauge with a caption; arrow keys and a press change it.",
                                   NT_SCENE_OP_ELEMENT, level_fields, sizeof level_fields / sizeof *level_fields, NULL,
                                   apply_level, NULL, 0, "level_mount", NULL, NULL, collect_level};

static char *slurp(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    char *text = NULL;
    long n;
    if (f && !fseek(f, 0, SEEK_END) && (n = ftell(f)) >= 0 && !fseek(f, 0, SEEK_SET) && (text = malloc((size_t)n + 1)))
        *size = fread(text, 1, (size_t)n, f);
    if (f) fclose(f);
    return text;
}

static int output(const NtFrame *frame, NtCellSize size, const char *path)
{
    FILE *out = path ? fopen(path, "w") : stdout;
    if (!out) return 0;
    for (int32_t y = 0; y < (int32_t)size.rows; ++y) {
        for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
            NtCellView cell;
            if (nt_frame_cell(frame, (NtCellPoint){x, y}, &cell) != NT_RESULT_OK) continue;
            const bool lead = cell.glyph.count && cell.lead.x == x;
            uint32_t scalar = 32;
            size_t offset = 0;
            if (lead && nt_utf8_decode(cell.glyph, &offset, &scalar) != NT_RESULT_OK) scalar = 0xfffd;
            const NtRgba f = cell.style.foreground, b = cell.style.background;
            if (path) fprintf(out, "%d\t%d\t%u\t%u\t%u\n", x, y, scalar, ((unsigned)f.red << 16) | ((unsigned)f.green << 8) | f.blue,
                              ((unsigned)b.red << 16) | ((unsigned)b.green << 8) | b.blue);
            else if (lead) fwrite(cell.glyph.data, 1, cell.glyph.count, out);
            else if (!cell.glyph.count) putchar(' ');
        }
        if (!path) putchar('\n');
    }
    return path ? fclose(out) == 0 : 1;
}

int main(int argc, char **argv)
{
    const char *dump = argc == 4 && !strcmp(argv[2], "--dump") ? argv[3] : NULL;
    if (argc != 2 && !dump) { fprintf(stderr, "usage: level_scene DOCUMENT.json [--dump PATH]\n"); return 2; }
    size_t length = 0;
    char *text = slurp(argv[1], &length);
    NtScene *scene = NULL;
    NtJson *doc = NULL;
    const NtFrame *frame = NULL;
    int ok = 0;
    if (!text || nt_scene_create(NULL, NULL, &scene) || nt_scene_register_stock(scene) || nt_scene_register(scene, &level_op) ||
        nt_json_parse(NULL, (NtByteView){text, length}, NULL, &doc, NULL)) {
        fprintf(stderr, "level_scene: cannot read %s\n", argv[1]);
        goto done;
    }
    const uint32_t size_at = nt_json_field(doc, 0, "size"), steps = nt_json_field(doc, 0, "steps");
    if (size_at == NT_JSON_NONE || steps == NT_JSON_NONE || nt_json_token(doc, size_at)->count != 2) goto done;
    const NtCellSize size = {(uint32_t)nt_json_token(doc, size_at + 1)->number, (uint32_t)nt_json_token(doc, size_at + 2)->number};
    size_t index = 0;
    for (uint32_t step = nt_json_first(doc, steps); step != NT_JSON_NONE; step = nt_json_after(doc, steps, step), ++index) {
        if (nt_scene_command(scene, nt_json_span(doc, step)) != NT_RESULT_OK) {
            fprintf(stderr, "step %zu failed: %s\n", index, nt_scene_error(scene));
            goto done;
        }
        if (nt_scene_render(scene, size, &frame) != NT_RESULT_OK) goto done;
    }
    ok = frame && output(frame, size, dump);
done:
    nt_json_destroy(doc);
    nt_scene_destroy(scene);
    free(text);
    return ok ? 0 : 1;
}
