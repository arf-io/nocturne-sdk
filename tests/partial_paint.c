/* A stock component whose options change is painted alone.
 *
 * One change is one node painted, and no cell outside that node's clip. What the tree cannot follow is painted with
 * it, as it was before a setter named its node: a component of the application's, or a callback of the application's
 * in a stock one, may draw from the value the program has just set. After each step the frame is compared, field by
 * field of every cell, with the frame of a new tree in the same state, painted from nothing. */
#include "../src/component_internal.h"
#include "../src/frame_internal.h"
#include "bench/counting_allocator.h"
#include <nocturne/controls.h>
#include <nocturne/paint.h>
#include <nocturne/property.h>
#include <nocturne/scene.h>
#include <nocturne/shade.h>
#include <nocturne/widgets.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #condition); exit(EXIT_FAILURE); \
} } while (0)
#define OK(expr) CHECK((expr) == NT_RESULT_OK)

static const NtMountOptions still = {.enabled = true}, live = {.enabled = true, .focusable = true, .hit_testable = true};
static const NtRgba ink = {220, 225, 230, 255}, dim = {50, 65, 80, 255};

typedef enum Focus { NOWHERE, ON_SCROLL, ON_BUTTON, ON_ITEM, ON_BOX, ON_LIST } Focus;

/* Everything the nodes paint from. The gauge is the application's own component: it writes the bar's value as a
 * letter, and nothing tells the tree that it does. */
typedef struct Screen {
    CountingHeap heap;
    NtTree *tree;
    NtCellSize size;
    NtNodeId panel, column, title, bar, scroll, button, item, box, list, gauge, veil;
    NtProgressOptions bar_options;
    NtScrollBarOptions scroll_options;
    NtRgba title_ink;
    bool with_gauge;            /* Mount the gauge. */
    bool with_scroll;           /* Mount the scroll bar. */
    bool with_veil;             /* Mount a label over the bar's row. */
    bool shaded;                /* The panel has a shade of the application's. */
    bool hooked;                /* The title has a paint hook of the application's. */
    NtControlStyle press_style;
    bool selected, checked;     /* The item's and the checkbox's. */
    NtChoiceKind kind;
    size_t row;                 /* The selected one. */
    bool pressed;               /* A pointer holds the button down. */
    Focus focus;
} Screen;

static NtResult gauge_measure(const void *state, NtMeasureContext *context, NtConstraints limits, NtCellSize *out)
{
    (void)state;
    (void)context;
    (void)limits;
    *out = (NtCellSize){1, 1};
    return NT_RESULT_OK;
}

static NtResult gauge_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state;
    (void)context;
    (void)assigned;
    return NT_RESULT_OK;
}

static NtResult gauge_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    const Screen *screen = state;
    (void)assigned;
    const char letter = (char)('a' + screen->bar_options.value % 26);
    return nt_paint_glyph(paint, (NtCellPoint){0, 0}, (NtByteView){&letter, 1}, 1, (NtCellStyle){.foreground = ink});
}

/* A panel's background that follows the bar's value too. */
static NtResult tint(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    const Screen *screen = context;
    (void)sample;
    (void)keep;
    out->style.background = (NtRgba){(uint8_t)(screen->bar_options.value * 20), 40, 60, 255};
    return NT_RESULT_OK;
}

static NtResult mark(void *context, NtPaintContext *paint, NtCellSize assigned)
{
    return gauge_paint(context, paint, assigned);
}

static const NtComponentOps gauge_ops = {.measure = gauge_measure, .layout = gauge_layout, .paint = gauge_paint};

static NtLabelOptions title(const Screen *screen, const char *text)
{
    return (NtLabelOptions){.text = {text, strlen(text)},
                            .style = {.width = {NT_WIDTH_ONE, NT_WIDTH_TWO}, .tab_stop = 4,
                                      .color = {.foreground = screen->title_ink}}};
}

static NtResult key(Screen *screen, uint32_t code)
{
    const NtEvent event = {.kind = NT_EVENT_KEY, .data.key = {.key = code, .state = NT_KEY_PRESS}};
    NtDispatchResult dispatched;
    const NtResult result = nt_tree_dispatch(screen->tree, &event, (NtByteView){0}, NULL, &dispatched);
    nt_tree_pop_intent(screen->tree);
    return result;
}

static NtResult pointer(Screen *screen, NtEventKind kind, NtNodeId over, int32_t x)
{
    NtNodeGeometry at;
    OK(nt_tree_geometry(screen->tree, over, &at));
    const NtEvent event = {.kind = kind, .data.pointer = {
        .id = 1, .position = {at.bounds.origin.x + x, at.bounds.origin.y}, .has_position = true,
        .button = kind == NT_EVENT_POINTER_MOVE ? 0 : NT_BUTTON_PRIMARY, .pressed = kind == NT_EVENT_POINTER_UP ? 0 : NT_BUTTON_PRIMARY}};
    NtDispatchResult dispatched;
    const NtResult result = nt_tree_dispatch(screen->tree, &event, (NtByteView){0}, NULL, &dispatched);
    nt_tree_pop_intent(screen->tree);
    return result;
}

