/* The declarative layer's second pass: setters keep nodes, tuples, the
 * resource table, a full reset, chunked advances, hover and pressed
 * selectors, editor state in snapshots, host-named intents and callback
 * instances with parameters. */
#include <nocturne/scene.h>
#include <nocturne/controls.h>
#include <nocturne/widgets.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"scene_layer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)

static const NtCellSize size = {40, 8};

static NtResult run(NtScene *scene, const char *json) { return nt_scene_command(scene,(NtByteView){json,strlen(json)}); }

static void ok(NtScene *scene, const char *json)
{
    if (run(scene,json) != NT_RESULT_OK) {
        fprintf(stderr,"command failed: %s\n  %s\n",nt_scene_error(scene),json);
        exit(EXIT_FAILURE);
    }
}

static void bad(NtScene *scene, const char *json, const char *where)
{
    if (run(scene,json) == NT_RESULT_OK) { fprintf(stderr,"accepted: %s\n",json); exit(EXIT_FAILURE); }
    if (where && !strstr(nt_scene_error(scene),where)) {
        fprintf(stderr,"expected error containing %s, got %s\n",where,nt_scene_error(scene));
        exit(EXIT_FAILURE);
    }
}

static char *text_of(NtScene *scene, int which)
{
    NtJsonWriter *w;
    CHECK(nt_json_writer_create(NULL,0,&w) == NT_RESULT_OK);
    CHECK((which == 0 ? nt_scene_info(scene,w) : nt_scene_snapshot(scene,w)) == NT_RESULT_OK);
    const NtByteView v = nt_json_writer_view(w);
    char *out = malloc(v.count + 1);
    memcpy(out,v.data,v.count);
    out[v.count] = 0;
    nt_json_writer_destroy(w);
    return out;
}

static char *frame_of(NtScene *scene)
{
    const NtFrame *frame;
    CHECK(nt_scene_render(scene,size,&frame) == NT_RESULT_OK);
    const size_t capacity = (size_t)size.columns * size.rows * 24 + 1;
    char *out = malloc(capacity);
    size_t n = 0;
    for (int32_t y = 0; y < (int32_t)size.rows; y++)
        for (int32_t x = 0; x < (int32_t)size.columns; x++) {
            NtCellView c;
            CHECK(nt_frame_cell(frame,(NtCellPoint){x,y},&c) == NT_RESULT_OK);
            n += (size_t)snprintf(out + n,capacity - n,"|%.*s%02x%02x%02x%02x",(int)c.glyph.count,c.glyph.count ? c.glyph.data : "",
                                 c.style.foreground.red,c.style.foreground.blue,c.style.background.red,c.style.background.blue);
        }
    out[n] = 0;
    return out;
}

static NtScene *fresh(const NtSceneOptions *options)
{
    NtScene *scene;
    CHECK(nt_scene_create(NULL,options,&scene) == NT_RESULT_OK && nt_scene_register_stock(scene) == NT_RESULT_OK);
    return scene;
}

static NtResult press(NtScene *scene, NtCellPoint at, bool down)
{
    const NtEvent e = {.kind = down ? NT_EVENT_POINTER_DOWN : NT_EVENT_POINTER_UP, .at = nt_scene_time(scene),
                       .data = {.pointer = {.id = 1, .position = at, .button = NT_BUTTON_PRIMARY, .pressed = down ? NT_BUTTON_PRIMARY : 0, .has_position = true, .modifiers = 0}}};
    NtDispatchResult routed;
    const NtFrame *frame;
    CHECK(nt_scene_render(scene,size,&frame) == NT_RESULT_OK);
    return nt_scene_dispatch(scene,&e,(NtByteView){0},NULL,&routed);
}

static NtResult move(NtScene *scene, NtCellPoint at, uint32_t held)
{
    const NtEvent e = {.kind = NT_EVENT_POINTER_MOVE, .at = nt_scene_time(scene), .data = {.pointer = {.id = 1, .position = at, .button = 0, .pressed = held, .has_position = true, .modifiers = 0}}};
    NtDispatchResult routed;
    const NtFrame *frame;
    CHECK(nt_scene_render(scene,size,&frame) == NT_RESULT_OK);
    return nt_scene_dispatch(scene,&e,(NtByteView){0},NULL,&routed);
}

/* ---- setters keep the node, focus and state ---- */

static NtResult refuse_apply(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)a; (void)user;
    return nt_scene_context_fail(c,NULL,"refused");
}

