#include "vocab.h"

#include "nk.h"
#include "sj.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Op *ops;
static int op_count;

static FieldKind kind_of(const NtJson *json, uint32_t type)
{
    static const struct { const char *name; FieldKind kind; } kinds[] = {
        {"number", FIELD_NUMBER}, {"integer", FIELD_INTEGER}, {"boolean", FIELD_BOOLEAN}, {"string", FIELD_STRING},
        {"choice", FIELD_CHOICE}, {"color", FIELD_COLOR}, {"glyph", FIELD_GLYPH}, {"object", FIELD_OBJECT},
    };
    for (size_t i = 0; i < sizeof kinds / sizeof kinds[0]; ++i)
        if (nt_json_string_equal(json, type, kinds[i].name)) return kinds[i].kind;
    return FIELD_OTHER;
}

static void text_at(const NtJson *json, uint32_t object, const char *name, char *out, size_t capacity)
{
    const uint32_t at = nt_json_field(json, object, name);
    out[0] = 0;
    if (at == NT_JSON_NONE) return;
    static char scratch[4096];
    if (nt_json_string(json, at, scratch, sizeof scratch, NULL) == NT_RESULT_OK) snprintf(out, capacity, "%s", scratch);
}

static int read_fields(const NtJson *json, uint32_t list, Field **out)
{
    *out = NULL;
    if (list == NT_JSON_NONE || nt_json_token(json, list)->type != NT_JSON_ARRAY) return 0;
    const int n = (int)nt_json_token(json, list)->count;
    if (!n) return 0;
    Field *fields = calloc((size_t)n, sizeof *fields);
    if (!fields) return 0;
    int i = 0;
    for (uint32_t at = nt_json_first(json, list); at != NT_JSON_NONE && i < n; at = nt_json_after(json, list, at), ++i) {
        Field *field = &fields[i];
        text_at(json, at, "name", field->name, sizeof field->name);
        text_at(json, at, "help", field->help, sizeof field->help);
        const uint32_t type = nt_json_field(json, at, "type");
        field->kind = type == NT_JSON_NONE ? FIELD_OTHER : kind_of(json, type);
        const uint32_t is_list = nt_json_field(json, at, "list");
        field->list = is_list != NT_JSON_NONE && nt_json_token(json, is_list)->type == NT_JSON_TRUE;
        const uint32_t low = nt_json_field(json, at, "minimum"), high = nt_json_field(json, at, "maximum");
        if (low != NT_JSON_NONE && high != NT_JSON_NONE) {
            field->bounded = true;
            field->minimum = nt_json_token(json, low)->number;
            field->maximum = nt_json_token(json, high)->number;
        }
        const uint32_t choices = nt_json_field(json, at, "choices");
        if (choices != NT_JSON_NONE && nt_json_token(json, choices)->type == NT_JSON_ARRAY)
            for (uint32_t c = nt_json_first(json, choices); c != NT_JSON_NONE && field->choice_count < 20; c = nt_json_after(json, choices, c))
                if (nt_json_string(json, c, field->choices[field->choice_count], sizeof field->choices[0], NULL) == NT_RESULT_OK)
                    ++field->choice_count;
        field->field_count = read_fields(json, nt_json_field(json, at, "fields"), &field->fields);
    }
    *out = fields;
    return n;
}

static void free_fields(Field *fields, int count)
{
    for (int i = 0; i < count; ++i) free_fields(fields[i].fields, fields[i].field_count);
    free(fields);
}

void vocab_free(void)
{
    for (int i = 0; i < op_count; ++i) free_fields(ops[i].fields, ops[i].field_count);
    free(ops);
    ops = NULL;
    op_count = 0;
}