static NtNodeId focused(const Screen *screen)
{
    const NtNodeId at[] = {{0}, screen->scroll, screen->button, screen->item, screen->box, screen->list};
    return at[screen->focus];
}

static void move_focus(Screen *screen, Focus focus)
{
    screen->focus = focus;
    OK(nt_tree_set_focus(screen->tree, focused(screen)));
}

static void mount(Screen *screen)
{
    const NtPanelOptions panel = {.fill = {20, 28, 36, 255}, .framed = true, .border = {.foreground = dim},
                                  .background = {screen->shaded ? tint : NULL, screen}};
    const NtBoxLayout column = {.kind = NT_BOX_LAYOUT_COLUMN, .fallback = {.grow_columns = true}};
    const NtLabelOptions name = title(screen, "Transfer"), veil = title(screen, "over");
    const NtAllocator allocator = counting_allocator(&screen->heap);
    OK(nt_tree_create(&allocator, &screen->tree));
    NtTree *tree = screen->tree;
    OK(nt_panel_mount(tree, (NtNodeId){0}, still, &panel, &screen->panel));
    OK(nt_box_layout_mount(tree, screen->panel, still, &column, &screen->column));
    OK(nt_label_mount(tree, screen->column, still, &name, &screen->title));
    if (screen->with_veil) {
        /* The bar and a label share one place. */
        const NtBoxLayout stack = {.kind = NT_BOX_LAYOUT_STACK};
        NtNodeId both;
        OK(nt_box_layout_mount(tree, screen->column, still, &stack, &both));
        OK(nt_progress_mount(tree, both, still, screen->bar_options, &screen->bar));
        OK(nt_label_mount(tree, both, still, &veil, &screen->veil));
    } else OK(nt_progress_mount(tree, screen->column, still, screen->bar_options, &screen->bar));
    if (screen->with_scroll) OK(nt_scrollbar_mount(tree, screen->column, live, screen->scroll_options, &screen->scroll));
    const NtBoxLayout row = {.kind = NT_BOX_LAYOUT_ROW, .gap = 1};
    NtNodeId presses;
    OK(nt_box_layout_mount(tree, screen->column, still, &row, &presses));
    OK(nt_button_mount(tree, presses, live, (NtByteView){"Go", 2}, &screen->press_style, &screen->button));
    OK(nt_item_mount(tree, presses, live, (NtByteView){"it", 2}, &screen->press_style, screen->selected, &screen->item));
    OK(nt_checkbox_mount(tree, presses, live, (NtByteView){"on", 2}, &screen->press_style, screen->checked, &screen->box));
    const NtChoiceEntry rows[] = {{.label = {"one", 3}}, {.label = {"two", 3}}, {.label = {"off", 3}, .disabled = true}, {.label = {"four", 4}}};
    const NtChoiceOptions list = {.kind = screen->kind, .entries = rows, .count = 4, .selected = screen->row,
                                  .visible_rows = 3, .style = &screen->press_style};
    OK(nt_choice_mount(tree, screen->column, live, &list, &screen->list));
    if (screen->with_gauge) OK(nt_tree_mount(tree, screen->column, &gauge_ops, screen, still, &screen->gauge));
    if (screen->hooked) {
        const NtPaintHook hook = {.after = mark, .user = screen};
        OK(nt_tree_set_paint_hook(tree, screen->title, &hook));
    }
    OK(nt_tree_tick(tree, 0, NT_MOTION_FULL));
    OK(nt_tree_publish(tree, screen->size));
    if (screen->pressed) OK(pointer(screen, NT_EVENT_POINTER_DOWN, screen->button, 0));
    if (screen->focus) move_focus(screen, screen->focus);
    if (screen->pressed || screen->focus) OK(nt_tree_publish(tree, screen->size));
}

static const Screen first = {
    .size = {24, 14}, .with_scroll = true,
    .bar_options = {.value = 3, .maximum = 10, .filled = {.foreground = {80, 170, 200, 255}}, .remaining = {.foreground = {50, 65, 80, 255}}},
    .scroll_options = {.content = 60, .viewport = 20, .offset = 12, .thumb = {.foreground = {220, 225, 230, 255}}, .track = {.foreground = {50, 65, 80, 255}}},
    .title_ink = {220, 225, 230, 255},
    .press_style = {.normal = {.foreground = {220, 225, 230, 255}, .background = {30, 40, 50, 255}}, .engaged = {.foreground = {20, 20, 20, 255}, .background = {80, 170, 200, 255}},
                    .focused = {.foreground = {20, 20, 20, 255}, .background = {240, 220, 140, 255}}, .width = {NT_WIDTH_ONE, NT_WIDTH_TWO}}
};

