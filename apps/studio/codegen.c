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
extern const char embedded_nocturne_stock_h[];
extern const char embedded_nocturne_feed_h[];

/* Whether any piece, or any part of one, is one of these ops. */
static bool uses(const Project *project, const char *const *ops)
{
    for (int i = 0; i < project->count; ++i) {
        const Piece *piece = &project->pieces[i];
        for (const char *const *op = ops; *op; ++op) {
            if (!strcmp(piece->op, *op)) return true;
            for (int k = 0; k < piece->part_count; ++k) {
                char *name = sj_get(piece->parts[k], "op"), text[32] = "";
                if (name) sj_string(name, text, sizeof text);
                free(name);
                if (!strcmp(text, *op)) return true;
            }
        }
    }
    return false;
}

static const char *const graph_ops[] = {"graph", NULL};
static const char *const spatial_ops[] = {"model-view", "backdrop", "graph-scene", "layer-view", "mesh", "image", NULL};
static const char *const simulation_ops[] = {"simulation-view", NULL};

/* Whether one of the screen's own commands is of this op. */
static bool commands_use(const Project *project, const char *op)
{
    for (int k = 0; k < project->command_count; ++k) {
        char *name = sj_get(project->commands[k], "op"), text[32] = "";
        if (name) sj_string(name, text, sizeof text);
        free(name);
        if (!strcmp(text, op)) return true;
    }
    return false;
}