bool vocab_load(NtScene *scene)
{
    NtJsonWriter *writer;
    if (nt_json_writer_create(NULL, 0, &writer) != NT_RESULT_OK) return false;
    NtJson *json = NULL;
    bool ok = nt_scene_help(scene, writer) == NT_RESULT_OK;
    const NtJsonLimits limits = {.bytes = 8u << 20, .tokens = 1u << 20, .depth = 24};
    ok = ok && nt_json_parse(NULL, nt_json_writer_view(writer), &limits, &json, NULL) == NT_RESULT_OK;
    if (ok) {
        const uint32_t list = nt_json_field(json, 0, "operations");
        const int n = list == NT_JSON_NONE ? 0 : (int)nt_json_token(json, list)->count;
        vocab_free();
        ops = calloc((size_t)(n ? n : 1), sizeof *ops);
        ok = ops != NULL;
        for (uint32_t at = ok ? nt_json_first(json, list) : NT_JSON_NONE; at != NT_JSON_NONE; at = nt_json_after(json, list, at)) {
            Op *op = &ops[op_count++];
            text_at(json, at, "op", op->name, sizeof op->name);
            text_at(json, at, "help", op->help, sizeof op->help);
            const uint32_t kind = nt_json_field(json, at, "kind");
            op->element = kind != NT_JSON_NONE && nt_json_string_equal(json, kind, "element");
            op->field_count = read_fields(json, nt_json_field(json, at, "fields"), &op->fields);
        }
    }
    nt_json_destroy(json);
    nt_json_writer_destroy(writer);
    return ok;
}

int vocab_count(void) { return op_count; }
const Op *vocab_at(int index) { return index >= 0 && index < op_count ? &ops[index] : NULL; }

const Op *vocab_op(const char *name)
{
    for (int i = 0; i < op_count; ++i)
        if (!strcmp(ops[i].name, name)) return &ops[i];
    return NULL;
}

const Field *vocab_field(const Op *op, const char *path)
{
    const Field *fields = op->fields;
    int count = op->field_count;
    const Field *found = NULL;
    while (*path) {
        const char *dot = strchr(path, '.');
        const size_t n = dot ? (size_t)(dot - path) : strlen(path);
        found = NULL;
        for (int i = 0; i < count; ++i)
            if (strlen(fields[i].name) == n && !strncmp(fields[i].name, path, n)) { found = &fields[i]; break; }
        if (!found) {
            /* A list index addresses the same member table. */
            bool digits = n > 0;
            for (size_t i = 0; i < n; ++i) digits = digits && path[i] >= '0' && path[i] <= '9';
            if (!digits) return NULL;
        } else {
            fields = found->fields;
            count = found->field_count;
        }
        path = dot ? dot + 1 : path + n;
    }
    return found;
}

/* ---- the shelf ------------------------------------------------------- */

#define FRAME "\"framed\":true,\"glyphs\":{\"style\":\"rounded\"},\"border\":{\"foreground\":\"$line\"}"
#define CONTROL "\"style\":{\"normal\":{\"foreground\":\"$text\",\"background\":\"$raised\"},\"focused\":{\"foreground\":\"$ink\",\"background\":\"$c\"},\"engaged\":{\"foreground\":\"$ink\",\"background\":\"$b\"}}"