static void same_cells(const NtFrame *a, const NtFrame *b, int line)
{
    CHECK(a->size.columns == b->size.columns && a->size.rows == b->size.rows);
    for (size_t i = 0; i < (size_t)a->size.columns * a->size.rows; ++i) {
        const FrameCell *p = &a->cells[i], *q = &b->cells[i];
        const NtByteView g = nt_frame_glyph_view(p), h = nt_frame_glyph_view(q);
        if (g.count != h.count || (g.count && memcmp(g.data, h.data, g.count)) ||
            memcmp(&p->foreground, &q->foreground, sizeof p->foreground) || p->glyph_owner != q->glyph_owner ||
            memcmp(&p->background.color, &q->background.color, sizeof p->background.color) ||
            p->background.owner != q->background.owner || p->columns != q->columns ||
            p->continuation != q->continuation || p->attached_background != q->attached_background) {
            fprintf(stderr, "line %d: cell %zu,%zu is stale\n", line, i % a->size.columns, i / a->size.columns);
            exit(EXIT_FAILURE);
        }
    }
}

/* Publish: `painted` nodes alone, or every node for `reason`; and the frame is what a new tree shows. */
#define publish(screen, reason, painted) publish_at(screen, reason, painted, __LINE__)
static void publish_at(Screen *screen, NtDamageReason reason, uint64_t painted, int line)
{
    const uint64_t before = screen->tree->render.nodes_painted;
    OK(nt_tree_publish(screen->tree, screen->size));
    const NtTreeDamage *damage = nt_tree_damage_record(screen->tree);
    const uint64_t nodes = screen->tree->render.nodes_painted - before;
    if (damage->reason != reason || (reason == NT_DAMAGE_NONE && nodes != painted)) {
        fprintf(stderr, "line %d: reason %d, not %d; %u nodes painted, not %u\n", line, (int)damage->reason, (int)reason,
                (unsigned)nodes, (unsigned)painted);
        exit(EXIT_FAILURE);
    }
    Screen *fresh = malloc(sizeof *fresh);
    CHECK(fresh);
    *fresh = *screen;
    fresh->heap = (CountingHeap){0};
    mount(fresh);
    same_cells(nt_tree_frame(screen->tree), nt_tree_frame(fresh->tree), line);
    nt_tree_destroy(fresh->tree);
    free(fresh);
}

/* The last publish changed cells in this node's clip only. */
static void only(const Screen *screen, NtNodeId node)
{
    const NtTreeDamage *damage = nt_tree_damage_record(screen->tree);
    const NtCellRect clip = nt_render_clip(nt_tree_placement(screen->tree, node), screen->size);
    CHECK(damage->count == 1 && clip.size.columns && clip.size.rows);
    CHECK(!memcmp(&damage->rects[0], &clip, sizeof clip));
}

static void set_bar(Screen *screen) { OK(nt_progress_set(screen->tree, screen->bar, screen->bar_options)); }

static void a_progress_bar_is_painted_alone(void)
{
    Screen screen = first;
    mount(&screen);
    NtProgressOptions *bar = &screen.bar_options;
    /* Up, to the end, back to nothing: what the longer bar drew is gone. */
    const uint32_t values[] = {4, 10, 0, 7};
    for (size_t i = 0; i < sizeof values / sizeof *values; ++i) {
        bar->value = values[i];
        set_bar(&screen);
        publish(&screen, NT_DAMAGE_NONE, 1);
        only(&screen, screen.bar);
    }
    bar->reversed = true;
    set_bar(&screen);
    publish(&screen, NT_DAMAGE_NONE, 1);
    bar->ascii = true;
    bar->maximum = 9;
    set_bar(&screen);
    publish(&screen, NT_DAMAGE_NONE, 1);
    /* Opaque backgrounds of its own. */
    bar->filled.background = (NtRgba){10, 60, 80, 255};
    bar->remaining.background = (NtRgba){5, 10, 15, 255};
    set_bar(&screen);
    publish(&screen, NT_DAMAGE_NONE, 1);
    bar->value = 2;
    set_bar(&screen);
    publish(&screen, NT_DAMAGE_NONE, 1);
    /* By its property. */
    bar->value = 8;
    OK(nt_tree_property_set(screen.tree, (NtPropertyRef){screen.bar, NT_PROPERTY_VALUE}, (NtValue){.kind = NT_VALUE_U64, .as.u64 = 8}));
    publish(&screen, NT_DAMAGE_NONE, 1);
    only(&screen, screen.bar);
    nt_tree_destroy(screen.tree);
}

/* Where the component itself moved: what it says is what a new tree is given. */
static void read_scroll(Screen *screen, uint32_t offset)
{
    const uint32_t before = screen->scroll_options.offset;
    OK(nt_scrollbar_get(screen->tree, screen->scroll, &screen->scroll_options));
    CHECK(screen->scroll_options.offset == offset && offset != before);
}

