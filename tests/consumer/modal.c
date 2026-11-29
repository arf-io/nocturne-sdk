#include <nocturne/modal.h>
#include <nocturne/widgets.h>
#include <nocturne/layout.h>
#include <nocturne/window.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"modal consumer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})

typedef struct Probe { int pointer, keys, gains, losses; NtRgba fill; } Probe;

static NtResult probe_paint(const void *context, NtPaintContext *paint, NtCellSize assigned)
{
    const Probe *p = context;
    return nt_paint_fill(paint,(NtCellRect){{0,0},assigned},p->fill);
}

static NtResult probe_event(void *context, NtEventContext *event_context, const NtEvent *event, NtEventReply *reply)
{
    Probe *p = context;
    if (event->kind == NT_EVENT_FOCUS_GAIN) p->gains++;
    if (event->kind == NT_EVENT_FOCUS_LOSS) p->losses++;
    if (nt_event_phase(event_context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    if (event->kind == NT_EVENT_POINTER_DOWN) p->pointer++;
    if (event->kind == NT_EVENT_KEY && event->data.key.key == 'x') { p->keys++; reply->consume = true; }
    return NT_RESULT_OK;
}

static NtNodeId mount_probe(NtTree *tree, NtNodeId parent, Probe *probe)
{
    const NtPanelContentProvider provider = {.context=probe,.preferred={1,1},.paint=probe_paint,.event=probe_event};
    NtNodeId out;
    CHECK(nt_panel_content_mount(tree,parent,(NtMountOptions){.enabled=true,.focusable=true,.hit_testable=true},&provider,&out) == NT_RESULT_OK);
    return out;
}

static NtResult dim(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)context; (void)keep;
    const NtRgba b = sample->below.style.background;
    out->style.background = (NtRgba){(uint8_t)(b.red/2),(uint8_t)(b.green/2),(uint8_t)(b.blue/2),255};
    return NT_RESULT_OK;
}

static void publish(NtTree *tree)
{
    CHECK(nt_tree_tick(tree,0,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){10,6}) == NT_RESULT_OK);
}

static NtDispatchResult send(NtTree *tree, NtEvent event)
{
    const NtDispatchPolicy policy = {.traverse_focus=true};
    NtDispatchResult result;
    const NtResult r = nt_tree_dispatch(tree,&event,(NtByteView){0},&policy,&result);
    if (r != NT_RESULT_OK) fprintf(stderr,"dispatch %d kind %d\n",(int)r,(int)event.kind);
    CHECK(r == NT_RESULT_OK);
    return result;
}

static NtEvent pointer(int32_t x, int32_t y)
{
    return (NtEvent){.kind=NT_EVENT_POINTER_DOWN,.data.pointer={.id=1,.position={x,y},.button=NT_BUTTON_PRIMARY,
                                                                 .pressed=NT_BUTTON_PRIMARY,.has_position=true}};
}

/* Press and release; report the press. */
static NtDispatchResult click(NtTree *tree, int32_t x, int32_t y)
{
    const NtDispatchResult down = send(tree,pointer(x,y));
    NtEvent up = pointer(x,y);
    up.kind = NT_EVENT_POINTER_UP;
    up.data.pointer.pressed = 0;
    send(tree,up);
    return down;
}

static NtEvent key(uint32_t k)
{
    return (NtEvent){.kind=NT_EVENT_KEY,.data.key={.key=k,.modifiers=0,.state=NT_KEY_PRESS}};
}

static NtCellView at(const NtTree *tree, int32_t x, int32_t y)
{
    NtCellView view;
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){x,y},&view) == NT_RESULT_OK);
    return view;
}