static const Starter starters[] = {
    {"TYPE", "Label", "label", "Aa", "A line of text.", 18, 1,
     "{\"text\":\"A quiet line\",\"foreground\":\"$text\"}", NULL},
    {"TYPE", "Title", "label", "A A", "Letter-spaced capitals.", 26, 1,
     "{\"text\":\"N O C T U R N E\",\"foreground\":\"$bright\"}", NULL},
    {"TYPE", "Ink-in text", "text-effect", "\xe2\x96\x91""A", "Text that arrives cluster by cluster.", 34, 1,
     "{\"text\":\"Every letter has an entrance\",\"foreground\":\"$text\",\"effect\":{\"durationUs\":420000,"
     "\"schedule\":{\"staggerUs\":28000},\"visibility\":\"reveal\",\"opacityEasing\":\"ease-out\",\"glyphs\":{\"kind\":\"scramble\",\"intervalUs\":40000}},"
     "\"frameUs\":16000}", NULL},
    {"TYPE", "Digits", "digits", "88", "A large number.", 24, 5,
     "{\"value\":2030,\"face\":\"segments\",\"sampling\":\"braille\",\"stroke\":1,\"foreground\":\"$b\"}", NULL},
    {"TYPE", "Paragraph", "label", "\xc2\xb6", "Wrapped text.", 34, 3,
     "{\"text\":\"Light follows attention. Characters leave ripples. Ordinary data gets an extraordinary room.\","
     "\"wrap\":\"word\",\"foreground\":\"$dim\"}", NULL},

    {"FORM", "Panel", "panel", "\xe2\x96\xa2", "A fill and a rounded frame.", 30, 8,
     "{" FRAME ",\"fill\":\"$deep\",\"title\":{\"text\":\" PANEL \",\"style\":{\"foreground\":\"$dim\"}}}", NULL},
    {"FORM", "Plate", "panel", "\xe2\x96\x92", "A plain fill.", 24, 6, "{\"fill\":\"$raised\"}", NULL},
    {"FORM", "Rule", "rule", "\xe2\x94\x80", "A hairline.", 30, 1, "{\"foreground\":\"$line\"}", NULL},
    {"FORM", "Travelling rule", "rule", "\xe2\x95\x8c", "A rule whose pattern moves.", 30, 1,
     "{\"foreground\":\"$c\",\"pattern\":{\"glyphs\":[\"\xe2\x94\x80\",\"\xe2\x94\x80\",\"\xe2\x94\x80\",\"\xe2\x94\x81\",\"\xe2\x94\x80\",\"\xe2\x94\x80\",\"\xc2\xb7\",\"\xe2\x94\x80\"],\"stepUs\":90000}}", NULL},

    {"CONTROL", "Button", "button", "\xe2\x96\xa3", "A pressable label.", 14, 1, "{\"label\":\"Launch\"," CONTROL "}", NULL},
    {"CONTROL", "Checkbox", "checkbox", "\xe2\x98\x91", "A checkable label.", 18, 1,
     "{\"label\":\"Telemetry\",\"checked\":true," CONTROL "}", NULL},
    {"CONTROL", "Choice list", "choice", "\xe2\x98\xb0", "A list with a selection.", 20, 4,
     "{\"kind\":\"list\",\"entries\":[{\"label\":\"Velvet\"},{\"label\":\"Tidal\"},{\"label\":\"Copper\"},{\"label\":\"Pearl\"}],\"selected\":1," CONTROL "}", NULL},
    {"CONTROL", "Progress", "progress", "\xe2\x96\xb0", "A smooth bar.", 30, 1,
     "{\"value\":62,\"maximum\":100,\"filled\":{\"foreground\":\"$c\",\"background\":\"$raised\"},"
     "\"remaining\":{\"foreground\":\"$line\",\"background\":\"$raised\"},\"ramp\":{\"kind\":\"eighths-right\"}}", NULL},
    {"CONTROL", "Spinner", "wait", "\xe2\xa0\x8b", "Something is happening.", 2, 1, "{\"foreground\":\"$c\"}", NULL},
    {"CONTROL", "Editor", "editor", "\xe2\x96\x8f""T", "An editable text document.", 34, 5,
     "{\"text\":\"Type here.\",\"wrap\":\"word\"," CONTROL "}", NULL},
    {"CONTROL", "Scrollbar", "scrollbar", "\xe2\x96\x90", "A scroll position.", 1, 8,
     "{\"content\":100,\"viewport\":30,\"offset\":20,\"vertical\":true,\"thumb\":{\"foreground\":\"$dim\"},\"track\":{\"foreground\":\"$line\"}}", NULL},

    {"DATA", "Line chart", "plot", "\xe2\xa0\x8a\xe2\xa0\x91", "A braille line.", 40, 10,
     "{\"kind\":\"line\",\"sampling\":\"braille\",\"foreground\":\"$c\",\"autoX\":true,\"autoY\":true,\"data\":["
     "{\"x\":0,\"y\":3},{\"x\":1,\"y\":4},{\"x\":2,\"y\":3.4},{\"x\":3,\"y\":6},{\"x\":4,\"y\":5},{\"x\":5,\"y\":8},{\"x\":6,\"y\":7.2},"
     "{\"x\":7,\"y\":9},{\"x\":8,\"y\":6.5},{\"x\":9,\"y\":7},{\"x\":10,\"y\":10},{\"x\":11,\"y\":9.2},{\"x\":12,\"y\":11}]}", NULL},
    {"DATA", "Bars", "plot", "\xe2\x96\x82\xe2\x96\x86", "Half-block bars.", 28, 10,
     "{\"kind\":\"bars\",\"sampling\":\"half-block\",\"foreground\":\"$d\",\"autoY\":true,\"barGap\":1,\"sampleColors\":true,\"data\":["
     "{\"y\":4,\"color\":\"$a\"},{\"y\":7,\"color\":\"$b\"},{\"y\":5,\"color\":\"$c\"},{\"y\":9,\"color\":\"$d\"},{\"y\":6,\"color\":\"$e\"}]}", NULL},
    {"DATA", "Donut", "plot", "\xe2\x97\x8b", "Shares of a whole.", 22, 10,
     "{\"kind\":\"donut\",\"sampling\":\"braille\",\"holeRatio\":0.6,\"sampleColors\":true,\"data\":["
     "{\"y\":5,\"color\":\"$a\"},{\"y\":3,\"color\":\"$b\"},{\"y\":4,\"color\":\"$c\"},{\"y\":2,\"color\":\"$d\"}]}", NULL},
    {"DATA", "Scatter", "plot", "\xe2\x81\x96", "Points.", 30, 10,
     "{\"kind\":\"scatter\",\"sampling\":\"braille\",\"foreground\":\"$b\",\"autoX\":true,\"autoY\":true,\"data\":["
     "{\"x\":1,\"y\":2},{\"x\":2,\"y\":5},{\"x\":3,\"y\":3},{\"x\":4,\"y\":7},{\"x\":5,\"y\":4},{\"x\":6,\"y\":8},{\"x\":7,\"y\":6},{\"x\":8,\"y\":9}]}", NULL},

    {"ATMOSPHERE", "Starfield", "backdrop", "\xe2\x8b\x86", "Stars in three dimensions under a camera.", 60, 16,
     "{\"layers\":[{\"kind\":\"stars\",\"stars\":{\"source\":\"lattice\",\"cellSize\":18,\"radius\":90,\"perCell\":2,\"output\":\"glyphs\"}}],"
     "\"view\":{\"background\":\"$ink\",\"camera\":{\"pose\":{\"position\":[0,0,{\"expression\":{\"multiply\":[{\"time\":\"s\"},1.5]}}]}},"
     "\"fovDegrees\":70,\"nearDepth\":0.2,\"farDepth\":300},\"frameUs\":33000,\"clock\":{\"expression\":{\"time\":\"s\"}}}", NULL},
    {"ATMOSPHERE", "Embers", "particle-effect", "\xe2\x88\xb4", "Sparks drifting upward.", 40, 12,
     "{\"emitter\":{\"seed\":7,\"periodUs\":60000,\"birthsPerTick\":1,\"capacity\":160,\"lifetimeMinUs\":1400000,\"lifetimeMaxUs\":2600000,"
     "\"origin\":{\"min\":[4,11],\"max\":[36,11]},\"velocity\":{\"min\":[-1.5,-5],\"max\":[1.5,-2]},\"acceleration\":[0,-0.6],"
     "\"birthColor\":\"$d\",\"endColor\":\"$ink\",\"colorEasing\":\"ease-in\"},\"paint\":{\"glyph\":\"\xc2\xb7\"},\"frameIntervalUs\":33000,"
     "\"motion\":{\"swayAmplitude\":[1.2,0],\"swayPeriodUs\":1800000,\"glitterPeriodUs\":300000,\"glitterMinAlpha\":90}}", NULL},
    {"ATMOSPHERE", "Haze", "panel", "\xe2\x96\x93", "A slow field of colour behind everything.", 60, 16,
     "{\"material\":\"$id-mat\"}",
     "[{\"op\":\"paint\",\"id\":\"$id-paint\",\"kind\":\"palette\",\"field\":{\"pattern\":\"aurora\",\"scaleX\":70,\"scaleY\":24,\"rotation\":\"swing\","
     "\"rotationPeriodUs\":24000000,\"swingDegrees\":25},\"palette\":{\"colors\":[\"$ink\",\"$deep\",\"$raised\",\"$ink\"],\"address\":\"reflect\"}},"
     "{\"op\":\"material\",\"id\":\"$id-mat\",\"fill\":\"$id-paint\",\"repaintUs\":66000}]"},

    {"SPACE", "Model", "model-view", "\xe2\x97\x87", "A mesh, lit and turning.", 34, 14,
     "{\"mesh\":\"$id-mesh\",\"azimuth\":{\"expression\":{\"multiply\":[{\"time\":\"s\"},24]}},\"elevation\":18,\"distance\":4.4,"
     "\"draw\":\"faces-and-wire\",\"tint\":\"$c\",\"wire\":\"$bright\",\"sample\":{\"mode\":\"braille\"},\"light\":{\"direction\":[0.4,0.8,0.5],\"ambient\":0.35},"
     "\"frameUs\":33000,\"clock\":{\"expression\":{\"time\":\"s\"}}}",
     "[{\"op\":\"mesh\",\"id\":\"$id-mesh\",\"obj\":\"v 0 1.2 0\\nv 1 0 1\\nv 1 0 -1\\nv -1 0 -1\\nv -1 0 1\\nv 0 -1.2 0\\n"
     "f 1 2 3\\nf 1 3 4\\nf 1 4 5\\nf 1 5 2\\nf 6 3 2\\nf 6 4 3\\nf 6 5 4\\nf 6 2 5\\n\"}]"},
};