static void a_scroll_bar_is_painted_alone(void)
{
    Screen screen = first;
    mount(&screen);
    NtScrollBarOptions *scroll = &screen.scroll_options;
    /* Down, to the end, back up: the thumb leaves track behind it. */
    const uint32_t offsets[] = {20, 40, 0, 31};
    for (size_t i = 0; i < sizeof offsets / sizeof *offsets; ++i) {
        scroll->offset = offsets[i];
        OK(nt_scrollbar_set(screen.tree, screen.scroll, *scroll));
        publish(&screen, NT_DAMAGE_NONE, 1);
        only(&screen, screen.scroll);
    }
    scroll->offset = 5;
    OK(nt_tree_property_set(screen.tree, (NtPropertyRef){screen.scroll, NT_PROPERTY_OFFSET}, (NtValue){.kind = NT_VALUE_U64, .as.u64 = 5}));
    publish(&screen, NT_DAMAGE_NONE, 1);
    only(&screen, screen.scroll);

    /* The focus, a key, a drag and the focus gone: what the component answers to an event names its node too. */
    move_focus(&screen, ON_SCROLL);
    publish(&screen, NT_DAMAGE_NONE, 1);
    only(&screen, screen.scroll);
    OK(key(&screen, NT_KEY_RIGHT));
    read_scroll(&screen, 6);
    publish(&screen, NT_DAMAGE_NONE, 1);
    OK(pointer(&screen, NT_EVENT_POINTER_DOWN, screen.scroll, 0));
    read_scroll(&screen, 0);
    publish(&screen, NT_DAMAGE_NONE, 1);
    OK(pointer(&screen, NT_EVENT_POINTER_MOVE, screen.scroll, 21));
    read_scroll(&screen, 40);
    publish(&screen, NT_DAMAGE_NONE, 1);
    only(&screen, screen.scroll);
    OK(pointer(&screen, NT_EVENT_POINTER_UP, screen.scroll, 21));
    move_focus(&screen, NOWHERE);
    publish(&screen, NT_DAMAGE_NONE, 1);

    /* Both bars at once are two nodes. */
    screen.bar_options.value = 9;
    set_bar(&screen);
    scroll->offset = 3;
    OK(nt_scrollbar_set(screen.tree, screen.scroll, *scroll));
    publish(&screen, NT_DAMAGE_NONE, 2);
    nt_tree_destroy(screen.tree);

    /* What the application draws from the focus or the offset follows an event too. */
    screen = first;
    screen.with_gauge = true;
    mount(&screen);
    move_focus(&screen, ON_SCROLL);
    screen.bar_options.value = 5;       /* As a program might, in answer to the same key. */
    OK(nt_progress_set(screen.tree, screen.bar, screen.bar_options));
    publish(&screen, NT_DAMAGE_NONE, 3);
    nt_tree_destroy(screen.tree);

    /* No row left for it inside the panel: no cell changes. */
    screen = first;
    screen.size.rows = 2;
    mount(&screen);
    screen.scroll_options.offset = 0;
    OK(nt_scrollbar_set(screen.tree, screen.scroll, screen.scroll_options));
    publish(&screen, NT_DAMAGE_NONE, 0);
    CHECK(!nt_tree_damage_record(screen.tree)->count);
    nt_tree_destroy(screen.tree);
}

static void a_press_is_painted_alone(void)
{
    Screen screen = first;
    mount(&screen);
    /* By the program. */
    screen.selected = true;
    OK(nt_item_set(screen.tree, screen.item, true));
    publish(&screen, NT_DAMAGE_NONE, 1);
    only(&screen, screen.item);
    OK(nt_item_set(screen.tree, screen.item, true));
    CHECK(nt_tree_pending(screen.tree) == NT_INVALIDATE_NONE);
    screen.checked = true;
    OK(nt_checkbox_set(screen.tree, screen.box, true));
    publish(&screen, NT_DAMAGE_NONE, 1);
    only(&screen, screen.box);
    screen.selected = false;
    OK(nt_tree_property_set(screen.tree, (NtPropertyRef){screen.item, NT_PROPERTY_SELECTED}, (NtValue){.kind = NT_VALUE_BOOL}));
    publish(&screen, NT_DAMAGE_NONE, 1);

    /* The focus goes from one to the next: the one it left and the one it reached. */
    move_focus(&screen, ON_BUTTON);
    publish(&screen, NT_DAMAGE_NONE, 1);
    only(&screen, screen.button);
    move_focus(&screen, ON_ITEM);
    publish(&screen, NT_DAMAGE_NONE, 2);
    OK(key(&screen, ' '));
    screen.selected = true;
    publish(&screen, NT_DAMAGE_NONE, 1);
    move_focus(&screen, NOWHERE);
    publish(&screen, NT_DAMAGE_NONE, 1);

    /* Down, off it, on it again and up. A press takes the focus with it. */
    OK(pointer(&screen, NT_EVENT_POINTER_DOWN, screen.button, 0));
    screen.pressed = true;
    screen.focus = ON_BUTTON;
    publish(&screen, NT_DAMAGE_NONE, 1);
    OK(pointer(&screen, NT_EVENT_POINTER_MOVE, screen.button, -1));
    screen.pressed = false;
    publish(&screen, NT_DAMAGE_NONE, 1);
    OK(pointer(&screen, NT_EVENT_POINTER_MOVE, screen.button, 0));
    screen.pressed = true;
    publish(&screen, NT_DAMAGE_NONE, 1);
    OK(pointer(&screen, NT_EVENT_POINTER_UP, screen.button, 0));
    screen.pressed = false;
    publish(&screen, NT_DAMAGE_NONE, 1);
    only(&screen, screen.button);

    /* Held when the focus is taken from it: the press is cancelled, and no longer shown. */
    OK(pointer(&screen, NT_EVENT_POINTER_DOWN, screen.button, 0));
    screen.pressed = true;
    publish(&screen, NT_DAMAGE_NONE, 1);
    move_focus(&screen, ON_SCROLL);
    screen.pressed = false;
    publish(&screen, NT_DAMAGE_NONE, 2);
    nt_tree_destroy(screen.tree);

    /* A background only while focused: when the focus goes, the panel's is back. */
    screen = first;
    screen.press_style.normal.background = (NtRgba){0};
    mount(&screen);
    move_focus(&screen, ON_BUTTON);
    OK(nt_tree_publish(screen.tree, screen.size));
    move_focus(&screen, NOWHERE);
    publish(&screen, NT_DAMAGE_REPLAN, 0);
    nt_tree_destroy(screen.tree);
}

