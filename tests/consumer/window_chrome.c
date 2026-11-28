#include <nocturne/window_chrome.h>
#include <nocturne/widgets.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"window chrome consumer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})

static NtWindowChrome chrome(NtWindowChromeSide side)
{
    NtWindowChrome c = {.count=3,.side=side,.control={10,3},.inset=3,.gap=1,.top=1};
    const char *labels[3] = {"Min","Max","Close"};
    const uint32_t glyphs[3] = {0x2212,'+',0xd7};
    const NtWindowAction actions[3] = {NT_WINDOW_ACTION_MINIMIZE,NT_WINDOW_ACTION_MAXIMIZE,NT_WINDOW_ACTION_CLOSE};
    for (int i = 0; i < 3; ++i)
        c.controls[i] = (NtWindowControl){.action=actions[i],.glyph=nt_glyph_scalar(glyphs[i]),.label={labels[i],strlen(labels[i])},
                                          .ink={.foreground=RGB(0xf18c8cu),.background=RGB(0x1e2938u)},.framed=true,.border=nt_border_glyphs(NT_BORDER_ROUNDED)};
    return c;
}

static NtCellView at(const NtTree *tree, int32_t x, int32_t y)
{
    NtCellView view;
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){x,y},&view) == NT_RESULT_OK);
    return view;
}

static NtDispatchResult press(NtTree *tree, int32_t x, int32_t y, bool down)
{
    const NtEvent event = {.kind=down ? NT_EVENT_POINTER_DOWN : NT_EVENT_POINTER_UP,
                           .data.pointer={.id=1,.position={x,y},.button=NT_BUTTON_PRIMARY,
                                          .pressed=down ? NT_BUTTON_PRIMARY : 0,.has_position=true}};
    NtDispatchResult result;
    CHECK(nt_tree_dispatch(tree,&event,(NtByteView){0},NULL,&result) == NT_RESULT_OK);
    return result;
}

int main(void)
{
    NtWindowChrome right = chrome(NT_WINDOW_CHROME_RIGHT), left = chrome(NT_WINDOW_CHROME_LEFT);
    NtCellRect rects[NT_WINDOW_CHROME_MAX_CONTROLS];
    CHECK(nt_window_chrome_layout(&right,60,rects) == NT_RESULT_OK);
    CHECK(rects[0].origin.x == 25 && rects[2].origin.x == 47 && rects[2].origin.y == 1);   /* 60-3-32 */
    CHECK(nt_window_chrome_layout(&left,60,rects) == NT_RESULT_OK && rects[0].origin.x == 3 && rects[1].origin.x == 14);
    CHECK(nt_window_chrome_layout(&right,20,rects) == NT_RESULT_OK && rects[0].origin.x == 0);
    size_t index;
    CHECK(nt_window_chrome_hit(&left,60,(NtCellPoint){15,2},&index) == NT_RESULT_OK && index == 1);
    CHECK(nt_window_chrome_hit(&left,60,(NtCellPoint){13,2},&index) == NT_RESULT_OK && index == 3);
    NtWindowChrome bad = left;
    bad.control.rows = 0;
    CHECK(nt_window_chrome_hit(&bad,60,(NtCellPoint){0,0},&index) == NT_RESULT_INVALID_ARGUMENT);
    bad = left;
    bad.count = 9;
    CHECK(nt_window_chrome_layout(&bad,60,rects) == NT_RESULT_INVALID_ARGUMENT);

    NtTree *tree;
    NtNodeId root, bar;
    const NtPanelOptions back = {.fill=RGB(0x101319u)};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_panel_mount(tree,(NtNodeId){0},(NtMountOptions){.enabled=true,.focusable=false,.hit_testable=false},&back,&root) == NT_RESULT_OK);
    CHECK(nt_window_chrome_mount(tree,root,(NtMountOptions){.enabled=true,.focusable=false,.hit_testable=true},&right,&bar) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,0,NT_MOTION_FULL) == NT_RESULT_OK);
    const NtResult published = nt_tree_publish(tree,(NtCellSize){60,5});
    if (published != NT_RESULT_OK) fprintf(stderr,"publish %d\n",(int)published);
    CHECK(published == NT_RESULT_OK);
    /* "- Min" (5 columns) centers in a 10-column control on its middle row. */
    CHECK(!memcmp(at(tree,25,1).glyph.data,"\xe2\x95\xad",3) && !memcmp(at(tree,34,3).glyph.data,"\xe2\x95\xaf",3));
    CHECK(!memcmp(at(tree,27,2).glyph.data,"\xe2\x88\x92",3) && at(tree,29,2).glyph.data[0] == 'M');
    CHECK(at(tree,26,2).style.background.blue == 0x38 && at(tree,24,2).style.background.blue == 0x19);
    /* "x Close" is 7 columns: 7+2 < 10 centers at column (10-7)/2. */
    CHECK(at(tree,48,2).glyph.data[0] == '\xc3' && at(tree,50,2).glyph.data[0] == 'C');

    /* Press and release on one control emit its index. */
    press(tree,37,2,true);
    CHECK(press(tree,38,2,false).consumed);
    NtIntentView intent;
    CHECK(nt_tree_peek_intent(tree,&intent) && intent.kind == NT_INTENT_WINDOW_CHROME &&
          intent.payload.count == 1 && intent.payload.data[0] == 1);
    nt_tree_pop_intent(tree);
    press(tree,37,2,true);
    press(tree,50,2,false);
    CHECK(!nt_tree_peek_intent(tree,&intent));

    /* Replacing the chrome moves the controls; labels are owned copies. */
    char label[] = "Back";
    left.controls[0].label = (NtByteView){label,4};
    CHECK(nt_window_chrome_set(tree,bar,&left) == NT_RESULT_OK);
    memcpy(label,"XXXX",4);
    CHECK(nt_tree_tick(tree,1,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){60,5}) == NT_RESULT_OK);
    CHECK(at(tree,7,2).glyph.data[0] == 'B');
    /* Centered placement: a one-glyph tool in a three-column face. */
    NtWindowChrome tools = {.count=1,.side=NT_WINDOW_CHROME_LEFT,.control={3,1},.placement=NT_WINDOW_CHROME_TEXT_CENTERED};
    tools.controls[0] = (NtWindowControl){.action=NT_WINDOW_ACTION_CLOSE,.glyph=nt_glyph_scalar('x'),.label={0},.ink={.foreground=RGB(0xeb989au),.background=RGB(0x302020u)},
                                          .framed=false,.border={.horizontal={0}}};
    CHECK(nt_window_chrome_set(tree,bar,&tools) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,2,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){60,5}) == NT_RESULT_OK);
    CHECK(at(tree,1,0).glyph.data[0] == 'x' && at(tree,0,0).style.background.red == 0x30);
    tools.placement = NT_WINDOW_CHROME_TEXT_FRAMED;
    CHECK(nt_window_chrome_set(tree,bar,&tools) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,3,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){60,5}) == NT_RESULT_OK);
    CHECK(at(tree,2,0).glyph.data[0] == 'x');
    tools.placement = NT_WINDOW_CHROME_TEXT_MIDDLE;
    tools.control = (NtCellSize){6,2};
    CHECK(nt_window_chrome_set(tree,bar,&tools) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,4,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){60,5}) == NT_RESULT_OK);
    CHECK(at(tree,3,1).glyph.data[0] == 'x');                          /* Column 6 / 2, row 2 / 2. */
    tools.placement = (NtWindowChromePlacement)7;
    CHECK(nt_window_chrome_set(tree,bar,&tools) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
    puts("window chrome consumer ok");
    return 0;
}