int starter_count(void) { return (int)(sizeof starters / sizeof starters[0]); }
const Starter *starter_at(int index) { return index >= 0 && index < starter_count() ? &starters[index] : NULL; }

char *starter_resolve(const char *text, int story, const char *id)
{
    if (!text) return NULL;
    const NkStory *s = nk_story(story);
    const struct { const char *token; NtRgba color; } colors[] = {
        {"$ink", s->ink}, {"$deep", s->deep}, {"$raised", s->raised}, {"$line", s->line}, {"$faint", s->faint},
        {"$dim", s->dim}, {"$text", s->text}, {"$bright", s->bright}, {"$good", s->good}, {"$warn", s->warn}, {"$bad", s->bad},
        {"$a", s->a}, {"$b", s->b}, {"$c", s->c}, {"$d", s->d}, {"$e", s->e},
    };
    SjBuffer out = {0};
    for (const char *p = text; *p;) {
        if (*p != '$') { sj_put(&out, p++, 1); continue; }
        if (!strncmp(p, "$id", 3)) { sj_puts(&out, id); p += 3; continue; }
        bool replaced = false;
        for (size_t i = 0; i < sizeof colors / sizeof colors[0] && !replaced; ++i) {
            const size_t n = strlen(colors[i].token);
            if (!strncmp(p, colors[i].token, n)) {
                sj_printf(&out, "#%02x%02x%02x", colors[i].color.red, colors[i].color.green, colors[i].color.blue);
                p += n;
                replaced = true;
            }
        }
        if (!replaced) sj_put(&out, p++, 1);
    }
    return sj_take(&out);
}