static void a_choice_is_painted_alone(NtChoiceKind kind)
{
    Screen screen = first;
    screen.kind = kind;
    mount(&screen);
    /* By the program: also the row that makes a short list scroll, and none. */
    const size_t rows[] = {1, 3, 0, NT_CHOICE_NONE, 1};
    for (size_t i = 0; i < sizeof rows / sizeof *rows; ++i) {
        screen.row = rows[i];
        OK(nt_choice_set(screen.tree, screen.list, rows[i]));
        publish(&screen, NT_DAMAGE_NONE, 1);
        only(&screen, screen.list);
    }
    screen.row = 0;
    OK(nt_tree_property_set(screen.tree, (NtPropertyRef){screen.list, NT_PROPERTY_SELECTED}, (NtValue){.kind = NT_VALUE_U64}));
    publish(&screen, NT_DAMAGE_NONE, 1);

    /* By a person: the focus, two keys (the second steps over the disabled row), a click. */
    move_focus(&screen, ON_LIST);
    publish(&screen, NT_DAMAGE_NONE, 1);
    only(&screen, screen.list);
    OK(key(&screen, NT_KEY_DOWN));
    screen.row = 1;
    publish(&screen, NT_DAMAGE_NONE, 1);
    OK(key(&screen, NT_KEY_DOWN));
    screen.row = 3;
    publish(&screen, NT_DAMAGE_NONE, 1);
    if (kind == NT_CHOICE_SELECT) {
        /* Opened, it asks for more rows. */
        OK(key(&screen, NT_KEY_ENTER));
        OK(nt_tree_publish(screen.tree, screen.size));
        CHECK(nt_tree_damage_record(screen.tree)->reason == NT_DAMAGE_LAYOUT);
        OK(key(&screen, NT_KEY_ESCAPE));
        publish(&screen, NT_DAMAGE_LAYOUT, 0);
    } else {
        OK(pointer(&screen, NT_EVENT_POINTER_DOWN, screen.list, 0));
        OK(pointer(&screen, NT_EVENT_POINTER_UP, screen.list, 0));
        NtChoiceState state;
        OK(nt_choice_get(screen.tree, screen.list, &state));
        screen.row = state.selected;
        CHECK(screen.row == 1);         /* The first row shown of a list that has scrolled. */
        publish(&screen, NT_DAMAGE_NONE, 1);
    }
    move_focus(&screen, ON_BUTTON);
    publish(&screen, NT_DAMAGE_NONE, 2);
    nt_tree_destroy(screen.tree);
}

/* A label's colours are the other paint of a node this far down that a property writes. */
static void a_label_colour_is_painted_alone(void)
{
    Screen screen = first;
    mount(&screen);
    screen.title_ink = (NtRgba){250, 200, 90, 255};
    OK(nt_tree_property_set(screen.tree, (NtPropertyRef){screen.title, NT_PROPERTY_FOREGROUND},
                            (NtValue){.kind = NT_VALUE_RGBA, .as.rgba = screen.title_ink}));
    publish(&screen, NT_DAMAGE_NONE, 1);
    only(&screen, screen.title);
    nt_tree_destroy(screen.tree);
}

