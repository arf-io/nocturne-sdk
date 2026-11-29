#include <nocturne/notification.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"status_area consumer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)
#define TEXT(s) ((NtByteView){(s),sizeof(s)-1})

static const NtMountOptions display = {.enabled=true,.focusable=false,.hit_testable=false};
static const NtMountOptions interactive = {.enabled=true,.focusable=true,.hit_testable=true};
static const NtRgba ground = {17,16,24,255}, ink = {113,194,188,255};

typedef struct Fixture { NtTree *tree; NtNodeId area; NtTimeUs now; } Fixture;

static void publish(Fixture *f)
{
    CHECK(nt_tree_tick(f->tree,f->now,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(f->tree,(NtCellSize){40,12}) == NT_RESULT_OK);
}

/* An area of 30 x 5 at (2, 3). */
static Fixture fixture(const NtStatusAreaOptions *options)
{
    Fixture f = {0};
    NtNodeId root, slot;
    const NtPanelOptions screen = {.fill = ground};
    CHECK(nt_tree_create(NULL,&f.tree) == NT_RESULT_OK);
    CHECK(nt_panel_mount(f.tree,(NtNodeId){0},display,&screen,&root) == NT_RESULT_OK);
    const NtBoxLayout place = {.kind=NT_BOX_LAYOUT_STACK,.padding={.left=2,.top=3,.right=0,.bottom=0},.gap=0,.horizontal=NT_BOX_START,.vertical=NT_BOX_START,
                               .fallback={.columns={.min=30,.max=30,.bounded=true},.rows={.min=5,.max=5,.bounded=true},.grow_columns=false,.grow_rows=false},.items=NULL,.item_count=0};
    CHECK(nt_box_layout_mount(f.tree,root,display,&place,&slot) == NT_RESULT_OK);
    CHECK(nt_status_area_mount(f.tree,slot,interactive,options,&f.area) == NT_RESULT_OK);
    publish(&f);
    return f;
}

static NtCellView cell(const Fixture *f, int32_t x, int32_t y)
{
    NtCellView view;
    CHECK(nt_frame_cell(nt_tree_frame(f->tree),(NtCellPoint){x,y},&view) == NT_RESULT_OK);
    return view;
}

static bool glyph_is(NtCellView v, const char *s) { return v.glyph.count == strlen(s) && !memcmp(v.glyph.data,s,v.glyph.count); }
static uint8_t mix(uint8_t a, uint8_t b, double t) { return (uint8_t)floor(a + (b - a) * t + .5); }

static NtStatusMessage text(const char *s, NtStatusMode mode, NtTimeUs duration)
{
    return (NtStatusMessage){.text = {s,strlen(s)}, .mode = mode, .duration_us = duration};
}

static NtStatusRecord record(const Fixture *f, uint64_t id)
{
    NtStatusRecord r;
    CHECK(nt_status_record(f->tree,f->area,id,&r) == NT_RESULT_OK);
    return r;
}

/* A queue shows one message at a time, highest priority first among the
 * ready ones, waits the gap after each, and starts dwell when shown. */
static void queue(void)
{
    NtStatusAreaOptions o = {.layout = NT_STATUS_QUEUE, .gap_us = 300000, .text = {.color=ink,.alpha=1}};
    Fixture f = fixture(&o);
    uint64_t a, b, c;
    CHECK(nt_status_post(f.tree,f.area,&(NtStatusMessage){.text = TEXT("a"), .duration_us = 400000},&a) == NT_RESULT_OK);
    CHECK(nt_status_post(f.tree,f.area,&(NtStatusMessage){.text = TEXT("b"), .duration_us = 100000},&b) == NT_RESULT_OK);
    CHECK(nt_status_post(f.tree,f.area,&(NtStatusMessage){.text = TEXT("c"), .priority = 9, .dwell_per_cluster_us = 10,
                                                          .min_duration_us = 200000, .max_duration_us = 900000},&c) == NT_RESULT_OK);
    CHECK(record(&f,a).state == NT_STATUS_SHOWN && record(&f,c).duration_us == 200000);
    f.now = 750000;
    publish(&f);
    CHECK(record(&f,a).state == NT_STATUS_EXPIRED);
    CHECK(record(&f,c).state == NT_STATUS_SHOWN && record(&f,c).shown_at == 700000);
    CHECK(record(&f,b).state == NT_STATUS_QUEUED);
    CHECK(glyph_is(cell(&f,2,3),"c"));
    /* Count coalescing keeps one record. */
    NtStatusMessage repeat = text("again",NT_STATUS_STATIC,0);
    repeat.key = TEXT("k");
    repeat.coalesce = NT_STATUS_COALESCE_COUNT;
    uint64_t r1, r2;
    CHECK(nt_status_post(f.tree,f.area,&repeat,&r1) == NT_RESULT_OK);
    CHECK(nt_status_post(f.tree,f.area,&repeat,&r2) == NT_RESULT_OK);
    CHECK(r1 == r2 && record(&f,r1).occurrences == 2);
    /* An unacknowledged important message cannot be replaced. */
    NtStatusMessage important = text("keep",NT_STATUS_STATIC,0);
    important.id = 77;
    important.important = true;
    CHECK(nt_status_post(f.tree,f.area,&important,NULL) == NT_RESULT_OK);
    CHECK(nt_status_post(f.tree,f.area,&important,NULL) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_status_acknowledge(f.tree,f.area,77) == NT_RESULT_OK);
    CHECK(nt_status_post(f.tree,f.area,&important,NULL) == NT_RESULT_OK);
    nt_tree_destroy(f.tree);
}

/* Mixed fill and frame; a marquee scrolls by speed; a fade eases in. */
static void motion(void)
{
    NtStatusAreaOptions o = {.fill = {.color={18,32,40,255},.alpha=.5}, .framed = true, .border = nt_border_glyphs(NT_BORDER_DOUBLE),
                             .border_ink = {.color=ink,.alpha=.7}, .speed_x = 10, .fade_us = 400000, .text = {.color=ink,.alpha=1}};
    Fixture f = fixture(&o);
    const char *wide = "0123456789abcdefghijklmnopqrstuvwxyz";
    CHECK(nt_status_post(f.tree,f.area,&(NtStatusMessage){.text = {wide,strlen(wide)}, .mode = NT_STATUS_HORIZONTAL},
                         NULL) == NT_RESULT_OK);
    CHECK(nt_status_post(f.tree,f.area,&(NtStatusMessage){.text = TEXT("fade"), .mode = NT_STATUS_FADE},NULL) == NT_RESULT_OK);
    publish(&f);
    CHECK(cell(&f,3,6).glyph.count == 0);  /* The fade starts transparent. */
    f.now = 500000;
    publish(&f);
    /* Frame at (2,3), text inside it at (3,4). 0.5 s at 10 cells per
     * second scrolls five clusters. */
    CHECK(glyph_is(cell(&f,2,3),"\xe2\x95\x94"));
    const NtRgba bg = {mix(17,18,.5),mix(16,32,.5),mix(24,40,.5),255};
    const NtCellView frame = cell(&f,2,3);
    CHECK(frame.style.background.red == bg.red && frame.style.background.green == bg.green);
    CHECK(frame.style.foreground.red == mix(bg.red,ink.red,.7));
    CHECK(glyph_is(cell(&f,3,4),"5"));
    /* The marquee still counts its wrapped rows (36 clusters in 28 columns). */
    const NtCellView faded = cell(&f,3,6);
    CHECK(glyph_is(faded,"f") && faded.style.foreground.red == ink.red);
    nt_tree_destroy(f.tree);
}

static void actions(void)
{
    NtStatusAreaOptions o = {.text = {.color=ink,.alpha=1}, .action = {.fill={.color={39,67,61,255},.alpha=.78},.border={.color=ink,.alpha=.9},.label={.color=ink,.alpha=1}},
                             .action_used = {.fill={.color={23,38,43,255},.alpha=.78},.border={.color=ink,.alpha=.4},.label={.color=ink,.alpha=.45}},
                             .action_border = nt_border_glyphs(NT_BORDER_ROUNDED)};
    Fixture f = fixture(&o);
    static const NtStatusAction buttons[] = {{.id=4,.label={"Go",2},.value=2.5,.dismiss=false},{.id=5,.label={"Stop",4},.value=-1,.dismiss=true}};
    NtStatusMessage m = text("Pick one",NT_STATUS_POP,0);
    m.actions = buttons;
    m.action_count = 2;
    uint64_t id;
    CHECK(nt_status_post(f.tree,f.area,&m,&id) == NT_RESULT_OK);
    publish(&f);
    /* Text on row 3, buttons below: "Go" is 6 x 3 at (2, 4), "Stop" 8 x 3 at (9, 4). */
    CHECK(glyph_is(cell(&f,2,4),"\xe2\x95\xad") && glyph_is(cell(&f,3,5),"G") && glyph_is(cell(&f,10,5),"S"));
    const NtEvent down = {.kind = NT_EVENT_POINTER_DOWN, .data.pointer = {.id = 1, .position = {3,5},
                          .button = NT_BUTTON_PRIMARY, .pressed = NT_BUTTON_PRIMARY, .has_position = true}};
    NtDispatchResult out;
    CHECK(nt_tree_dispatch(f.tree,&down,(NtByteView){0},NULL,&out) == NT_RESULT_OK && out.consumed);
    NtEventIntentView intent;
    NtStatusEvent event;
    CHECK(nt_tree_peek_event_intent(f.tree,&intent) && nt_status_event_decode(intent,&event) == NT_RESULT_OK);
    CHECK(event.message == id && event.action == 4 && event.value == 2.5);
    nt_tree_pop_intent(f.tree);
    publish(&f);
    CHECK(cell(&f,3,5).style.foreground.red == mix(cell(&f,3,5).style.background.red,ink.red,.45));
    nt_tree_destroy(f.tree);
}

/* A wait sequence longer than a glyph pattern, mixed over the cell. */
static void wait_sequence(void)
{
    NtTree *tree;
    NtNodeId root, node;
    const NtPanelOptions screen = {.fill = ground};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_panel_mount(tree,(NtNodeId){0},display,&screen,&root) == NT_RESULT_OK);
    char frames[] = "0123456789ABCDEF";
    const NtWaitOptions o = {.phase_us = 70000, .sequence = {frames,16}, .ink = ink, .ink_alpha = .5};
    CHECK(nt_wait_mount(tree,root,display,o,&node) == NT_RESULT_OK);
    frames[0] = 'X';                    /* The sequence is copied. */
    CHECK(nt_tree_tick(tree,70000 * 13 + 1,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){1,1}) == NT_RESULT_OK);
    NtCellView v;
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){0,0},&v) == NT_RESULT_OK);
    CHECK(glyph_is(v,"D") && v.style.foreground.green == mix(16,ink.green,.5));
    CHECK(nt_tree_tick(tree,70000 * 16,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){1,1}) == NT_RESULT_OK);
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){0,0},&v) == NT_RESULT_OK && glyph_is(v,"0"));
    const NtWaitOptions wide = {.sequence = TEXT("a\xe7\x95\x8c")};
    CHECK(nt_wait_set(tree,node,wide) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
}

int main(void)
{
    queue();
    motion();
    actions();
    wait_sequence();
    puts("status_area consumer: ok");
    return 0;
}