static void setters(void)
{
    NtScene *scene = fresh(NULL);
    ok(scene,"[{\"op\":\"box\",\"id\":\"root\",\"kind\":\"column\"},"
             "{\"op\":\"button\",\"id\":\"go\",\"parent\":\"root\",\"label\":\"Go\"},"
             "{\"op\":\"checkbox\",\"id\":\"tick\",\"parent\":\"root\",\"label\":\"Tick\"},"
             "{\"op\":\"workspace\",\"id\":\"desk\",\"parent\":\"root\",\"preferred\":{\"columns\":10,\"rows\":2}},"
             "{\"op\":\"editor\",\"id\":\"ed\",\"parent\":\"root\",\"text\":\"abc\"}]");
    const NtFrame *frame;
    CHECK(nt_scene_render(scene,size,&frame) == NT_RESULT_OK);
    NtTree *tree = nt_scene_tree(scene);
    NtNodeId button, tick, editor;
    CHECK(nt_tree_hit(tree,(NtCellPoint){1,0},&button) == NT_RESULT_OK && button.tree);
    CHECK(nt_tree_hit(tree,(NtCellPoint){1,1},&tick) == NT_RESULT_OK && tick.tree);
    CHECK(nt_tree_hit(tree,(NtCellPoint){1,4},&editor) == NT_RESULT_OK && editor.tree);
    /* Check the box, then hold a press on the button: it takes focus. */
    CHECK(press(scene,(NtCellPoint){1,1},true) == NT_RESULT_OK && press(scene,(NtCellPoint){1,1},false) == NT_RESULT_OK);
    CHECK(press(scene,(NtCellPoint){1,0},true) == NT_RESULT_OK);
    bool held = false, checked = false;
    CHECK(nt_button_pressed(tree,button,&held) == NT_RESULT_OK && held);
    CHECK(nt_checkbox_get(tree,tick,&checked) == NT_RESULT_OK && checked);
    const NtNodeId focus = nt_tree_focus(tree);
    CHECK(focus.slot == button.slot && focus.generation == button.generation);
    /* Change every property that used to remount. */
    ok(scene,"[{\"op\":\"button\",\"id\":\"go\",\"label\":\"Go now\",\"style\":{\"normal\":{\"foreground\":\"#ff0000\"}}},"
             "{\"op\":\"checkbox\",\"id\":\"tick\",\"label\":\"Tick it\"},"
             "{\"op\":\"workspace\",\"id\":\"desk\",\"preferred\":{\"columns\":12,\"rows\":2}},"
             "{\"op\":\"editor\",\"id\":\"ed\",\"wrap\":\"word\"}]");
    CHECK(nt_scene_render(scene,size,&frame) == NT_RESULT_OK);
    NtNodeId after;
    CHECK(nt_tree_hit(tree,(NtCellPoint){1,0},&after) == NT_RESULT_OK);
    CHECK(after.slot == button.slot && after.generation == button.generation);
    CHECK(nt_tree_hit(tree,(NtCellPoint){1,1},&after) == NT_RESULT_OK);
    CHECK(after.slot == tick.slot && after.generation == tick.generation);
    CHECK(nt_tree_hit(tree,(NtCellPoint){1,4},&after) == NT_RESULT_OK);
    CHECK(after.slot == editor.slot && after.generation == editor.generation);
    CHECK(nt_tree_focus(tree).slot == button.slot && nt_tree_focus(tree).generation == button.generation);
    CHECK(nt_button_pressed(tree,button,&held) == NT_RESULT_OK && held);
    CHECK(nt_checkbox_get(tree,tick,&checked) == NT_RESULT_OK && checked);
    /* A later failure in the same transaction puts the checkbox back as input left it. */
    char *before = text_of(scene,1), *frame_before = frame_of(scene);
    const NtSceneOp refuse = {.name = "refuse", .kind = NT_SCENE_OP_ELEMENT, .apply = refuse_apply};
    CHECK(nt_scene_register(scene,&refuse) == NT_RESULT_OK);
    bad(scene,"[{\"op\":\"checkbox\",\"id\":\"tick\",\"label\":\"Again\",\"checked\":false},"
              "{\"op\":\"refuse\",\"id\":\"no\",\"parent\":\"root\"}]","refused");
    char *after_text = text_of(scene,1), *frame_after = frame_of(scene);
    CHECK(!strcmp(before,after_text) && !strcmp(frame_before,frame_after));
    CHECK(nt_checkbox_get(tree,tick,&checked) == NT_RESULT_OK && checked);
    free(before); free(after_text); free(frame_before); free(frame_after);
    /* Mount fields change in place too. */
    ok(scene,"{\"op\":\"button\",\"id\":\"go\",\"focusable\":false}");
    CHECK(nt_scene_render(scene,size,&frame) == NT_RESULT_OK);
    CHECK(nt_tree_hit(tree,(NtCellPoint){1,0},&after) == NT_RESULT_OK && after.slot == button.slot &&
          after.generation == button.generation);
    CHECK(!nt_tree_focus(tree).tree);
    nt_scene_destroy(scene);
}

/* ---- tuples ---- */