static void what_a_bar_cannot_be_painted_alone_over(void)
{
    /* A background that mixes with what is beneath: whole from then on, and until after it is gone. */
    Screen screen = first;
    mount(&screen);
    screen.bar_options.filled.background = (NtRgba){200, 0, 0, 120};
    set_bar(&screen);
    publish(&screen, NT_DAMAGE_REPLAN, 0);
    screen.bar_options.value = 6;
    set_bar(&screen);
    publish(&screen, NT_DAMAGE_BENEATH, 0);
    /* A bar that turns round asks for another size. */
    screen.bar_options.filled.background = (NtRgba){0};
    screen.bar_options.vertical = true;
    set_bar(&screen);
    publish(&screen, NT_DAMAGE_LAYOUT, 0);
    /* An invalidation that names no node, in the same step. */
    screen.bar_options.value = 1;
    set_bar(&screen);
    nt_tree_dirty(screen.tree, NT_INVALIDATE_PAINT);
    publish(&screen, NT_DAMAGE_UNNAMED, 0);
    nt_tree_destroy(screen.tree);

    screen = first;
    screen.with_veil = true;
    mount(&screen);
    screen.bar_options.value = 9;
    set_bar(&screen);
    publish(&screen, NT_DAMAGE_OVERLAP, 0);
    nt_tree_destroy(screen.tree);
}

/* Nothing told the tree that these draw the bar's value. They never had to: a setter painted every node. */
static void what_the_tree_cannot_follow_is_painted_with_it(void)
{
    Screen screen = first;
    screen.with_gauge = true;
    mount(&screen);
    screen.bar_options.value = 8;
    set_bar(&screen);
    publish(&screen, NT_DAMAGE_NONE, 2);
    /* Named by the program: its word for what changed, and only that. */
    OK(nt_tree_invalidate(screen.tree, screen.bar, NT_INVALIDATE_PAINT));
    publish(&screen, NT_DAMAGE_NONE, 1);
    nt_tree_destroy(screen.tree);

    screen = first;
    screen.shaded = true;
    mount(&screen);
    screen.bar_options.value = 8;
    set_bar(&screen);
    publish(&screen, NT_DAMAGE_BENEATH, 0);
    /* Without its shade the panel is the tree's own again. */
    screen.shaded = false;
    const NtPanelOptions plain = {.fill = {20, 28, 36, 255}, .framed = true, .border = {.foreground = dim}};
    OK(nt_panel_set(screen.tree, screen.panel, &plain));
    publish(&screen, NT_DAMAGE_LAYOUT, 0);
    screen.bar_options.value = 2;
    set_bar(&screen);
    publish(&screen, NT_DAMAGE_NONE, 1);
    nt_tree_destroy(screen.tree);

    screen = first;
    screen.hooked = true;
    mount(&screen);
    screen.bar_options.value = 8;
    set_bar(&screen);
    publish(&screen, NT_DAMAGE_HOOK, 0);
    nt_tree_destroy(screen.tree);
}

/* A setter given what is there already does nothing: no publish is asked for and nothing is allocated. */
#define nothing(screen, expr) do { \
    const size_t calls = (screen).heap.calls; \
    OK(expr); \
    CHECK(nt_tree_pending((screen).tree) == NT_INVALIDATE_NONE && (screen).heap.calls == calls); \
} while (0)

static void the_same_again_does_nothing(void)
{
    Screen screen = first;
    screen.kind = NT_CHOICE_SELECT;
    mount(&screen);
    NtTree *tree = screen.tree;
    const NtLabelOptions name = title(&screen, "Transfer");
    const NtChoiceEntry rows[] = {{.label = {"one", 3}}, {.label = {"two", 3}}, {.label = {"off", 3}, .disabled = true}, {.label = {"four", 4}}};
    NtChoiceOptions list = {.kind = NT_CHOICE_SELECT, .entries = rows, .count = 4, .visible_rows = 3, .style = &screen.press_style};
    NtControlStyle style = screen.press_style;
    nothing(screen, nt_progress_set(tree, screen.bar, screen.bar_options));
    nothing(screen, nt_scrollbar_set(tree, screen.scroll, screen.scroll_options));
    nothing(screen, nt_label_set(tree, screen.title, &name));
    nothing(screen, nt_button_configure(tree, screen.button, (NtByteView){"Go", 2}, &style));
    nothing(screen, nt_item_configure(tree, screen.item, (NtByteView){"it", 2}, &style));
    nothing(screen, nt_checkbox_configure(tree, screen.box, (NtByteView){"on", 2}, &style));
    nothing(screen, nt_item_set(tree, screen.item, false));
    nothing(screen, nt_choice_set(tree, screen.list, 0));
    nothing(screen, nt_choice_configure(tree, screen.list, &list));
    OK(nt_tree_property_set(tree, (NtPropertyRef){screen.bar, NT_PROPERTY_VALUE}, (NtValue){.kind = NT_VALUE_U64, .as.u64 = screen.bar_options.value}));
    OK(nt_tree_property_set(tree, (NtPropertyRef){screen.title, NT_PROPERTY_TEXT}, (NtValue){.kind = NT_VALUE_TEXT, .as.text = {"Transfer", 8}}));
    OK(nt_tree_property_set(tree, (NtPropertyRef){screen.title, NT_PROPERTY_FOREGROUND}, (NtValue){.kind = NT_VALUE_RGBA, .as.rgba = ink}));
    CHECK(nt_tree_pending(tree) == NT_INVALIDATE_NONE);

    /* Each of these differs in one field, and is seen. */
    NtProgressOptions bar = screen.bar_options;
    bar.ramp = nt_glyph_ramp(NT_RAMP_ASCII);
    OK(nt_progress_set(tree, screen.bar, bar));
    screen.bar_options = bar;
    publish(&screen, NT_DAMAGE_NONE, 1);
    screen.scroll_options.focused_track_glyph = nt_glyph_text("=");
    OK(nt_scrollbar_set(tree, screen.scroll, screen.scroll_options));
    publish(&screen, NT_DAMAGE_NONE, 1);
    const NtLabelOptions other = title(&screen, "Transfar");
    OK(nt_label_set(tree, screen.title, &other));
    CHECK(nt_tree_pending(tree) == NT_INVALIDATE_LAYOUT);
    OK(nt_label_set(tree, screen.title, &name));
    publish(&screen, NT_DAMAGE_LAYOUT, 0);
    style.width.ambiguous = NT_WIDTH_TWO;
    OK(nt_button_configure(tree, screen.button, (NtByteView){"Go", 2}, &style));
    CHECK(nt_tree_pending(tree) == NT_INVALIDATE_LAYOUT);
    OK(nt_button_configure(tree, screen.button, (NtByteView){"Go", 2}, &screen.press_style));
    publish(&screen, NT_DAMAGE_LAYOUT, 0);
    const NtChoiceEntry renamed[] = {rows[0], rows[1], rows[2], {.label = {"five", 4}}};
    list.entries = renamed;
    OK(nt_choice_configure(tree, screen.list, &list));
    CHECK(nt_tree_pending(tree) == NT_INVALIDATE_LAYOUT);
    list.entries = rows;
    OK(nt_choice_configure(tree, screen.list, &list));
    publish(&screen, NT_DAMAGE_LAYOUT, 0);
    /* An open select given its rows again closes, as it did. */
    move_focus(&screen, ON_LIST);
    OK(key(&screen, NT_KEY_ENTER));
    OK(nt_tree_publish(tree, screen.size));
    OK(nt_choice_configure(tree, screen.list, &list));
    publish(&screen, NT_DAMAGE_LAYOUT, 0);
    nt_tree_destroy(tree);
}

