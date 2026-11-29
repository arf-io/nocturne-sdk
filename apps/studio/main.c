/* Nocturne Studio: where the work is made.
 *
 *   nocturne-studio [project.nocturne.json]
 *   nocturne-studio --serve [PORT]         also in a browser
 *   nocturne-studio --starters             try every shelf material and report
 *   nocturne-studio --check-fields         check every option of the vocabulary has an editor
 *   nocturne-studio --sample NAME          open a sample screen (operations, form, logs, playing, viewer, agent)
 *   nocturne-studio --library DIR          keep saved screens in DIR (also NOCTURNE_STUDIO_LIBRARY; the default
 *                                          is ${XDG_DATA_HOME:-$HOME/.local/share}/nocturne/studio/screens)
 *   nocturne-studio FILE --export DIR      write the applications and leave */
#include "studio.h"

#include <nocturne/scene_graph.h>
#include <nocturne/scene_simulation.h>
#include <nocturne/scene_spatial.h>
#include "nocturne_stock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void frame(void *user, NtTimeUs now, NtCellSize size)
{
    studio_frame(user, now, size);
}

/* Cells in a rectangle of the stage frame that show something: a glyph, or a
 * background other than the screen's. */
static int drawn_cells(const Studio *studio, int x0, int y0, int w, int h)
{
    if (!studio->frame) return 0;
    unsigned r, g, b;
    sscanf(studio->project.background + 1, "%2x%2x%2x", &r, &g, &b);
    int drawn = 0;
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x) {
            NtCellView cell;
            NtCellBackground background = {0};
            if (nt_frame_cell(studio->frame, (NtCellPoint){x, y}, &cell) != NT_RESULT_OK) continue;
            (void)nt_frame_background(studio->frame, (NtCellPoint){x, y}, &background);
            const bool glyph = cell.glyph.count && cell.style.foreground.alpha && !(cell.glyph.count == 1 && cell.glyph.data[0] == ' ');
            const NtRgba c = background.color;
            const bool fill = c.alpha && (abs(c.red - (int)r) + abs(c.green - (int)g) + abs(c.blue - (int)b) > 6);
            if (glyph || fill) ++drawn;
        }
    return drawn;
}

/* Place every starter on a scratch project and check it: the scene accepts
 * it, it draws something where it was put within its first seconds, the
 * document the project compiles to loads in a fresh scene, and the saved
 * project reads back to the same document. One line per starter; the exit
 * status is the number that failed (at most 1). */
static int check_starters(Studio *studio)
{
    int failed = 0;
    for (int i = 0; i < starter_count(); ++i) {
        const Starter *starter = starter_at(i);
        Project project;
        project_init(&project, "check", 96, 28, i % NK_STORY_COUNT);
        Piece *piece = project_add(&project, starter->op, "{}", 2, 2, starter->w, starter->h);
        char *fields = starter_resolve(starter->fields, project.story, piece->id);
        piece_set_fields(piece, fields);
        free(fields);
        if (starter->commands) {
            char *parts = starter_resolve(starter->commands, project.story, piece->id);
            piece_set_parts(piece, parts);
            free(parts);
        }
        project_clear(&studio->project);
        studio->project = project;
        studio->scene_error[0] = 0;
        studio->playhead = 0.0;
        studio->playing = false;
        stage_rebuild(studio);
        if (studio->scene_error[0]) { ++failed; printf("refused  %-16s %-16s %s\n", starter->label, starter->op, studio->scene_error); continue; }
        int drawn = 0;
        static const double times[] = {0.3, 0.8, 1.5, 2.5, 4.0};
        for (int t = 0; t < 5; ++t) {
            studio->playhead = times[t];
            stage_update(studio, 0);
            const int n = drawn_cells(studio, 2, 2, starter->w, starter->h);
            if (n > drawn) drawn = n;
        }
        /* The document, in a scene of its own. */
        char *document = project_document(&studio->project), *steps = project_steps(&studio->project);
        NtScene *fresh = NULL;
        bool loads = steps && nt_scene_create(NULL, NULL, &fresh) == NT_RESULT_OK;
        if (loads) {
            nt_scene_register_stock(fresh);
            nt_scene_register_graph(fresh);
            nt_scene_register_spatial(fresh);
            nt_scene_register_simulation(fresh);
            nocturne_stock_register(fresh);
            loads = nt_scene_command(fresh, (NtByteView){steps, strlen(steps)}) == NT_RESULT_OK;
        }
        /* The project file, read back. */
        char *saved = project_save(&studio->project), error[120] = "";
        Project again = {0};
        bool round = saved && project_load(&again, saved, error, sizeof error);
        char *steps_again = round ? project_steps(&again) : NULL;
        round = round && steps_again && !strcmp(steps_again, steps);
        const int area = starter->w * starter->h;
        const bool ok = drawn > 0 && loads && round;
        if (!ok) ++failed;
        printf("%-8s %-16s %-16s %3d of %3d cells drawn%s%s\n", ok ? "ok" : "FAILED", starter->label, starter->op, drawn, area,
               loads ? "" : ", the document does not load", round ? "" : ", the saved project reads back differently");
        if (fresh) nt_scene_destroy(fresh);
        project_clear(&again);
        free(document); free(steps); free(saved); free(steps_again);
    }
    printf("%d of %d starters failed\n", failed, starter_count());
    /* Every element kind the scene knows is on the shelf, as a starter or a part of one. */
    int missing = 0;
    for (int i = 0; i < vocab_count(); ++i) {
        const Op *op = vocab_at(i);
        if (!op->element) continue;
        const char *where = NULL;
        char quoted[48];
        snprintf(quoted, sizeof quoted, "\"op\": \"%s\"", op->name);
        for (int k = 0; k < starter_count() && !where; ++k) {
            const Starter *starter = starter_at(k);
            if (!strcmp(starter->op, op->name)) where = starter->label;
            else if (starter->commands && strstr(starter->commands, quoted)) where = starter->label;
        }
        if (!where) { ++missing; printf("MISSING  %-16s is not on the shelf\n", op->name); }
        else if (strcmp(starter_at(0)->op, op->name)) printf("kind     %-16s %s\n", op->name, where);
    }
    printf("%d element kinds are not on the shelf\n", missing);
    if (missing) failed = 1;
    return failed ? 1 : 0;
}