static const NtSceneField point_items[] = {
    {.name = "x", .type = NT_SCENE_NUMBER, .flags = 0, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = NULL, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    {.name = "y", .type = NT_SCENE_NUMBER, .flags = NT_SCENE_BOUNDED, .minimum = -10, .maximum = 10, .choices = NULL, .fallback = NULL, .help = NULL, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    {.name = "name", .type = NT_SCENE_STRING, .flags = 0, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = NULL, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
};
static const NtSceneField path_fields[] = {
    {.name = "points", .type = NT_SCENE_TUPLE, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "Vertices.", .fields = point_items, .field_count = 3, .min_items = 1, .max_items = 8, .property = 0},
    {.name = "origin", .type = NT_SCENE_TUPLE, .flags = 0, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = NULL, .fields = point_items, .field_count = 3, .min_items = 0, .max_items = 0, .property = 0},
};
static double tuple_sum;

static NtResult sum_path(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)c; (void)user;
    const NtSceneArg list = nt_scene_get(a,"points"), origin = nt_scene_get(a,"origin");
    tuple_sum = nt_scene_number(nt_scene_item(origin,0)) + nt_scene_number(nt_scene_item(origin,1));
    for (size_t i = 0; i < nt_scene_items(list); i++) {
        const NtSceneArg p = nt_scene_item(list,i);
        CHECK(nt_scene_items(p) == 3);
        tuple_sum += nt_scene_number(nt_scene_item(p,0)) * 10 + nt_scene_number(nt_scene_item(p,1));
        CHECK(nt_scene_text(nt_scene_item(p,2)).count == 1);
    }
    return NT_RESULT_OK;
}

static void tuples(void)
{
    NtScene *scene = fresh(NULL);
    const NtSceneOp op = {.name = "path", .kind = NT_SCENE_OP_COMMAND, .fields = path_fields, .field_count = 2, .apply = sum_path};
    CHECK(nt_scene_register(scene,&op) == NT_RESULT_OK);
    ok(scene,"{\"op\":\"path\",\"points\":[[1,2,\"a\"],[3,-4,\"b\"]],\"origin\":[100,1,\"o\"]}");
    CHECK(tuple_sum == 101 + 12 + 26);
    bad(scene,"{\"op\":\"path\",\"points\":[[1,2]]}","$.points[0]");
    bad(scene,"{\"op\":\"path\",\"points\":[[1,20,\"a\"]]}","$.points[0][1]");
    bad(scene,"{\"op\":\"path\",\"points\":[[1,2,3]]}","$.points[0][2]");
    bad(scene,"{\"op\":\"path\",\"points\":[]}","$.points");
    NtJsonWriter *w;
    CHECK(nt_json_writer_create(NULL,0,&w) == NT_RESULT_OK && nt_scene_help(scene,w) == NT_RESULT_OK);
    const NtByteView help = nt_json_writer_view(w);
    char *text = malloc(help.count + 1);
    memcpy(text,help.data,help.count);
    text[help.count] = 0;
    CHECK(strstr(text,"\"type\":\"tuple\"") && strstr(text,"\"items\":["));
    free(text);
    nt_json_writer_destroy(w);
    nt_scene_destroy(scene);
}

/* ---- resources ---- */

static int blobs_live;
typedef struct Blob { int value; struct Blob *base; } Blob;
static void blob_destroy(void *object) { free(object); blobs_live--; }

static const NtSceneField blob_fields[] = {
    {.name = "value", .type = NT_SCENE_INTEGER, .flags = NT_SCENE_BOUNDED, .minimum = 0, .maximum = 100, .choices = NULL, .fallback = NULL, .help = NULL, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    {.name = "base", .type = NT_SCENE_RESOURCE, .flags = 0, .minimum = 0, .maximum = 0, .choices = "blob", .fallback = NULL, .help = "Another blob this one adds to.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
};
static NtResult make_blob(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    Blob *b = calloc(1,sizeof *b);
    b->value = (int)nt_scene_integer(nt_scene_get(a,"value"));
    if (nt_scene_present(nt_scene_get(a,"base"))) {
        void *base;
        if (nt_scene_context_resource(c,nt_scene_get(a,"base"),&base,NULL)) { free(b); return NT_RESULT_INVALID_ARGUMENT; }
        b->base = base;
    }
    blobs_live++;
    if (b->value == 99) { blob_destroy(b); return nt_scene_context_fail(c,"value","Refused"); }
    return nt_scene_context_provide(c,b,blob_destroy);
}
static const NtSceneField show_fields[] = {
    {.name = "blob", .type = NT_SCENE_RESOURCE, .flags = NT_SCENE_REQUIRED, .minimum = 0, .maximum = 0, .choices = "blob", .fallback = NULL, .help = NULL, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
};
static int shows;
static NtResult show_blob(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    void *object;
    NtResult r = nt_scene_context_resource(c,nt_scene_get(a,"blob"),&object,NULL);
    if (r) return r;
    const Blob *b = object;
    char text[32];
    snprintf(text,sizeof text,"blob %d",b->value + (b->base ? b->base->value : 0));
    const NtLabelOptions l = {.text={text,strlen(text)},.style={.tab_stop = 4,.width = {.ambiguous=NT_WIDTH_ONE,.emoji=NT_WIDTH_TWO},
                                                     .color = {.foreground={255,255,255,255},.background={0,0,0,255}}}};
    shows++;
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_label_set(nt_scene_context_tree(c),node,&l);
    NtNodeId out;
    r = nt_label_mount(nt_scene_context_tree(c),nt_scene_context_parent(c),nt_scene_context_mount(c),&l,&out);
    return r ? r : nt_scene_context_bind(c,out);
}

static void register_blobs(NtScene *scene)
{
    const NtSceneOp blob = {.name = "blob", .kind = NT_SCENE_OP_RESOURCE, .fields = blob_fields, .field_count = 2, .apply = make_blob};
    const NtSceneOp show = {.name = "show", .kind = NT_SCENE_OP_ELEMENT, .fields = show_fields, .field_count = 1, .apply = show_blob};
    CHECK(nt_scene_register(scene,&blob) == NT_RESULT_OK && nt_scene_register(scene,&show) == NT_RESULT_OK);
}

/* Whether a row of the frame reads needle (ASCII glyphs). */
static int frame_has(NtScene *scene, const char *needle)
{
    const NtFrame *frame;
    CHECK(nt_scene_render(scene,size,&frame) == NT_RESULT_OK);
    for (int32_t y = 0; y < (int32_t)size.rows; y++) {
        char line[128] = "";
        for (int32_t x = 0; x < (int32_t)size.columns; x++) {
            NtCellView c;
            CHECK(nt_frame_cell(frame,(NtCellPoint){x,y},&c) == NT_RESULT_OK);
            line[x] = c.glyph.count == 1 ? c.glyph.data[0] : ' ';
        }
        if (strstr(line,needle)) return 1;
    }
    return 0;
}

static void resources(void)
{
    NtScene *scene = fresh(NULL);
    register_blobs(scene);
    bad(scene,"{\"op\":\"show\",\"id\":\"s\",\"blob\":\"a\"}","create dependencies before consumers");
    ok(scene,"[{\"op\":\"blob\",\"id\":\"a\",\"value\":4},{\"op\":\"blob\",\"id\":\"b\",\"value\":1,\"base\":\"a\"},"
             "{\"op\":\"show\",\"id\":\"s\",\"blob\":\"b\"}]");
    CHECK(blobs_live == 2 && frame_has(scene,"blob 5"));
    char *info = text_of(scene,0);
    CHECK(strstr(info,"{\"id\":\"a\",\"op\":\"blob\",\"dependencies\":[],\"consumers\":[\"b\"]}"));
    CHECK(strstr(info,"{\"id\":\"b\",\"op\":\"blob\",\"dependencies\":[\"a\"],\"consumers\":[\"s\"]}"));
    free(info);
    /* Removal order: consumers before resources. */
    bad(scene,"{\"op\":\"remove-resource\",\"id\":\"a\"}","Resources depend on it");
    bad(scene,"{\"op\":\"remove-resource\",\"id\":\"b\"}","remove consumers before resources");
    bad(scene,"{\"op\":\"blob\",\"id\":\"a\",\"value\":5}","Resources depend on it");
    /* Replacing a resource realizes its consumers again. */
    const int before = shows;
    ok(scene,"{\"op\":\"blob\",\"id\":\"b\",\"value\":2,\"base\":\"a\"}");
    CHECK(shows == before + 1 && blobs_live == 2 && frame_has(scene,"blob 6"));
    /* A failed transaction leaks nothing and changes nothing. */
    char *was = text_of(scene,1);
    bad(scene,"[{\"op\":\"blob\",\"id\":\"c\",\"value\":3},{\"op\":\"blob\",\"id\":\"d\",\"value\":99}]","Refused");
    CHECK(blobs_live == 2);
    char *now = text_of(scene,1);
    CHECK(!strcmp(was,now));
    free(now);
    /* Snapshots carry resources; a restore rebuilds them. */
    NtScene *other = fresh(NULL);
    register_blobs(other);
    CHECK(nt_scene_restore(other,(NtByteView){was,strlen(was)}) == NT_RESULT_OK);
    CHECK(blobs_live == 4 && frame_has(other,"blob 6"));
    char *again = text_of(other,1);
    CHECK(!strcmp(was,again));
    free(again);
    free(was);
    nt_scene_destroy(other);
    CHECK(blobs_live == 2);
    ok(scene,"[{\"op\":\"remove\",\"id\":\"s\"},{\"op\":\"remove-resource\",\"id\":\"b\"},{\"op\":\"remove-resource\",\"id\":\"a\"}]");
    CHECK(blobs_live == 0);
    nt_scene_destroy(scene);
}

/* ---- reset ---- */

static void reset(void)
{
    NtScene *used = fresh(NULL), *clean = fresh(NULL);
    register_blobs(used);
    register_blobs(clean);
    ok(used,"[{\"op\":\"define\",\"path\":\"/x\",\"value\":3},{\"op\":\"blob\",\"id\":\"a\",\"value\":4},"
            "{\"op\":\"panel\",\"id\":\"p\",\"fill\":\"#203040\"},{\"op\":\"show\",\"id\":\"s\",\"parent\":\"p\",\"blob\":\"a\"},"
            "{\"op\":\"trigger\",\"id\":1,\"source\":\"/x\",\"threshold\":5,\"target\":\"/x\",\"value\":1}]");
    CHECK(nt_scene_advance(used,250000,NT_MOTION_FULL) == NT_RESULT_OK);
    ok(used,"{\"op\":\"reset\"}");
    CHECK(blobs_live == 0 && nt_scene_time(used) == 0);
    char *a = text_of(used,0), *b = text_of(clean,0);
    CHECK(!strcmp(a,b));
    free(a); free(b);
    a = text_of(used,1); b = text_of(clean,1);
    CHECK(!strcmp(a,b));
    free(a); free(b);
    a = frame_of(used); b = frame_of(clean);
    CHECK(!strcmp(a,b));
    free(a); free(b);
    /* And it behaves as fresh: the same document gives the same scene. */
    const char *doc = "[{\"op\":\"panel\",\"id\":\"p\",\"fill\":\"#405060\"},{\"op\":\"label\",\"id\":\"l\",\"parent\":\"p\",\"text\":\"hi\"}]";
    ok(used,doc);
    ok(clean,doc);
    CHECK(nt_scene_advance(used,100000,NT_MOTION_FULL) == NT_RESULT_OK && nt_scene_advance(clean,100000,NT_MOTION_FULL) == NT_RESULT_OK);
    a = text_of(used,1); b = text_of(clean,1);
    CHECK(!strcmp(a,b));
    free(a); free(b);
    a = frame_of(used); b = frame_of(clean);
    CHECK(!strcmp(a,b));
    free(a); free(b);
    nt_scene_destroy(used);
    nt_scene_destroy(clean);
}

/* ---- chunked advances ---- */

static void chunks(void)
{
    const char *failing = "[{\"op\":\"define\",\"path\":\"/n\",\"value\":0},{\"op\":\"define\",\"path\":\"/d\",\"value\":1},"
                          "{\"op\":\"trigger\",\"id\":1,\"source\":\"/n\",\"threshold\":-1,\"debounceMs\":2500,\"commands\":[{\"op\":\"set\",\"path\":\"/n\","
                          "\"expression\":{\"divide\":[1,{\"path\":\"/d\"}]}}]},{\"op\":\"set\",\"path\":\"/d\",\"value\":0}]";
    NtScene *whole = fresh(NULL), *chunked = fresh(&(NtSceneOptions){.advance_chunk_steps = 240});
    ok(whole,failing);
    ok(chunked,failing);
    /* Whole: the rule that fails at 2.5 s rolls the entire advance back. */
    CHECK(nt_scene_advance(whole,3000000,NT_MOTION_FULL) != NT_RESULT_OK);
    CHECK(nt_scene_time(whole) == 0);
    /* Chunked: steps 1..240 committed, so the clock stands at step 240, 2 s. */
    CHECK(nt_scene_advance(chunked,3000000,NT_MOTION_FULL) != NT_RESULT_OK);
    CHECK(nt_scene_time(chunked) == 2000000);
    char *info = text_of(chunked,0);
    CHECK(strstr(info,"\"step\":240"));
    free(info);
    /* Without a failure both end at the same place. */
    ok(whole,"{\"op\":\"remove-trigger\",\"id\":1}");
    ok(chunked,"{\"op\":\"remove-trigger\",\"id\":1}");
    CHECK(nt_scene_advance(whole,3000000,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_scene_advance(chunked,3000000,NT_MOTION_FULL) == NT_RESULT_OK);
    char *a = text_of(whole,1), *b = text_of(chunked,1);
    CHECK(!strcmp(a,b));
    free(a); free(b);
    nt_scene_destroy(whole);
    nt_scene_destroy(chunked);
}

/* ---- hover and pressed ---- */

static void pointer_states(void)
{
    NtScene *scene = fresh(NULL);
    ok(scene,"[{\"op\":\"box\",\"id\":\"root\",\"kind\":\"column\"},"
             "{\"op\":\"button\",\"id\":\"a\",\"parent\":\"root\",\"label\":\"A\",\"role\":\"b\"},"
             "{\"op\":\"button\",\"id\":\"b\",\"parent\":\"root\",\"label\":\"B\",\"role\":\"b\"},"
             "{\"op\":\"style-rule\",\"id\":1,\"selector\":{\"op\":\"button\",\"states\":{\"hovered\":true}},"
             "\"style\":{\"label\":\"hover\"}},"
             "{\"op\":\"style-rule\",\"id\":2,\"priority\":5,\"selector\":{\"op\":\"button\",\"states\":{\"pressed\":true}},"
             "\"style\":{\"label\":\"down\"}}]");
    char *plain = frame_of(scene);
    CHECK(move(scene,(NtCellPoint){1,1},0) == NT_RESULT_OK);
    CHECK(frame_has(scene,"hover") && frame_has(scene,"A"));
    CHECK(press(scene,(NtCellPoint){1,1},true) == NT_RESULT_OK);
    CHECK(frame_has(scene,"down"));
    CHECK(move(scene,(NtCellPoint){1,0},NT_BUTTON_PRIMARY) == NT_RESULT_OK);
    /* Still pressed on b, now hovering a. */
    CHECK(frame_has(scene,"down") && frame_has(scene,"hover"));
    CHECK(press(scene,(NtCellPoint){1,0},false) == NT_RESULT_OK);
    CHECK(!frame_has(scene,"down") && frame_has(scene,"hover"));
    CHECK(move(scene,(NtCellPoint){30,6},0) == NT_RESULT_OK);
    /* Off every element: neither state holds (b keeps the focus it took). */
    CHECK(!frame_has(scene,"hover") && !frame_has(scene,"down") && frame_has(scene,"A") && frame_has(scene,"B"));
    free(plain);
    nt_scene_destroy(scene);
}

/* ---- editor state in snapshots ---- */

static NtResult type(NtScene *scene, const char *text)
{
    NtResult r = NT_RESULT_OK;
    for (const char *p = text; *p && !r; p++) {
        const NtEvent key = {.kind = NT_EVENT_KEY, .at = nt_scene_time(scene), .data = {.key = {.key = (uint32_t)(unsigned char)*p, .modifiers = 0, .state = NT_KEY_PRESS}}};
        NtDispatchResult routed;
        r = nt_scene_dispatch(scene,&key,(NtByteView){p,1},NULL,&routed);
    }
    return r;
}

static void editor_snapshot(void)
{
    NtScene *scene = fresh(NULL);
    ok(scene,"{\"op\":\"editor\",\"id\":\"ed\",\"text\":\"abc\"}");
    CHECK(press(scene,(NtCellPoint){0,0},true) == NT_RESULT_OK && press(scene,(NtCellPoint){0,0},false) == NT_RESULT_OK);
    CHECK(type(scene,"XY") == NT_RESULT_OK);
    char *frame = frame_of(scene), *snap = text_of(scene,1);
    CHECK(strstr(snap,"\"saved\":{\"ed\":{\"text\":\"XYabc\",\"anchor\":[2,1],\"active\":[2,1]}"));
    NtScene *other = fresh(NULL);
    CHECK(nt_scene_restore(other,(NtByteView){snap,strlen(snap)}) == NT_RESULT_OK);
    char *frame2 = frame_of(other), *snap2 = text_of(other,1);
    CHECK(!strcmp(frame,frame2) && !strcmp(snap,snap2));
    /* Both continue identically. */
    CHECK(type(scene,"Z") == NT_RESULT_OK && type(other,"Z") == NT_RESULT_OK);
    free(frame); free(frame2); free(snap2);
    frame = frame_of(scene); frame2 = frame_of(other);
    CHECK(!strcmp(frame,frame2) && frame_has(other,"XYZabc"));
    free(frame); free(frame2); free(snap);
    nt_scene_destroy(other);
    nt_scene_destroy(scene);
}

/* ---- editing keys: absent selects the stock map, an empty list none, a list its own ---- */

static NtResult tap(NtScene *scene, uint32_t code, uint32_t modifiers)
{
    NtEvent event = {.kind = NT_EVENT_KEY, .at = nt_scene_time(scene)};
    event.data.key = (NtKeyInput){code, modifiers, NT_KEY_PRESS};
    NtDispatchResult routed;
    return nt_scene_dispatch(scene,&event,(NtByteView){0},NULL,&routed);
}

static void editing_keys(void)
{
    static const char *const ops[] = {"editor", "prompt"};
    for (size_t i = 0; i < 2; i++) {
        char json[256];
        NtScene *scene = fresh(NULL);
        snprintf(json,sizeof json,"{\"op\":\"%s\",\"id\":\"ed\",\"text\":\"abc\"}",ops[i]);
        ok(scene,json);
        ok(scene,"{\"op\":\"focus\",\"id\":\"ed\"}");
        CHECK(frame_has(scene,"abc"));
        CHECK(tap(scene,NT_KEY_END,NT_MOD_CONTROL) == NT_RESULT_OK && tap(scene,NT_KEY_BACKSPACE,0) == NT_RESULT_OK);
        CHECK(frame_has(scene,"ab") && !frame_has(scene,"abc"));
        CHECK(tap(scene,NT_KEY_HOME,NT_MOD_CONTROL) == NT_RESULT_OK && tap(scene,NT_KEY_DELETE,0) == NT_RESULT_OK);
        CHECK(frame_has(scene,"b") && !frame_has(scene,"ab"));
        /* An empty list: keys do nothing. */
        snprintf(json,sizeof json,"{\"op\":\"%s\",\"id\":\"ed\",\"keys\":[]}",ops[i]);
        ok(scene,json);
        CHECK(tap(scene,NT_KEY_DELETE,0) == NT_RESULT_OK && tap(scene,NT_KEY_BACKSPACE,0) == NT_RESULT_OK && frame_has(scene,"b"));
        /* A list of the caller's own: only what it binds. */
        snprintf(json,sizeof json,"{\"op\":\"%s\",\"id\":\"ed\",\"keys\":[{\"key\":\"x\",\"modifiers\":[\"control\"],\"action\":\"delete-next\"}]}",ops[i]);
        ok(scene,json);
        CHECK(tap(scene,NT_KEY_DELETE,0) == NT_RESULT_OK && frame_has(scene,"b"));
        CHECK(tap(scene,'x',NT_MOD_CONTROL) == NT_RESULT_OK && !frame_has(scene,"b"));
        nt_scene_destroy(scene);
    }
}

/* ---- intents of host-mounted nodes ---- */

static void host_intents(void)
{
    NtScene *scene = fresh(NULL);
    ok(scene,"[{\"op\":\"box\",\"id\":\"root\",\"kind\":\"column\"},"
             "{\"op\":\"button\",\"id\":\"anchor\",\"parent\":\"root\",\"label\":\"anchor\"}]");
    const NtFrame *frame;
    CHECK(nt_scene_render(scene,size,&frame) == NT_RESULT_OK);
    NtTree *tree = nt_scene_tree(scene);
    NtNodeId anchor, mine, other;
    NtNodeGeometry g;
    CHECK(nt_tree_hit(tree,(NtCellPoint){1,0},&anchor) == NT_RESULT_OK && anchor.tree);
    CHECK(nt_tree_geometry(tree,anchor,&g) == NT_RESULT_OK);
    /* Two buttons the host mounts itself, next to the element. */
    CHECK(nt_button_mount(tree,g.parent,(NtMountOptions){.enabled=true,.focusable=true,.hit_testable=true},(NtByteView){"Mine",4},NULL,&mine) == NT_RESULT_OK);
    CHECK(nt_button_mount(tree,g.parent,(NtMountOptions){.enabled=true,.focusable=true,.hit_testable=true},(NtByteView){"Other",5},NULL,&other) == NT_RESULT_OK);
    CHECK(nt_scene_name_node(scene,mine,"mine") == NT_RESULT_OK);
    CHECK(nt_scene_name_node(scene,other,"mine") != NT_RESULT_OK);
    CHECK(press(scene,(NtCellPoint){1,1},true) == NT_RESULT_OK && press(scene,(NtCellPoint){1,1},false) == NT_RESULT_OK);
    CHECK(press(scene,(NtCellPoint){1,2},true) == NT_RESULT_OK && press(scene,(NtCellPoint){1,2},false) == NT_RESULT_OK);
    char *info = text_of(scene,0);
    CHECK(strstr(info,"\"event\":\"/host/mine/activated\""));
    CHECK(strstr(info,"\"event\":\"/host/node/activated\""));
    char expect[96];
    snprintf(expect,sizeof expect,"\"payload\":{\"slot\":%u,\"generation\":%u}",(unsigned)other.slot,(unsigned)other.generation);
    CHECK(strstr(info,expect));
    free(info);
    nt_scene_destroy(scene);
}

/* ---- callback instances with parameters ---- */

static int instances_live, instances_made;
typedef struct Tint { NtRgba color; } Tint;
static NtResult make_tint(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t token, void **instance)
{
    (void)user; (void)element;
    Tint *t = calloc(1,sizeof *t);
    t->color = (NtRgba){0,0,0,255};
    if (params) {
        const uint32_t red = nt_json_field(params,token,"red");
        if (red == NT_JSON_NONE || nt_json_token(params,red)->type != NT_JSON_NUMBER) { free(t); return NT_RESULT_INVALID_ARGUMENT; }
        t->color.red = (uint8_t)nt_json_token(params,red)->number;
    }
    instances_live++;
    instances_made++;
    *instance = t;
    return NT_RESULT_OK;
}
static void release_tint(void *user, void *instance) { (void)user; free(instance); instances_live--; }
static NtResult tint_glyph(void *user, NtPaintCell *cell, bool *keep)
{
    (void)keep;
    cell->style.foreground = ((Tint *)user)->color;
    return NT_RESULT_OK;
}

static void instances(void)
{
    NtScene *scene = fresh(NULL);
    const NtSceneCallback tint = {.name = "tint", .kind = NT_SCENE_CALLBACK_PAINT_HOOK, .paint = {.glyph = tint_glyph},
                                  .make = make_tint, .release = release_tint, .help = "Foreground from params.red."};
    CHECK(nt_scene_register_callback(scene,&tint) == NT_RESULT_OK);
    ok(scene,"{\"op\":\"label\",\"id\":\"l\",\"text\":\"x\",\"foreground\":\"#ffffff\",\"paintHook\":{\"callback\":\"tint\",\"params\":{\"red\":200}}}");
    const NtFrame *frame;
    NtCellView cell;
    CHECK(nt_scene_render(scene,size,&frame) == NT_RESULT_OK && nt_frame_cell(frame,(NtCellPoint){0,0},&cell) == NT_RESULT_OK);
    CHECK(cell.style.foreground.red == 200 && instances_live == 1);
    ok(scene,"{\"op\":\"label\",\"id\":\"l\",\"paintHook\":{\"callback\":\"tint\",\"params\":{\"red\":90}}}");
    CHECK(nt_scene_render(scene,size,&frame) == NT_RESULT_OK && nt_frame_cell(frame,(NtCellPoint){0,0},&cell) == NT_RESULT_OK);
    CHECK(cell.style.foreground.red == 90 && instances_live == 1 && instances_made == 2);
    bad(scene,"{\"op\":\"label\",\"id\":\"l\",\"paintHook\":{\"callback\":\"tint\",\"params\":{\"blue\":1}}}","parameters");
    CHECK(instances_live == 1);
    CHECK(nt_scene_render(scene,size,&frame) == NT_RESULT_OK && nt_frame_cell(frame,(NtCellPoint){0,0},&cell) == NT_RESULT_OK);
    CHECK(cell.style.foreground.red == 90);
    ok(scene,"{\"op\":\"remove\",\"id\":\"l\"}");
    CHECK(instances_live == 0);
    nt_scene_destroy(scene);
}

/* ---- focus inside a transaction ---- */

static void focus_rollback(void)
{
    NtScene *scene = fresh(NULL);
    ok(scene,"[{\"op\":\"box\",\"id\":\"root\",\"kind\":\"column\"},"
             "{\"op\":\"button\",\"id\":\"a\",\"parent\":\"root\",\"label\":\"A\",\"focusable\":true},"
             "{\"op\":\"button\",\"id\":\"b\",\"parent\":\"root\",\"label\":\"B\",\"focusable\":true},"
             "{\"op\":\"focus\",\"id\":\"a\"}]");
    char *frame = frame_of(scene), *snapshot = text_of(scene,1);
    /* A focus request in a failing transaction is dropped with it. */
    bad(scene,"[{\"op\":\"focus\",\"id\":\"b\"},{\"op\":\"set\",\"path\":\"/missing\",\"value\":1}]",NULL);
    char *after = text_of(scene,1), *frame_after = frame_of(scene);
    CHECK(!strcmp(snapshot,after));
    CHECK(!strcmp(frame,frame_after));
    free(after); free(frame_after);
    /* A committed one moves focus at the next render. */
    ok(scene,"{\"op\":\"focus\",\"id\":\"b\"}");
    free(frame_of(scene));
    after = text_of(scene,1);
    CHECK(strstr(after,"\"focus\":\"b\""));
    free(after); free(frame); free(snapshot);
    nt_scene_destroy(scene);
}

/* A translating op: "tally" adds n to the label "t-<id>", reading what
 * earlier commands authored on it, and lists every label it sees. */
static const NtSceneField tally_fields[] = {
    {.name = "id", .type = NT_SCENE_INTEGER, .flags = NT_SCENE_REQUIRED},
    {.name = "n", .type = NT_SCENE_INTEGER},
};
static char tally_seen[256];
static NtResult tally(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    char id[32], command[160], text[32] = "0";
    snprintf(id, sizeof id, "t-%lld", (long long)nt_scene_integer(nt_scene_get(a, "id")));
    const NtJson *json;
    const char *op = NULL;
    if (nt_scene_context_authored(c, id, &json, &op) == NT_RESULT_OK) {
        CHECK(!strcmp(op, "label"));
        const uint32_t at = nt_json_field(json, 0, "text");
        CHECK(at != NT_JSON_NONE && !nt_json_string(json, at, text, sizeof text, NULL));
    }
    snprintf(command, sizeof command, "{\"op\":\"label\",\"id\":\"%s\",\"parent\":\"root\",\"foreground\":\"#ffffff\",\"text\":\"%lld\"}", id,
             atoll(text) + (long long)nt_scene_integer(nt_scene_get(a, "n")));
    NtResult r = nt_scene_context_command(c, (NtByteView){command, strlen(command)});
    tally_seen[0] = 0;
    for (size_t i = 0; i < nt_scene_context_element_count(c); i++) {
        const char *kind = NULL, *element = nt_scene_context_element_at(c, i, &kind);
        CHECK(element && kind);
        if (!strcmp(kind, "label")) { strcat(tally_seen, element); strcat(tally_seen, " "); }
    }
    CHECK(!nt_scene_context_element_at(c, nt_scene_context_element_count(c), NULL));
    return r;
}

static void authored(void)
{
    NtScene *scene = fresh(NULL);
    CHECK(!nt_scene_register(scene, &(NtSceneOp){.name = "tally", .help = "Add to a label.", .kind = NT_SCENE_OP_COMMAND,
                                                 .fields = tally_fields, .field_count = 2, .apply = tally}));
    ok(scene, "{\"op\":\"box\",\"id\":\"root\",\"kind\":\"column\"}");
    ok(scene, "{\"op\":\"tally\",\"id\":1,\"n\":3}");
    ok(scene, "[{\"op\":\"tally\",\"id\":1,\"n\":4},{\"op\":\"tally\",\"id\":2,\"n\":5}]");
    CHECK(!strcmp(tally_seen, "t-1 t-2 "));
    CHECK(frame_has(scene, "7") && frame_has(scene, "5"));
    char *before = text_of(scene, 1);
    /* Reads within a failing transaction see the trial; the commit never happens. */
    bad(scene, "[{\"op\":\"tally\",\"id\":1,\"n\":10},{\"op\":\"set\",\"path\":\"/missing\",\"value\":1}]", NULL);
    char *after = text_of(scene, 1);
    CHECK(!strcmp(before, after));
    ok(scene, "{\"op\":\"tally\",\"id\":1,\"n\":1}");
    CHECK(frame_has(scene, "8"));
    free(before); free(after);
    nt_scene_destroy(scene);
}

int main(void)
{
    authored();
    setters();
    tuples();
    resources();
    reset();
    chunks();
    pointer_states();
    editor_snapshot();
    editing_keys();
    host_intents();
    instances();
    focus_rollback();
    puts("scene_layer: ok");
    return 0;
}
