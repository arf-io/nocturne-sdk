/* From a project to programs: the same document, a runnable application in
 * each language that has a runtime for it. */
#include "studio.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

const char *const language_labels[LANG_COUNT] = {"C", "Rust", "Go", "Python", "TypeScript", "JSON"};

extern const char embedded_nocturne_app_h[];

static bool uses(const Project *project, const char *const *ops)
{
    for (int i = 0; i < project->count; ++i)
        for (const char *const *op = ops; *op; ++op)
            if (!strcmp(project->pieces[i].op, *op)) return true;
    return false;
}

static const char *const graph_ops[] = {"graph", NULL};
static const char *const spatial_ops[] = {"model-view", "backdrop", "graph-scene", "layer-view", NULL};
static const char *const simulation_ops[] = {"simulation-view", NULL};

static bool uses_spatial(const Project *project)
{
    return uses(project, spatial_ops) || (project->commands && strstr(project->commands, "\"mesh\"") != NULL);
}

/* A name safe to use as a file and target name. */
static void slug(const char *name, char *out, size_t capacity)
{
    size_t n = 0;
    for (const char *p = name; *p && n + 1 < capacity; ++p) {
        const char c = *p;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out[n++] = c;
        else if (c >= 'A' && c <= 'Z') out[n++] = (char)(c - 'A' + 'a');
        else if (n && out[n - 1] != '-') out[n++] = '-';
    }
    while (n && out[n - 1] == '-') --n;
    if (!n) { memcpy(out, "scene", 6); return; }
    out[n] = 0;
}

/* JSON text as a C string literal, one command per source line where it can be. */
static void c_literal(SjBuffer *out, const char *json)
{
    sj_puts(out, "    \"");
    int depth = 0;
    bool string = false, escaped = false;
    for (const char *p = json; *p; ++p) {
        const char c = *p;
        if (c == '"') sj_puts(out, "\\\"");
        else if (c == '\\') sj_puts(out, "\\\\");
        else if ((unsigned char)c >= 0x80) sj_printf(out, "\\x%02x\"\"", (unsigned char)c);
        else sj_put(out, &c, 1);
        if (string) {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') string = false;
            continue;
        }
        if (c == '"') string = true;
        if (c == '{' || c == '[') ++depth;
        if (c == '}' || c == ']') --depth;
        if (c == ',' && depth == 1) sj_puts(out, "\"\n    \"");
    }
    sj_puts(out, "\"");
}

static char *generate_c(const Project *project)
{
    char *steps = project_steps(project);
    if (!steps) return NULL;
    SjBuffer out = {0};
    sj_printf(&out, "/* %s\n * Made in Nocturne Studio. The scene is data: change it here, or reopen\n"
                    " * project.json in the Studio. feed() is where live data comes in. */\n", project->name);
    if (uses(project, graph_ops)) sj_puts(&out, "#define NOCTURNE_APP_GRAPH\n");
    if (uses_spatial(project)) sj_puts(&out, "#define NOCTURNE_APP_SPATIAL\n");
    if (uses(project, simulation_ops)) sj_puts(&out, "#define NOCTURNE_APP_SIMULATION\n");
    sj_puts(&out, "#define NOCTURNE_APP_IMPLEMENTATION\n#include \"nocturne_app.h\"\n\n#include <stdio.h>\n#include <string.h>\n\n");
    sj_puts(&out, "/* Every piece is two commands: a slot that places it and the element itself. */\nstatic const char scene[] =\n");
    c_literal(&out, steps);
    sj_puts(&out, ";\n\n");
    sj_puts(&out, "/* Called before every frame with the scene's time in microseconds. A command\n"
                  " * for an existing id merges into that element, so send only what changed. */\n"
                  "static void feed(NtScene *stage, NtTimeUs now, void *user)\n{\n    (void)stage; (void)now; (void)user;\n");
    for (int i = 0; i < project->count; ++i) {
        const Piece *piece = &project->pieces[i];
        const char *field = !strcmp(piece->op, "label") ? "\\\"text\\\":\\\"...\\\"" :
                            !strcmp(piece->op, "progress") || !strcmp(piece->op, "digits") ? "\\\"value\\\":42" :
                            !strcmp(piece->op, "plot") ? "\\\"data\\\":[{\\\"x\\\":0,\\\"y\\\":1}]" : NULL;
        if (!field) continue;
        sj_printf(&out, "    /* const char update[] = \"{\\\"op\\\":\\\"%s\\\",\\\"id\\\":\\\"%s\\\",%s}\";\n"
                        "     * nt_scene_command(stage, (NtByteView){update, strlen(update)}); */\n", piece->op, piece->id, field);
        break;
    }
    sj_printf(&out, "}\n\nint main(void)\n{\n    return nocturne_app_run(\"%s\", scene, %d, %d, feed, NULL);\n}\n",
              project->name, project->columns, project->rows);
    free(steps);
    return sj_take(&out);
}