/* ---- the vocabulary, field by field ----------------------------------- */

static uint32_t member_count(const NtJson *json, uint32_t at)
{
    return at == NT_JSON_NONE ? 0 : (uint32_t)nt_json_token(json, at)->count;
}

/* Compare the Studio's reading of a field table with the help document
 * itself, and that every field has an editor. */
static int check_table(const NtJson *json, uint32_t list, const Field *fields, int count, const char *where)
{
    int problems = 0;
    int n = 0;
    for (uint32_t at = list == NT_JSON_NONE ? NT_JSON_NONE : nt_json_first(json, list); at != NT_JSON_NONE; at = nt_json_after(json, list, at), ++n) {
        char name[64] = "", path[300];
        const uint32_t name_at = nt_json_field(json, at, "name");
        if (name_at != NT_JSON_NONE) nt_json_string(json, name_at, name, sizeof name, NULL);
        snprintf(path, sizeof path, "%s.%s", where, name);
        if (!strcmp(where, "common") && (!strcmp(name, "id") || !strcmp(name, "parent"))) { --n; continue; }
        const Field *field = NULL;
        for (int i = 0; i < count; ++i)
            if (!strcmp(fields[i].name, name)) field = &fields[i];
        if (!field) { printf("NO FIELD  %s\n", path); ++problems; continue; }
        char why[300] = "";
        if (!field_editable(field, why, sizeof why)) { printf("NO EDITOR %s (%s)\n", path, why); ++problems; }
        const uint32_t choices = nt_json_field(json, at, "choices");
        if (choices != NT_JSON_NONE && (int)member_count(json, choices) != field->choice_count) {
            printf("CHOICES   %s: %d of %u\n", path, field->choice_count, member_count(json, choices));
            ++problems;
        }
        const uint32_t members = nt_json_field(json, at, field->kind == FIELD_TUPLE ? "items" : "fields");
        if (members != NT_JSON_NONE) problems += check_table(json, members, field->fields, field->field_count, path);
    }
    if (n != count) { printf("COUNT     %s: the Studio reads %d fields, the scene has %d\n", where, count, n); ++problems; }
    return problems;
}

/* Every element kind and every resource a part can be: every option has an
 * editor, and the options sheet shows each one in exactly one layer. */
static int check_fields(Studio *studio)
{
    NtJsonWriter *writer;
    NtJson *json = NULL;
    if (nt_json_writer_create(NULL, 0, &writer) != NT_RESULT_OK) return 1;
    const NtJsonLimits limits = {.bytes = 8u << 20, .tokens = 1u << 20, .depth = 24};
    if (nt_scene_help(studio->scene, writer) != NT_RESULT_OK ||
        nt_json_parse(NULL, nt_json_writer_view(writer), &limits, &json, NULL) != NT_RESULT_OK) return 1;
    int problems = 0, checked = 0, options = 0;
    int common_count;
    const Field *common = vocab_common(&common_count);
    problems += check_table(json, nt_json_field(json, 0, "commonElementFields"), common, common_count, "common");
    const uint32_t list = nt_json_field(json, 0, "operations");
    for (uint32_t at = nt_json_first(json, list); at != NT_JSON_NONE; at = nt_json_after(json, list, at)) {
        char name[32] = "", kind[16] = "";
        nt_json_string(json, nt_json_field(json, at, "op"), name, sizeof name, NULL);
        nt_json_string(json, nt_json_field(json, at, "kind"), kind, sizeof kind, NULL);
        if (strcmp(kind, "element") && strcmp(kind, "resource")) continue;
        const Op *op = vocab_op(name);
        if (!op) { printf("NO OP     %s\n", name); ++problems; continue; }
        /* palette-set's one field is a JSON document; no material brings one. */
        if (!strcmp(name, "palette-set")) { printf("skipped   %s: its one field is a JSON document, and no material uses it\n", name); continue; }
        problems += check_table(json, nt_json_field(json, at, "fields"), op->fields, op->field_count, name);
        ++checked;
        if (strcmp(kind, "element")) continue;
        /* The sheet: a scratch piece of this kind, every layer. */
        project_clear(&studio->project);
        project_init(&studio->project, "check", 96, 28, 0);
        project_add(&studio->project, name, "{}", 0, 0, 10, 4);
        studio->selected = 0;
        studio->part = -1;
        int seen = 0;
        for (int layer = 0; layer < LAYER_COUNT; ++layer) {
            studio->options.all = true;
            studio->options.layer = layer;
            studio->options.open_count = 0;
            form_build(studio, &studio->options);
            for (int r = 0; r < studio->options.count; ++r)
                if (studio->options.rows[r].depth == 0 && studio->options.rows[r].field) ++seen;
        }
        const int wanted = op->field_count + common_count;
        options += seen;
        if (seen != wanted) { printf("SHEET     %s shows %d of its %d options\n", name, seen, wanted); ++problems; }
    }
    printf("%d element and resource kinds, %d options on their sheets, %d problems\n", checked, options, problems);
    nt_json_destroy(json);
    nt_json_writer_destroy(writer);
    studio->selected = -1;
    return problems ? 1 : 0;
}