int main(void)
{
    NtTree *tree;
    NtNodeId stack, base, layer, content;
    Probe under = {.fill=RGB(0x806040u)}, over = {.fill=RGB(0x203040u)};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_modal_stack_mount(tree,(NtNodeId){0},(NtMountOptions){.enabled=true,.focusable=false,.hit_testable=true},&stack) == NT_RESULT_OK);
    base = mount_probe(tree,stack,&under);
    publish(tree);
    CHECK(nt_tree_set_focus(tree,base) == NT_RESULT_OK);
    CHECK(click(tree,0,0).target.slot == base.slot && under.pointer == 1);

    const NtModalLayerOptions options = {.bounds={{2,1},{6,3}},.dismissible=true,.backdrop=dim};
    CHECK(nt_modal_push(tree,stack,&options,&layer) == NT_RESULT_OK);
    content = mount_probe(tree,layer,&over);
    const int base_losses = under.losses;
    publish(tree);
    /* Publishing moves focus into the layer, to its first focusable content,
     * and says so: the base loses focus and the content gains it. */
    CHECK(under.losses == base_losses + 1 && over.gains == 1);
    NtNodeId focus = nt_tree_focus(tree);
    CHECK(focus.slot == content.slot && focus.generation == content.generation);
    CHECK(nt_modal_settle(tree,stack) == NT_RESULT_OK && nt_tree_focus(tree).slot == content.slot);

    /* The backdrop dims what is beneath; the content draws at the bounds. */
    CHECK(at(tree,0,0).style.background.red == 0x40 && at(tree,0,0).style.background.green == 0x30);
    CHECK(at(tree,2,1).style.background.red == 0x20 && at(tree,7,3).style.background.red == 0x20);
    CHECK(at(tree,8,3).style.background.red == 0x40);

    /* Pointer input beneath the layer is captured; its content still receives. */
    const NtDispatchResult outside = click(tree,0,0);
    CHECK(outside.consumed && under.pointer == 1);
    CHECK(click(tree,3,2).target.slot == content.slot && over.pointer == 1);

    /* Tab cycles inside the layer and never reaches the base. */
    for (int i = 0; i < 4; ++i) {
        send(tree,key(NT_KEY_TAB));
        focus = nt_tree_focus(tree);
        CHECK(focus.slot == layer.slot || focus.slot == content.slot);
    }
    NtEvent back = key(NT_KEY_TAB);
    back.data.key.modifiers = NT_MOD_SHIFT;
    send(tree,back);
    CHECK(nt_tree_focus(tree).slot != base.slot);
    /* Focus set outside the layer returns to it at the next publish. */
    CHECK(nt_tree_set_focus(tree,base) == NT_RESULT_OK);
    publish(tree);
    CHECK(nt_tree_focus(tree).slot == content.slot);
    CHECK(send(tree,key(NT_KEY_ESCAPE)).consumed);
    NtIntentView intent;
    CHECK(nt_tree_peek_intent(tree,&intent) && intent.kind == NT_INTENT_MODAL_DISMISS);
    nt_tree_pop_intent(tree);

    /* A nondismissible layer stays unless forced. */
    NtNodeId sticky;
    const NtModalLayerOptions fixed = {.dismissible=false};
    CHECK(nt_modal_push(tree,stack,&fixed,&sticky) == NT_RESULT_OK);
    size_t depth;
    CHECK(nt_modal_depth(tree,stack,&depth) == NT_RESULT_OK && depth == 2);
    bool removed;
    CHECK(nt_modal_dismiss(tree,stack,false,&removed) == NT_RESULT_OK && !removed);
    publish(tree);
    CHECK(send(tree,key(NT_KEY_ESCAPE)).consumed == false || !nt_tree_peek_intent(tree,&intent));
    CHECK(nt_modal_dismiss(tree,stack,true,&removed) == NT_RESULT_OK && removed);
    NtNodeId top;
    CHECK(nt_modal_top(tree,stack,&top) == NT_RESULT_OK && top.slot == layer.slot);

    /* Dismissing the last layer restores the focus held at its push. */
    CHECK(nt_modal_dismiss(tree,stack,false,&removed) == NT_RESULT_OK && removed);
    focus = nt_tree_focus(tree);
    CHECK(focus.slot == base.slot && focus.generation == base.generation);
    publish(tree);
    CHECK(at(tree,0,0).style.background.red == 0x80);
    CHECK(click(tree,0,0).target.slot == base.slot && under.pointer == 2);

    /* Nested layers, removed with nt_tree_remove: each restores its own focus. */
    NtNodeId outer, inner, outer_content, inner_content;
    Probe a = {.fill=RGB(0x101010u)}, b = {.fill=RGB(0x202020u)};
    const NtModalLayerOptions boxed = {.bounds={{1,1},{4,2}},.dismissible=true};
    CHECK(nt_modal_push(tree,stack,&boxed,&outer) == NT_RESULT_OK);
    outer_content = mount_probe(tree,outer,&a);
    publish(tree);
    CHECK(nt_tree_focus(tree).slot == outer_content.slot);
    CHECK(nt_modal_push(tree,stack,&boxed,&inner) == NT_RESULT_OK);
    inner_content = mount_probe(tree,inner,&b);
    publish(tree);
    CHECK(nt_tree_focus(tree).slot == inner_content.slot);
    send(tree,key(NT_KEY_TAB));
    CHECK(nt_tree_focus(tree).slot == inner.slot || nt_tree_focus(tree).slot == inner_content.slot);
    CHECK(nt_tree_remove(tree,inner) == NT_RESULT_OK);
    CHECK(nt_tree_focus(tree).slot == outer_content.slot);
    publish(tree);
    CHECK(nt_modal_depth(tree,stack,&depth) == NT_RESULT_OK && depth == 1);
    CHECK(nt_tree_remove(tree,outer) == NT_RESULT_OK);
    CHECK(nt_tree_focus(tree).slot == base.slot);
    publish(tree);
    CHECK(nt_tree_focus(tree).slot == base.slot);

    /* An outer layer with two focusables, focus on the second; removing an
     * inner layer outright returns focus to it, with notification. */
    NtNodeId shelf, first, second, top_layer, top_content;
    Probe f1 = {.fill=RGB(0x111111u)}, f2 = {.fill=RGB(0x222222u)}, f3 = {.fill=RGB(0x333333u)};
    const NtModalLayerOptions wide = {.bounds={{0,0},{10,6}},.dismissible=true};
    CHECK(nt_modal_push(tree,stack,&wide,&shelf) == NT_RESULT_OK);
    NtBoxLayout row = {.kind=NT_BOX_LAYOUT_ROW};
    NtNodeId box;
    CHECK(nt_box_layout_mount(tree,shelf,(NtMountOptions){.enabled=true,.focusable=false,.hit_testable=false},&row,&box) == NT_RESULT_OK);
    first = mount_probe(tree,box,&f1);
    second = mount_probe(tree,box,&f2);
    publish(tree);
    CHECK(nt_tree_focus(tree).slot == first.slot);
    CHECK(nt_tree_set_focus(tree,second) == NT_RESULT_OK);
    CHECK(nt_modal_push(tree,stack,&boxed,&top_layer) == NT_RESULT_OK);
    top_content = mount_probe(tree,top_layer,&f3);
    publish(tree);
    CHECK(nt_tree_focus(tree).slot == top_content.slot && f2.losses == 1 && f3.gains == 1);
    CHECK(nt_tree_remove(tree,top_layer) == NT_RESULT_OK);
    focus = nt_tree_focus(tree);
    CHECK(focus.slot == second.slot && focus.generation == second.generation);
    CHECK(f2.gains == 2);
    publish(tree);
    CHECK(nt_tree_focus(tree).slot == second.slot);
    CHECK(nt_tree_remove(tree,shelf) == NT_RESULT_OK);
    CHECK(nt_tree_focus(tree).slot == base.slot);
    publish(tree);

    /* Eight layers at most; clear removes them all. */
    for (int i = 0; i < NT_MODAL_MAX_LAYERS; ++i) CHECK(nt_modal_push(tree,stack,&fixed,&top) == NT_RESULT_OK);
    CHECK(nt_modal_push(tree,stack,&fixed,&top) == NT_RESULT_OUT_OF_RANGE);
    CHECK(nt_modal_clear(tree,stack) == NT_RESULT_OK);
    CHECK(nt_modal_depth(tree,stack,&depth) == NT_RESULT_OK && depth == 0);
    const NtModalLayerOptions bad = {.bounds={{0,0},{4,0}}};
    CHECK(nt_modal_push(tree,stack,&bad,&top) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_modal_push(tree,base,&fixed,&top) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
    puts("modal consumer ok");
    return 0;
}