/* Publish, and the number of leaves measured for it. */
static void measured(Screen *screen, NtDamageReason reason, uint64_t painted, uint64_t leaves, int line)
{
    const uint64_t before = screen->tree->render.leaves_measured;
    publish_at(screen, reason, painted, line);
    const uint64_t now = screen->tree->render.leaves_measured - before;
    if (now == leaves) return;
    fprintf(stderr, "line %d: %u leaves measured, not %u\n", line, (unsigned)now, (unsigned)leaves);
    exit(EXIT_FAILURE);
}

static void a_leaf_is_measured_when_it_changes(void)
{
    Screen screen = first;
    screen.kind = NT_CHOICE_SELECT;
    mount(&screen);
    NtTree *tree = screen.tree;
    screen.bar_options.value = 8;
    set_bar(&screen);
    measured(&screen, NT_DAMAGE_NONE, 1, 0, __LINE__);
    /* One label longer: one label measured. */
    const char *const names[] = {"Transfer of one file", "Transfer"};
    for (size_t i = 0; i < 2; ++i) {
        const NtLabelOptions name = title(&screen, names[i]);
        OK(nt_label_set(tree, screen.title, &name));
        const uint64_t before = tree->render.leaves_measured;
        OK(nt_tree_publish(tree, screen.size));
        CHECK(tree->render.leaves_measured - before == 1);
        CHECK(nt_tree_placement(tree, screen.title)->preferred.columns == strlen(names[i]));
    }
    /* By its property. */
    OK(nt_tree_property_set(tree, (NtPropertyRef){screen.title, NT_PROPERTY_TEXT}, (NtValue){.kind = NT_VALUE_TEXT, .as.text = {"Tran", 4}}));
    OK(nt_tree_property_set(tree, (NtPropertyRef){screen.title, NT_PROPERTY_TEXT}, (NtValue){.kind = NT_VALUE_TEXT, .as.text = {"Transfer", 8}}));
    measured(&screen, NT_DAMAGE_LAYOUT, 0, 1, __LINE__);
    /* A bar that turns, a button with another label and back, and a select that opens and closes. */
    screen.scroll_options.vertical = true;
    OK(nt_scrollbar_set(tree, screen.scroll, screen.scroll_options));
    measured(&screen, NT_DAMAGE_LAYOUT, 0, 1, __LINE__);
    OK(nt_button_configure(tree, screen.button, (NtByteView){"Gone", 4}, &screen.press_style));
    OK(nt_tree_publish(tree, screen.size));
    OK(nt_button_configure(tree, screen.button, (NtByteView){"Go", 2}, &screen.press_style));
    measured(&screen, NT_DAMAGE_LAYOUT, 0, 1, __LINE__);
    move_focus(&screen, ON_LIST);
    publish(&screen, NT_DAMAGE_NONE, 1);
    OK(key(&screen, NT_KEY_ENTER));
    const uint32_t rows = nt_tree_placement(tree, screen.list)->preferred.rows;
    OK(nt_tree_publish(tree, screen.size));
    CHECK(nt_tree_placement(tree, screen.list)->preferred.rows == rows + 3);
    OK(key(&screen, NT_KEY_ESCAPE));
    measured(&screen, NT_DAMAGE_LAYOUT, 0, 1, __LINE__);
    /* Another width: every leaf again, once. */
    screen.size.columns = 20;
    measured(&screen, NT_DAMAGE_RESIZE, 0, 7, __LINE__);
    nt_tree_destroy(tree);

    /* An application's own leaf is asked at every publish, as it always was. */
    screen = first;
    screen.with_gauge = true;
    mount(&screen);
    screen.bar_options.value = 8;
    set_bar(&screen);
    measured(&screen, NT_DAMAGE_NONE, 2, 1, __LINE__);
    nt_tree_destroy(screen.tree);
}