int main(int argc, char **argv)
{
    static Studio studio;
    const char *file = NULL, *export_to = NULL, *sample = NULL, *library = NULL;
    bool starters = false, fields = false;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--starters")) starters = true;
        else if (!strcmp(argv[i], "--check-fields")) fields = true;
        else if (!strcmp(argv[i], "--export") && i + 1 < argc) export_to = argv[++i];
        else if (!strcmp(argv[i], "--sample") && i + 1 < argc) sample = argv[++i];
        else if (!strcmp(argv[i], "--library") && i + 1 < argc) library = argv[++i];
        else if (argv[i][0] != '-' && !file && strstr(argv[i], ".json")) file = argv[i];
    }

    /* The vocabulary comes from a scene with everything registered. */
    stage_rebuild(&studio);
    project_init(&studio.project, "Untitled", 96, 28, NK_STORY_VELVET);
    stage_rebuild(&studio);
    if (!studio.scene || !vocab_load(studio.scene)) {
        fprintf(stderr, "nocturne-studio: the scene registry did not load\n");
        return 1;
    }
    if (starters) return check_starters(&studio);
    if (fields) {
        studio.desk.index = 0;
        studio.options.index = 1;
        return check_fields(&studio);
    }

    library_set(library);
    snprintf(studio.file, sizeof studio.file, "untitled.nocturne.json");
    studio.file_given = file != NULL;
    if (file && !studio_open(&studio, file)) {
        /* A new project under that name. */
        snprintf(studio.file, sizeof studio.file, "%s", file);
        char name[64];
        const char *slash = strrchr(file, '/');
        snprintf(name, sizeof name, "%s", slash ? slash + 1 : file);
        char *dot = strchr(name, '.');
        if (dot) *dot = 0;
        snprintf(studio.project.name, sizeof studio.project.name, "%s", name);
    }
    if (sample) {
        const int index = sample_find(sample);
        if (index < 0 || !studio_open_sample(&studio, index)) {
            fprintf(stderr, "nocturne-studio: no sample named %s; there are", sample);
            for (int i = 0; i < sample_count(); ++i) {
                char slug[48], name[64], note[8];
                if (sample_info(i, slug, sizeof slug, name, sizeof name, note, sizeof note)) fprintf(stderr, " %s", slug);
            }
            fprintf(stderr, "\n");
            return 1;
        }
    }
    if (export_to) {
        char message[900];
        const bool ok = codegen_export(&studio.project, export_to, message, sizeof message);
        fprintf(ok ? stdout : stderr, "%s\n", message);
        return ok ? 0 : 1;
    }
    history_push(&studio.history, &studio.project);
    nk_story_set(studio.project.story, 0);

    if (nt_tree_create(NULL, &studio.tree) != NT_RESULT_OK) return 1;
    NtNodeId shell;
    if (nk_shell_mount(studio.tree, &shell) != NT_RESULT_OK) return 1;
    studio.sky = nk_sky_mount(studio.tree, shell, NULL);
    if (!studio.sky || !studio_mount(&studio, shell)) return 1;
    nk_sky_energy(studio.sky, 0.55, 0);

    const NkAppOptions options = {.name = "Nocturne Studio", .tree = studio.tree, .matte = nk_now()->ink,
                                  .frame = frame, .user = &studio, .size = {170, 50}};
    const int status = nk_app_run(&options, &argc, argv);
    nt_tree_destroy(studio.tree);
    nk_sky_free(studio.sky);
    if (studio.scene) nt_scene_destroy(studio.scene);
    project_clear(&studio.project);
    history_clear(&studio.history);
    vocab_free();
    free(studio.code);
    return status;
}
