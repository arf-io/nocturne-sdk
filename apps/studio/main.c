/* Nocturne Studio: where the work is made.
 *
 *   nocturne-studio [project.nocturne.json]
 *   nocturne-studio --serve [PORT]         also in a browser
 *   nocturne-studio --starters             try every shelf material and report
 *   nocturne-studio FILE --export DIR      write the applications and leave */
#include "studio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void frame(void *user, NtTimeUs now, NtCellSize size)
{
    studio_frame(user, now, size);
}

/* Place every starter on a scratch project and say which the scene accepts. */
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
            free(project.commands);
            project.commands = starter_resolve(starter->commands, project.story, piece->id);
        }
        project_clear(&studio->project);
        studio->project = project;
        studio->scene_error[0] = 0;
        stage_rebuild(studio);
        if (studio->scene_error[0]) { ++failed; printf("refused  %-18s %s\n", starter->label, studio->scene_error); }
        else printf("ok       %-18s %s\n", starter->label, starter->op);
    }
    return failed ? 1 : 0;
}

int main(int argc, char **argv)
{
    static Studio studio;
    const char *file = NULL, *export_to = NULL;
    bool starters = false;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--starters")) starters = true;
        else if (!strcmp(argv[i], "--export") && i + 1 < argc) export_to = argv[++i];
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

    snprintf(studio.file, sizeof studio.file, "untitled.nocturne.json");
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