static bool uses_spatial(const Project *project)
{
    return uses(project, spatial_ops) || commands_use(project, "mesh") || commands_use(project, "image");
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

/* A project's name is whatever its file says, and the file may come from
 * anyone. Written into a comment, a string literal or a heading it must stay
 * there: control characters, quotes, backslashes, the characters that end a
 * comment and the '?' of a trigraph each become an apostrophe. Bytes of
 * UTF-8 above ASCII are kept. */
static void plain_name(const char *name, char *out, size_t capacity)
{
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *)name; *p && n + 1 < capacity; ++p)
        out[n++] = (*p < 0x20 || *p == 0x7f || strchr("\"\\*/?`<>", *p)) ? '\'' : (char)*p;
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
        /* Line breaks in JSON are only ever whitespace between values. */
        if (c == '\n' || c == '\r') continue;
        if (c == '"') sj_puts(out, "\\\"");
        else if (c == '\\') sj_puts(out, "\\\\");
        else if (c == '?') sj_puts(out, "\\?");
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
    char title[160];
    plain_name(project->name, title, sizeof title);
    sj_printf(&out, "/* %s\n * Made in Nocturne Studio. The scene is data: change it here, or reopen\n"
                    " * project.json in the Studio. feed() is where live data comes in. */\n", title);
    if (uses(project, graph_ops)) sj_puts(&out, "#define NOCTURNE_APP_GRAPH\n");
    if (uses_spatial(project)) sj_puts(&out, "#define NOCTURNE_APP_SPATIAL\n");
    if (uses(project, simulation_ops)) sj_puts(&out, "#define NOCTURNE_APP_SIMULATION\n");
    sj_puts(&out, "#define NOCTURNE_APP_IMPLEMENTATION\n#include \"nocturne_app.h\"\n#define NOCTURNE_FEED_IMPLEMENTATION\n#include \"nocturne_feed.h\"\n\n"
                  "#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n\n");
    sj_puts(&out, "/* Every piece is two commands: a slot that places it and the element itself. */\nstatic const char scene[] =\n");
    c_literal(&out, steps);
    sj_puts(&out, ";\n\n");
    /* The live data: what each source writes, read by nocturne_feed.h. */
    char *feeds = project_feeds(project);
    sj_puts(&out, "/* The live data the screen shows: each entry names the element and option it\n"
                  " * writes and where the values come from (see nocturne_feed.h). Replace a\n"
                  " * source with your own data by sending commands from feed() instead. */\nstatic const char feeds[] =\n");
    c_literal(&out, feeds ? feeds : "[]");
    free(feeds);
    sj_puts(&out, ";\n\n");
    sj_puts(&out, "/* Called before every frame with the scene's time in microseconds. A command\n"
                  " * for an existing id merges into that element, so send only what changed. */\n"
                  "static void feed(NtScene *stage, NtTimeUs now, void *user)\n{\n    (void)user;\n"
                  "    static NocturneFeeds *live;\n"
                  "    if (!live) live = nocturne_feeds_create(feeds);\n"
                  "    if (nocturne_feeds_run(live, stage, now) != NT_RESULT_OK && getenv(\"NOCTURNE_APP_CHECK\")) {\n"
                  "        fprintf(stderr, \"live data refused: %s\\n\", nocturne_feeds_error(live));\n"
                  "        exit(1);\n"
                  "    }\n}\n");
    sj_printf(&out, "\nint main(void)\n{\n    return nocturne_app_run(\"%s\", scene, %d, %d, feed, NULL);\n}\n",
              title, project->columns, project->rows);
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
    char heading[160];
    plain_name(project->name, heading, sizeof heading);
    sj_printf(&readme, "# %s\n\nMade in Nocturne Studio.\n\n| File | What |\n|---|---|\n"
                       "| `project.json` | The Studio project: reopen it with `nocturne-studio project.json`. |\n"
                       "| `scene.json` | The compiled scene document. A player that registers the formulas in `c/nocturne_stock.h` plays it; the live data runs only in the C program. |\n"
                       "| `c/` | A C application: `main.c`, the one-header runtime `nocturne_app.h`, the stock formulas `nocturne_stock.h` and a CMake file. |\n\n"
                       "## Build the C application\n\n```sh\ncmake -S c -B c/build -DCMAKE_PREFIX_PATH=/path/to/nocturne-install\n"
                       "cmake --build c/build\n./c/build/%s\n```\n\nCtrl+Q leaves. `feed()` in `c/main.c` runs before every frame: send scene\n"
                       "commands from it to show live data.\n\n## Play the document elsewhere\n\n```sh\nnocturne-play ...            # see apps/players for the Rust, Go, Python, TypeScript and browser players\n```\n",
              heading, name);
    /* A Gallery screen: its feed comes with it, in every language it is written in. */
    const char *feed_names[8], *feed_texts[8];
    const int feeds = project->feed[0] ? example_feed_sources(project->feed, feed_names, feed_texts, 8) : 0;
    bool feeds_written = true;
    if (feeds) {
        const bool needs = example_needs_feed(project->feed);
        sj_printf(&readme, "\n## The feed\n\nThis is the Gallery's `%s`. Its feed, the code that keeps it supplied with live data%s, is in `feed/`"
                           " (", project->feed, needs ? " and registers formulas the document names" : "");
        for (int k = 0; k < feeds; ++k) sj_printf(&readme, "%s`%s`", k ? ", " : "", feed_names[k]);
        sj_printf(&readme, "), as it runs in the Gallery, on the Gallery's exhibit runtime (`apps/gallery/exhibit.h`). The programs above play"
                           " the document without it: %s\n",
                  needs ? "they cannot load it until the feed's formulas are registered, as the Gallery's player does." :
                          "the screen draws and moves as the document says, and the live data arrives when the feed runs beside it.");
        char feed_directory[1024];
        snprintf(feed_directory, sizeof feed_directory, "%s/feed", directory);
        feeds_written = make_directory(feed_directory);
        for (int k = 0; feeds_written && k < feeds; ++k) feeds_written = write_file(feed_directory, feed_names[k], feed_texts[k]);
    }
    char *readme_text = sj_take(&readme);
    const bool ok = feeds_written && saved && document && source && cmake && readme_text &&
                    write_file(directory, "project.json", saved) && write_file(directory, "scene.json", document) &&
                    write_file(directory, "README.md", readme_text) && write_file(c_directory, "main.c", source) &&
                    write_file(c_directory, "CMakeLists.txt", cmake) &&
                    write_file(c_directory, "nocturne_app.h", embedded_nocturne_app_h) &&
                    write_file(c_directory, "nocturne_stock.h", embedded_nocturne_stock_h) &&
                    write_file(c_directory, "nocturne_feed.h", embedded_nocturne_feed_h);
    free(saved); free(document); free(source); free(cmake); free(readme_text);
    snprintf(message, capacity, ok ? "exported to %s" : "could not write to %s", directory);
    return ok;
}