/* A box without children is a leaf: a spacer, as wide as its padding. */
static void an_empty_box_is_measured_when_it_changes(void)
{
    const NtCellSize size = {20, 2};
    const NtBoxLayout row = {.kind = NT_BOX_LAYOUT_ROW};
    NtBoxLayout space = {.kind = NT_BOX_LAYOUT_ROW, .padding = {.left = 2}};
    NtTree *tree;
    NtNodeId root, spacer, bar;
    OK(nt_tree_create(NULL, &tree));
    OK(nt_box_layout_mount(tree, (NtNodeId){0}, still, &row, &root));
    OK(nt_box_layout_mount(tree, root, still, &space, &spacer));
    OK(nt_progress_mount(tree, root, still, first.bar_options, &bar));
    for (uint32_t left = 2; left < 6; left += 3) {
        space.padding.left = left;
        OK(nt_box_layout_set(tree, spacer, &space));
        OK(nt_tree_publish(tree, size));
        CHECK(nt_tree_placement(tree, bar)->surface.bounds.origin.x == (int32_t)left);
    }
    nt_tree_destroy(tree);
}

static void command(NtScene *scene, const char *text)
{
    CHECK(nt_scene_command(scene, (NtByteView){text, strlen(text)}) == NT_RESULT_OK);
}

static void a_scene_told_the_same_keeps_its_frame(void)
{
    const NtCellSize size = {24, 6};
    const NtFrame *shown, *again;
    NtScene *scene;
    OK(nt_scene_create(NULL, NULL, &scene));
    OK(nt_scene_register_stock(scene));
    command(scene, "[{\"op\":\"box\",\"id\":\"root\",\"kind\":\"column\",\"item\":{\"growColumns\":true}},"
                   "{\"op\":\"label\",\"id\":\"name\",\"parent\":\"root\",\"text\":\"Transfer\"},"
                   "{\"op\":\"button\",\"id\":\"go\",\"parent\":\"root\",\"label\":\"Go\"},"
                   "{\"op\":\"progress\",\"id\":\"bar\",\"parent\":\"root\",\"maximum\":10,\"value\":2}]");
    OK(nt_scene_advance(scene, 0, NT_MOTION_FULL));
    OK(nt_scene_render(scene, size, &shown));
    const NtTree *tree = nt_scene_tree(scene);
    const uint64_t publishes = tree->render.publishes, painted = tree->render.nodes_painted;
    command(scene, "[{\"op\":\"progress\",\"id\":\"bar\",\"value\":2},{\"op\":\"label\",\"id\":\"name\",\"text\":\"Transfer\"},"
                   "{\"op\":\"button\",\"id\":\"go\",\"label\":\"Go\"}]");
    CHECK(nt_tree_pending(tree) == NT_INVALIDATE_NONE);
    OK(nt_scene_render(scene, size, &again));
    CHECK(again == shown && tree->render.publishes == publishes && tree->render.nodes_painted == painted);
    command(scene, "{\"op\":\"progress\",\"id\":\"bar\",\"value\":3}");
    OK(nt_scene_render(scene, size, &again));
    CHECK(tree->render.publishes == publishes + 1 && tree->render.nodes_painted == painted + 1);
    nt_scene_destroy(scene);
}

int main(void)
{
    a_progress_bar_is_painted_alone();
    a_scroll_bar_is_painted_alone();
    a_press_is_painted_alone();
    a_choice_is_painted_alone(NT_CHOICE_LIST);
    a_choice_is_painted_alone(NT_CHOICE_RADIO);
    a_choice_is_painted_alone(NT_CHOICE_SELECT);
    a_label_colour_is_painted_alone();
    what_a_bar_cannot_be_painted_alone_over();
    what_the_tree_cannot_follow_is_painted_with_it();
    the_same_again_does_nothing();
    a_leaf_is_measured_when_it_changes();
    an_empty_box_is_measured_when_it_changes();
    a_scene_told_the_same_keeps_its_frame();
    puts("A stock component that changes is painted alone, and with it only what the tree cannot follow.");
    return 0;
}