static char *generate_cmake(const Project *project)
{
    char name[64];
    slug(project->name, name, sizeof name);
    const bool graph = uses(project, graph_ops), spatial = uses_spatial(project), simulation = uses(project, simulation_ops);
    SjBuffer out = {0};
    sj_printf(&out, "cmake_minimum_required(VERSION 3.20)\nproject(%s LANGUAGES C)\n\n", name);
    sj_printf(&out, "# cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/nocturne-install && cmake --build build\n"
                    "find_package(Nocturne 2.0 CONFIG REQUIRED%s%s%s%s)\n\n", graph || spatial || simulation ? " COMPONENTS" : "",
              graph ? " graph" : "", spatial || simulation ? " spatial" : "", simulation ? " simulation" : "");
    sj_printf(&out, "add_executable(%s main.c)\ntarget_link_libraries(%s PRIVATE Nocturne::posix_host%s%s%s)\n", name, name,
              graph ? " Nocturne::graph" : "", spatial || simulation ? " Nocturne::spatial" : "", simulation ? " Nocturne::simulation" : "");
    sj_printf(&out, "target_compile_definitions(%s PRIVATE _POSIX_C_SOURCE=200809L _DARWIN_C_SOURCE)\n"
                    "set_target_properties(%s PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)\n", name, name);
    return sj_take(&out);
}

char *codegen(const Project *project, int language)
{
    if (language == LANG_C) return generate_c(project);
    if (language == LANG_JSON) {
        char *document = project_document(project);
        char *pretty = document ? sj_pretty(document, 2) : NULL;
        free(document);
        return pretty;
    }
    return NULL;
}

static bool write_file(const char *directory, const char *name, const char *text)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", directory, name);
    FILE *file = fopen(path, "w");
    if (!file) return false;
    const bool ok = fputs(text, file) >= 0;
    return fclose(file) == 0 && ok;
}

static bool make_directory(const char *path)
{
    char partial[1024];
    snprintf(partial, sizeof partial, "%s", path);
    for (char *p = partial + 1; *p; ++p)
        if (*p == '/') {
            *p = 0;
            if (mkdir(partial, 0777) && errno != EEXIST) return false;
            *p = '/';
        }
    return !mkdir(partial, 0777) || errno == EEXIST;
}

bool codegen_export(const Project *project, const char *directory, char *message, size_t capacity)
{
    char name[64], c_directory[1024];
    slug(project->name, name, sizeof name);
    snprintf(c_directory, sizeof c_directory, "%s/c", directory);
    if (!make_directory(c_directory)) {
        snprintf(message, capacity, "cannot create %s", c_directory);
        return false;
    }
    char *saved = project_save(project), *document = codegen(project, LANG_JSON), *source = generate_c(project), *cmake = generate_cmake(project);
    SjBuffer readme = {0};
    sj_printf(&readme, "# %s\n\nMade in Nocturne Studio.\n\n| File | What |\n|---|---|\n"
                       "| `project.json` | The Studio project: reopen it with `nocturne-studio project.json`. |\n"
                       "| `scene.json` | The compiled scene document. Every Nocturne binding plays it. |\n"
                       "| `c/` | A C application: `main.c`, the one-header runtime `nocturne_app.h` and a CMake file. |\n\n"
                       "## Build the C application\n\n```sh\ncmake -S c -B c/build -DCMAKE_PREFIX_PATH=/path/to/nocturne-install\n"
                       "cmake --build c/build\n./c/build/%s\n```\n\nCtrl+Q leaves. `feed()` in `c/main.c` runs before every frame: send scene\n"
                       "commands from it to show live data.\n\n## Play the document elsewhere\n\n```sh\nnocturne-play ...            # see apps/players for the Rust, Go, Python, TypeScript and browser players\n```\n",
              project->name, name);
    char *readme_text = sj_take(&readme);
    const bool ok = saved && document && source && cmake && readme_text &&
                    write_file(directory, "project.json", saved) && write_file(directory, "scene.json", document) &&
                    write_file(directory, "README.md", readme_text) && write_file(c_directory, "main.c", source) &&
                    write_file(c_directory, "CMakeLists.txt", cmake) &&
                    write_file(c_directory, "nocturne_app.h", embedded_nocturne_app_h);
    free(saved); free(document); free(source); free(cmake); free(readme_text);
    snprintf(message, capacity, ok ? "exported to %s" : "could not write to %s", directory);
    return ok;
}
