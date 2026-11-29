#include <nocturne/controls.h>
#include <nocturne/editor.h>
#include <nocturne/plot.h>
#include <nocturne/present.h>
#include <nocturne/prompt.h>
#include <nocturne/surface.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"skin consumer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)

static const NtNodeId root;
static const NtMountOptions interactive = {.enabled=true,.focusable=true,.hit_testable=true};
static const NtMountOptions display = {.enabled=true,.focusable=false,.hit_testable=false};
static const NtCellStyle ink = {.foreground={113,194,188,255},.background={17,23,30,255}};
static const NtCellStyle dim = {.foreground={41,66,70,255},.background={17,23,30,255}};

static NtCellView cell(NtTree *tree, int32_t x, int32_t y)
{
    NtCellView view;
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){x,y},&view) == NT_RESULT_OK);
    return view;
}

static void glyph(NtTree *tree, int32_t x, int32_t y, const char *expected)
{
    const NtByteView actual = cell(tree,x,y).glyph;
    const size_t count = strlen(expected);
    if (actual.count != count || (count && memcmp(actual.data,expected,count))) {
        fprintf(stderr,"cell (%d,%d): expected '%s', got '%.*s'\n",
                x,y,expected,(int)actual.count,actual.data ? actual.data : "");
        exit(EXIT_FAILURE);
    }
}

static void row(NtTree *tree, int32_t y, const char *const *expected, int32_t count)
{
    for (int32_t x = 0; x < count; ++x) glyph(tree,x,y,expected[x]);
}

static void glyph_values(void)
{
    CHECK(nt_glyph_text("█").length == 3 && nt_glyph_text("#").length == 1);
    CHECK(nt_glyph_scalar(0x2588).length == 3 && !memcmp(nt_glyph_scalar(0x2588).utf8,"█",3));
    CHECK(!nt_glyph_text("").length && !nt_glyph_text(NULL).length);
    CHECK(!nt_glyph_text("ab").length);            /* two clusters */
    CHECK(!nt_glyph_text("漢").length);            /* two columns */
    CHECK(!nt_glyph_text("\xff").length);          /* malformed */
    CHECK(!nt_glyph_text("\xe2\x80\x8b").length);  /* zero width */
    /* A lone combining mark takes one column on a dotted circle: a glyph. */
    CHECK(nt_glyph_text("\xcc\x81").length == 2 && nt_glyph_valid(nt_glyph_text("\xcc\x81")));
    CHECK(!nt_glyph_scalar(0x110000).length);
    CHECK(nt_glyph_valid((NtGlyph){0}) && nt_glyph_valid(nt_glyph_text("│")));
    NtGlyph broken = nt_glyph_text("│");
    broken.length = 2;
    CHECK(!nt_glyph_valid(broken));
    CHECK(nt_glyph_ramp(NT_RAMP_EIGHTHS_RIGHT).count == 9 && nt_glyph_ramp(NT_RAMP_BRAILLE_RIGHT).count == 3);
    CHECK(nt_glyph_ramp(NT_RAMP_ASCII).count == 2 && !nt_glyph_ramp((NtGlyphRampKind)99).count);
    const NtGlyphPattern pattern = nt_glyph_pattern("─·_‾-━",150000);
    CHECK(pattern.count == 6 && pattern.step_us == 150000 && !memcmp(pattern.glyphs[5].utf8,"━",3));
    CHECK(!nt_glyph_pattern("123456789",0).count && !nt_glyph_pattern("a漢",0).count);
    CHECK(!memcmp(nt_border_glyphs(NT_BORDER_ROUNDED).top_left.utf8,"╭",3));
    CHECK(!nt_border_glyphs((NtBorderStyle)99).horizontal.length);
    puts("glyph, ramp, pattern, border: inline values, validation and presets");
}

static void progress(void)
{
    NtTree *tree;
    NtNodeId node;
    NtProgressOptions options = {.value=21,.maximum=64,.filled=ink,.remaining=dim};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_progress_mount(tree,root,display,options,&node) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,1}) == NT_RESULT_OK);
    /* 21 of 64 over eight cells is two full cells and five eighths. */
    row(tree,0,(const char *const[]){"█","█","▋"," "," "," "," "," "},8);
    CHECK(cell(tree,2,0).style.foreground.red == ink.foreground.red);
    CHECK(cell(tree,2,0).style.background.red == dim.background.red);

    options.ramp = nt_glyph_ramp(NT_RAMP_BRAILLE_RIGHT);
    options.value = 20;
    CHECK(nt_progress_set(tree,node,options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,1}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"⣿","⣿","⡇"," "," "," "," "," "},8);

    options.ramp = (NtGlyphRamp){0};
    options.ascii = true;
    CHECK(nt_progress_set(tree,node,options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,1}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"#","#","-","-","-","-","-","-"},8);

    options.ascii = false;
    options.reversed = true;
    options.value = 32;
    CHECK(nt_progress_set(tree,node,options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,1}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){" "," "," "," ","█","█","█","█"},8);

    options.vertical = true;
    options.value = 20;
    CHECK(nt_progress_set(tree,node,options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){1,4}) == NT_RESULT_OK);
    glyph(tree,0,3,"█");
    glyph(tree,0,2,"▂");
    glyph(tree,0,1," ");

    options.ramp = (NtGlyphRamp){.steps={nt_glyph_text("·"),nt_glyph_text("◆")},.count=2};
    options.vertical = options.reversed = false;
    options.value = 32;
    CHECK(nt_progress_set(tree,node,options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"◆","◆","·","·"},4);

    options.ramp.count = 1;
    CHECK(nt_progress_set(tree,node,options) == NT_RESULT_INVALID_ARGUMENT);
    options.ramp.count = 2;
    options.ramp.steps[1].length = 0;
    CHECK(nt_progress_set(tree,node,options) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"◆","◆","·","·"},4);
    nt_tree_destroy(tree);
    puts("progress: stock eighths, braille, ASCII, reversed, vertical and caller ramps");
}

static void scrollbar_cursor_wait(void)
{
    NtTree *tree;
    NtNodeId box, bar, cursor, wait;
    const NtBoxLayout column = {.kind=NT_BOX_LAYOUT_COLUMN,.fallback={.grow_columns=true}};
    NtScrollBarOptions options = {.content=40,.viewport=10,.offset=30,.thumb=ink,.track=dim};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_box_layout_mount(tree,root,display,&column,&box) == NT_RESULT_OK);
    CHECK(nt_scrollbar_mount(tree,box,interactive,options,&bar) == NT_RESULT_OK);
    CHECK(nt_cursor_mount(tree,box,display,(NtCursorOptions){.style=ink,.visible=true,
        .glyph=nt_glyph_text("▁")},&cursor) == NT_RESULT_OK);
    CHECK(nt_wait_mount(tree,box,display,(NtWaitOptions){.style=ink,.phase_us=10,
        .frames=nt_glyph_pattern("◐◓◑◒◇",0)},&wait) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,0,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,3}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"─","─","─","─","─","─","█","█"},8);
    glyph(tree,0,1,"▁");
    glyph(tree,0,2,"◐");
    CHECK(nt_tree_tick(tree,40,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,3}) == NT_RESULT_OK);
    glyph(tree,0,2,"◇");                            /* the fifth of five frames */
    CHECK(nt_tree_set_focus(tree,bar) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,3}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"━","━","━","━","━","━","█","█"},8);

    options.thumb_glyph = nt_glyph_text("▓");
    options.track_glyph = nt_glyph_text("░");
    options.focused_thumb_glyph = nt_glyph_text("◆");
    CHECK(nt_scrollbar_set(tree,bar,options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,3}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"░","░","░","░","░","░","◆","◆"},8);
    CHECK(nt_tree_set_focus(tree,root) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,3}) == NT_RESULT_OK);
    glyph(tree,7,0,"▓");

    options = (NtScrollBarOptions){.content=40,.viewport=10,.thumb=ink,.track=dim,.ascii=true};
    CHECK(nt_scrollbar_set(tree,bar,options) == NT_RESULT_OK);
    CHECK(nt_tree_set_focus(tree,bar) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,3}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"@","@",".",".",".",".",".","."},8);
    options.vertical = true;
    options.ascii = false;
    CHECK(nt_scrollbar_set(tree,bar,options) == NT_RESULT_OK);
    CHECK(nt_tree_set_focus(tree,root) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,10}) == NT_RESULT_OK);
    glyph(tree,0,0,"█");
    glyph(tree,0,7,"│");
    options.track_glyph.length = NT_GLYPH_BYTES + 1;
    CHECK(nt_scrollbar_set(tree,bar,options) == NT_RESULT_INVALID_ARGUMENT);
    NtGlyph wide = {.utf8="ab",.length=2};
    CHECK(nt_cursor_set(tree,cursor,(NtCursorOptions){.style=ink,.visible=true,.glyph=wide})
          == NT_RESULT_INVALID_ARGUMENT);
    /* Any glyph the constructors return is accepted, a lone mark included. */
    CHECK(nt_cursor_set(tree,cursor,(NtCursorOptions){.style=ink,.visible=true,.glyph=nt_glyph_text("\xcc\x81")})
          == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,10}) == NT_RESULT_OK);
    nt_tree_destroy(tree);
    puts("scrollbar, cursor, wait: stock strokes, focus strokes, caller glyphs and ASCII");
}

static void rule_and_frame(void)
{
    NtTree *tree;
    NtNodeId box, rule, panel, inner;
    const NtBoxLayout column = {.kind=NT_BOX_LAYOUT_COLUMN,.fallback={.grow_columns=true}};
    NtRuleOptions options = {.color=ink,.pattern=nt_glyph_pattern("─·_‾-━",150)};
    NtPanelOptions frame = {.framed=true,.border=ink,.glyphs=nt_border_glyphs(NT_BORDER_ROUNDED)};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_box_layout_mount(tree,root,display,&column,&box) == NT_RESULT_OK);
    CHECK(nt_rule_mount(tree,box,display,options,&rule) == NT_RESULT_OK);
    CHECK(nt_panel_mount(tree,box,display,&frame,&panel) == NT_RESULT_OK);
    CHECK(nt_rule_mount(tree,panel,display,(NtRuleOptions){.color=ink},&inner) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,0,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_next_update(tree).scheduled && nt_tree_next_update(tree).at == 150);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"─","·","_","‾","-","━","─","·"},8);
    row(tree,1,(const char *const[]){"╭","─","─","─","─","─","─","╮"},8);
    glyph(tree,0,2,"│");
    glyph(tree,1,2,"─");
    row(tree,3,(const char *const[]){"╰","─","─","─","─","─","─","╯"},8);

    /* The pattern travels one glyph per step and holds still under reduced motion. */
    CHECK(nt_tree_tick(tree,310,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"_","‾","-","━","─","·","_","‾"},8);
    CHECK(nt_tree_next_update(tree).scheduled && nt_tree_next_update(tree).at == 450);
    CHECK(nt_tree_tick(tree,450,NT_MOTION_REDUCED) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"─","·","_","‾","-","━","─","·"},8);
    CHECK(!nt_tree_next_update(tree).scheduled);

    options.pattern = (NtGlyphPattern){0};
    CHECK(nt_rule_set(tree,rule,options) == NT_RESULT_OK);
    frame.glyphs = (NtBorderGlyphs){.top_left=nt_glyph_text("◆"),.horizontal=nt_glyph_text("═")};
    CHECK(nt_panel_set(tree,panel,&frame) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,460,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(!nt_tree_next_update(tree).scheduled);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    glyph(tree,3,0,"─");
    row(tree,1,(const char *const[]){"◆","═","═","═","═","═","═","┐"},8);
    frame.glyphs = nt_border_glyphs(NT_BORDER_HEAVY);
    frame.glyphs.vertical.length = NT_GLYPH_BYTES + 1;
    CHECK(nt_panel_set(tree,panel,&frame) == NT_RESULT_INVALID_ARGUMENT);
    options.pattern.count = NT_GLYPH_PATTERN_STEPS + 1;
    CHECK(nt_rule_set(tree,rule,options) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
    puts("rule, panel: travelling patterns, reduced motion, border presets and single strokes");
}

static NtByteView bytes(const char *s) { return (NtByteView){s,strlen(s)}; }

static void control_marks(void)
{
    CHECK(nt_mark_text("[x] ").length == 4 && nt_mark_text("● ").length == 4);
    CHECK(!nt_mark_text("漢").length && !nt_mark_text("\xff").length && !nt_mark_text(NULL).length);
    CHECK(!nt_mark_text("123456789012345678901234").length);
    CHECK(!memcmp(nt_control_marks_default().checkbox_on.utf8,"[x] ",4));

    NtTree *tree;
    NtNodeId box, button, item, check, radio, select;
    const NtBoxLayout column = {.kind=NT_BOX_LAYOUT_COLUMN,.fallback={.grow_columns=true}};
    NtControlStyle style = nt_control_style_default();
    CHECK(!style.custom_marks && style.marks.button_open.length == 1);
    style.custom_marks = true;
    style.marks = (NtControlMarks){
        .button_open = nt_mark_text("▐"), .button_close = nt_mark_text("▌"),
        .item_off = nt_mark_text("○ "), .item_on = nt_mark_text("● "),
        .checkbox_off = nt_mark_text("□ "), .checkbox_on = nt_mark_text("■■ "),
        .radio_off = nt_mark_text("◇ "), .radio_on = nt_mark_text("◆ "),
        .choice_disabled = nt_mark_text("× "),
        .select_closed = nt_mark_text("▾ "), .select_open = nt_mark_text("▴ "),
    };
    const NtChoiceEntry entries[] = {{.label=bytes("One"),.disabled=false},{.label=bytes("Two"),.disabled=true},{.label=bytes("Six"),.disabled=false}};
    const NtChoiceOptions radios = {.kind=NT_CHOICE_RADIO,.entries=entries,.count=3,.selected=0,.visible_rows=0,.style=&style};
    const NtChoiceOptions picker = {.kind=NT_CHOICE_SELECT,.entries=entries,.count=3,.selected=2,.visible_rows=0,.style=&style};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_box_layout_mount(tree,root,display,&column,&box) == NT_RESULT_OK);
    CHECK(nt_button_mount(tree,box,interactive,bytes("Go"),&style,&button) == NT_RESULT_OK);
    CHECK(nt_item_mount(tree,box,interactive,bytes("It"),&style,true,&item) == NT_RESULT_OK);
    CHECK(nt_checkbox_mount(tree,box,interactive,bytes("Ck"),&style,false,&check) == NT_RESULT_OK);
    CHECK(nt_choice_mount(tree,box,interactive,&radios,&radio) == NT_RESULT_OK);
    CHECK(nt_choice_mount(tree,box,interactive,&picker,&select) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,7}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"▐","G","o","","","","","▌"},8);
    row(tree,1,(const char *const[]){"●"," ","I","t"},4);
    /* The unchecked box reserves the three columns of the checked mark. */
    row(tree,2,(const char *const[]){"□"," ","","C","k"},5);
    row(tree,3,(const char *const[]){"◆"," ","O","n","e"},5);
    row(tree,4,(const char *const[]){"×"," ","T","w","o"},5);
    row(tree,5,(const char *const[]){"◇"," ","S","i","x"},5);
    row(tree,6,(const char *const[]){"▾"," ","S","i","x"},5);
    CHECK(nt_item_set(tree,item,false) == NT_RESULT_OK);
    CHECK(nt_checkbox_set(tree,check,true) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,7}) == NT_RESULT_OK);
    row(tree,1,(const char *const[]){"○"," ","I","t"},4);
    row(tree,2,(const char *const[]){"■","■"," ","C","k"},5);
    nt_tree_destroy(tree);

    /* Empty marks draw the label alone, from the first column. */
    style.marks = (NtControlMarks){0};
    const NtChoiceOptions bare = {.kind=NT_CHOICE_SELECT,.entries=entries,.count=3,.selected=0,.visible_rows=0,.style=&style};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_box_layout_mount(tree,root,display,&column,&box) == NT_RESULT_OK);
    CHECK(nt_button_mount(tree,box,interactive,bytes("Go"),&style,&button) == NT_RESULT_OK);
    CHECK(nt_item_mount(tree,box,interactive,bytes("It"),&style,true,&item) == NT_RESULT_OK);
    CHECK(nt_choice_mount(tree,box,interactive,&bare,&select) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,3}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"G","o",""},3);
    row(tree,1,(const char *const[]){"I","t",""},3);
    row(tree,2,(const char *const[]){"O","n","e"},3);

    /* A wide or malformed mark is refused before anything is mounted. */
    NtNodeId refused = {0};
    style.marks.item_on = (NtMark){.utf8="漢",.length=3};
    CHECK(nt_item_mount(tree,box,interactive,bytes("It"),&style,true,&refused) == NT_RESULT_INVALID_ARGUMENT);
    style.marks.item_on = (NtMark){.utf8="ok",.length=NT_MARK_BYTES + 1};
    CHECK(nt_choice_mount(tree,box,interactive,&bare,&refused) == NT_RESULT_INVALID_ARGUMENT);
    style.custom_marks = false;                    /* Unused marks are not inspected. */
    CHECK(nt_item_mount(tree,box,interactive,bytes("It"),&style,true,&refused) == NT_RESULT_OK);
    nt_tree_destroy(tree);
    puts("control marks: caller glyphs, reserved width, empty marks, stock fallback and refusal");
}

static bool same_rgb(NtRgba a, uint8_t red, uint8_t green, uint8_t blue)
{
    return a.red == red && a.green == green && a.blue == blue;
}

static void sample_averages(void)
{
    NtCellSamples samples = {0};
    samples.pixels[0] = (NtCanvasPixel){.color={200,0,0,255},.covered=true};
    samples.pixels[1] = (NtCanvasPixel){.color={101,0,0,255},.covered=true};
    NtSampledCell cell, stock;
    CHECK(nt_cell_sample_with(&samples,(NtSampleOptions){.mode=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_SRGB},&cell) == NT_RESULT_OK);
    CHECK(!memcmp(cell.glyph,"⠉",3) && same_rgb(cell.style.foreground,151,0,0));
    CHECK(nt_cell_sample_with(&samples,(NtSampleOptions){.mode=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_SRGB_FLOOR},&cell) == NT_RESULT_OK);
    CHECK(same_rgb(cell.style.foreground,150,0,0));
    CHECK(nt_cell_sample_with(&samples,(NtSampleOptions){.mode=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_LAST},&cell) == NT_RESULT_OK);
    CHECK(same_rgb(cell.style.foreground,101,0,0));
    CHECK(nt_cell_sample_with(&samples,(NtSampleOptions){.mode=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_LINEAR},&cell) == NT_RESULT_OK);
    CHECK(nt_cell_sample(&samples,NT_SAMPLE_BRAILLE,&stock) == NT_RESULT_OK);
    CHECK(!memcmp(&cell,&stock,sizeof(cell)) && cell.style.foreground.red > 151);

    /* Red and blue: OKLab passes near grey-purple, the hue rules keep the chroma. */
    samples.pixels[0].color = (NtRgba){255,0,0,255};
    samples.pixels[1].color = (NtRgba){0,0,255,255};
    NtSampledCell lab, lch, hsl;
    CHECK(nt_cell_sample_with(&samples,(NtSampleOptions){.mode=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_OKLAB},&lab) == NT_RESULT_OK);
    CHECK(nt_cell_sample_with(&samples,(NtSampleOptions){.mode=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_OKLCH},&lch) == NT_RESULT_OK);
    CHECK(nt_cell_sample_with(&samples,(NtSampleOptions){.mode=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_HSL},&hsl) == NT_RESULT_OK);
    CHECK(lab.style.foreground.red && lab.style.foreground.blue && lch.style.foreground.red &&
          lch.style.foreground.blue);
    CHECK(lch.style.foreground.green < lab.style.foreground.green);
    CHECK(same_rgb(hsl.style.foreground,255,0,255));
    /* A transparent sample carries no weight in any rule. */
    samples.pixels[1].color = (NtRgba){0,255,0,0};
    for (int rule = NT_AVERAGE_LINEAR; rule <= NT_AVERAGE_LAST; ++rule) {
        CHECK(nt_cell_sample_with(&samples,(NtSampleOptions){.mode=NT_SAMPLE_BRAILLE,.average=(NtSampleAverage)rule},&cell)
              == NT_RESULT_OK);
        CHECK(same_rgb(cell.style.foreground,255,0,0));
    }
    cell = stock;
    CHECK(nt_cell_sample_with(&samples,(NtSampleOptions){.mode=NT_SAMPLE_BRAILLE,.average=(NtSampleAverage)99},&cell)
          == NT_RESULT_INVALID_ARGUMENT);
    CHECK(!memcmp(&cell,&stock,sizeof(cell)));
    puts("sample averages: linear, sRGB, floor, OKLab, OKLCH, HSL, last and transparent weight");
}

static const NtRgba red = {255,0,0,255}, blue = {0,0,255,255}, clear_ink = {17,23,30,255};

static NtResult hue_by_slot(void *user, NtDigitsSegment segment, NtRgba *color)
{
    unsigned *calls = user;
    ++*calls;
    *color = segment.slot ? blue : red;
    if (segment.now >= 100) color->green = 200;
    return NT_RESULT_OK;
}

static void charts(void)
{
    NtTree *tree;
    NtNodeId plot;
    NtPlotDatum data[4] = {{.point={0,1},.color=red},{.point={1,.5},.color=blue}};
    NtPlotOptions options = {.kind=NT_PLOT_BARS,.data=data,.count=2,.domain={.x={.min=0,.max=1},.y={.min=0,.max=1}},
        .sampling=NT_SAMPLE_BRAILLE,.sample_colors=true,.foreground=red,.background=clear_ink};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_plot_mount(tree,root,display,&options,&plot) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"⣿","⣿","⣤","⣤"},4);

    /* Whole-sample slots with one cell between bars. */
    options.bar_fill = 1;
    options.bar_snap = true;
    options.bar_gap = 2;
    CHECK(nt_plot_set(tree,plot,&options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"⣿","","⣤",""},4);
    /* A narrower fill insets both edges of each slot. */
    options.bar_fill = .5;
    options.bar_gap = 0;
    CHECK(nt_plot_set(tree,plot,&options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,1}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"","⣿","⣿","","","⣤","⣤",""},8);
    /* Growing bars rise from the baseline. A wipe uncovers them from the left. */
    options.reveal = (NtPlotReveal){.start_us=0,.duration_us=100,.easing=NT_LINEAR,.style=NT_PLOT_REVEAL_GROW};
    CHECK(nt_plot_set(tree,plot,&options) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,50,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,1}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"","⣤","⣤","","","⣀","⣀",""},8);
    options.reveal.style = NT_PLOT_REVEAL_WIPE;
    CHECK(nt_plot_set(tree,plot,&options) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,50,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,1}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"","⣿","⣿","","","","",""},8);
    options.bar_fill = 1.5;
    CHECK(nt_plot_set(tree,plot,&options) == NT_RESULT_INVALID_ARGUMENT);
    options.bar_fill = 0;
    options.reveal.style = (NtPlotRevealStyle)9;
    CHECK(nt_plot_set(tree,plot,&options) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);

    /* Two equal slices: the first is the right half from twelve o'clock. */
    NtPlotOptions pie = {.kind=NT_PLOT_PIE,.data=data,.count=2,.sampling=NT_SAMPLE_BRAILLE,
        .sample_colors=true,.background=clear_ink};
    data[0].point.y = data[1].point.y = 1;
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_plot_mount(tree,root,display,&pie,&plot) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    CHECK(same_rgb(cell(tree,5,1).style.foreground,255,0,0) && same_rgb(cell(tree,2,1).style.foreground,0,0,255));
    pie.start_degrees = 180;
    CHECK(nt_plot_set(tree,plot,&pie) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    CHECK(same_rgb(cell(tree,5,1).style.foreground,0,0,255) && same_rgb(cell(tree,2,1).style.foreground,255,0,0));
    pie.start_degrees = 0;
    pie.counterclockwise = true;
    CHECK(nt_plot_set(tree,plot,&pie) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    CHECK(same_rgb(cell(tree,2,1).style.foreground,255,0,0));
    /* A half sweep packs both slices into the right half. A visible arc cuts it short. */
    pie.counterclockwise = false;
    pie.sweep_degrees = 180;
    CHECK(nt_plot_set(tree,plot,&pie) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    CHECK(same_rgb(cell(tree,5,0).style.foreground,255,0,0) && same_rgb(cell(tree,5,3).style.foreground,0,0,255));
    glyph(tree,2,1,"");
    pie.visible_degrees = 90;
    CHECK(nt_plot_set(tree,plot,&pie) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    CHECK(same_rgb(cell(tree,5,0).style.foreground,255,0,0));
    glyph(tree,5,3,"");
    /* An inset rim clears the outermost samples. */
    pie.sweep_degrees = pie.visible_degrees = 0;
    CHECK(nt_plot_set(tree,plot,&pie) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    CHECK(cell(tree,7,1).glyph.count);
    pie.rim_inset = 2;
    CHECK(nt_plot_set(tree,plot,&pie) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    glyph(tree,7,1,"");
    pie.sweep_degrees = 400;
    CHECK(nt_plot_set(tree,plot,&pie) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);

    /* Sample centers put the unit range on the first and last sample. */
    NtPlotOptions points = {.kind=NT_PLOT_SCATTER,.data=data,.count=1,.domain={.x={.min=0,.max=1},.y={.min=0,.max=1}},
        .sampling=NT_SAMPLE_BRAILLE,.foreground=red,.background=clear_ink};
    data[0].point = (NtPoint){.9,1};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_plot_mount(tree,root,display,&points,&plot) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OK);
    glyph(tree,3,0,"⠈");
    points.sample_centers = true;
    CHECK(nt_plot_set(tree,plot,&points) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OK);
    glyph(tree,3,0,"⠁");
    data[0].point = (NtPoint){3.0/7,2.0/3};
    points.marker = NT_PLOT_MARK_PLUS;
    CHECK(nt_plot_set(tree,plot,&points) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OK);
    glyph(tree,1,0,"⠺");                           /* the centre, the left arm and both vertical arms */
    glyph(tree,2,0,"⠂");
    points.marker = (NtPlotMarker)7;
    CHECK(nt_plot_set(tree,plot,&points) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);

    /* Seven-segment digits fill the box and take their ink from a callback. */
    NtNodeId digits;
    unsigned calls = 0;
    NtDigitsOptions number = {.value=7,.foreground=red,.background=clear_ink,.face=NT_DIGITS_SEGMENTS,
        .minimum_digits=2,.sampling=NT_SAMPLE_BRAILLE,.ink={.color=hue_by_slot,.user=&calls,.repaint_us=100}};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_digits_mount(tree,root,display,&number,&digits) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,0,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_next_update(tree).scheduled && nt_tree_next_update(tree).at == 100);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,3}) == NT_RESULT_OK);
    CHECK(calls == 9);                             /* six segments of zero and three of seven */
    /* Two digits of three cells, one clear cell between them. */
    row(tree,0,(const char *const[]){"⣤","⠛","⣤","","","⠛","⣤",""},8);
    row(tree,1,(const char *const[]){"⠛","","⠛","","","","⠛",""},8);
    row(tree,2,(const char *const[]){"⠛","⣤","⠛","","","","⠛",""},8);
    CHECK(same_rgb(cell(tree,0,0).style.foreground,255,0,0) && same_rgb(cell(tree,6,2).style.foreground,0,0,255));
    CHECK(nt_tree_tick(tree,100,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,3}) == NT_RESULT_OK);
    CHECK(same_rgb(cell(tree,0,0).style.foreground,255,200,0));
    /* A wider stroke, a taller box and reduced motion. */
    number.stroke = 4;
    CHECK(nt_digits_set(tree,digits,&number) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,200,NT_MOTION_REDUCED) == NT_RESULT_OK);
    CHECK(!nt_tree_next_update(tree).scheduled);
    CHECK(nt_tree_publish(tree,(NtCellSize){16,6}) == NT_RESULT_OK);
    glyph(tree,2,0,"⣿");
    glyph(tree,0,1,"⣿");
    glyph(tree,2,2,"");
    /* The strokes face takes a caller glyph, and zero padding widens it. */
    number = (NtDigitsOptions){.value=7,.foreground=red,.background=clear_ink,.minimum_digits=2,
        .glyph=nt_glyph_text("▓")};
    CHECK(nt_digits_set(tree,digits,&number) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,5}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"▓","▓","▓","","▓","▓","▓",""},8);
    row(tree,1,(const char *const[]){"▓","","▓","","","","▓",""},8);
    number.face = (NtDigitsFace)5;
    CHECK(nt_digits_set(tree,digits,&number) == NT_RESULT_INVALID_ARGUMENT);
    number.face = NT_DIGITS_STROKES;
    number.minimum_digits = 20;
    CHECK(nt_digits_set(tree,digits,&number) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
    puts("charts and digits: bar slots, grow, pie start and sweep, sample centers, plus marks, segments");
}

typedef struct Hook { unsigned glyphs, before, after; bool drop, fail; } Hook;

static NtResult hook_glyph(void *user, NtPaintCell *cell, bool *keep)
{
    Hook *hook = user;
    ++hook->glyphs;
    if (hook->fail) return NT_RESULT_OUT_OF_RANGE;
    if (hook->drop && cell->lead.x == 1) *keep = false;
    /* Recolor by position and time, and swap the last cell's glyph. */
    cell->style.foreground.red = (uint8_t)(cell->lead.x * 10 + cell->now);
    if ((uint32_t)cell->lead.x + 1 == cell->assigned.columns) cell->glyph = (NtByteView){"»",2};
    return NT_RESULT_OK;
}

static NtResult hook_before(void *user, NtPaintContext *paint, NtCellSize assigned)
{
    ++((Hook *)user)->before;
    return nt_paint_fill(paint,(NtCellRect){{0,0},assigned},(NtRgba){9,9,9,255});
}

static NtResult hook_after(void *user, NtPaintContext *paint, NtCellSize assigned)
{
    ++((Hook *)user)->after;
    (void)assigned;
    return nt_paint_glyph(paint,(NtCellPoint){0,0},(NtByteView){"*",1},1,ink);
}

typedef struct TextHook { char seen[64]; unsigned count, fills; } TextHook;

/* Upper-case each letter, tint it by column, and move the last one over the space. */
static NtResult text_glyph(void *user, NtPaintCell *cell, bool *keep)
{
    TextHook *hook = user;
    static char upper[64][2];
    (void)keep;
    if (cell->glyph.count == 1 && hook->count < sizeof(hook->seen)) {
        const char letter = cell->glyph.data[0];
        hook->seen[hook->count] = letter;
        if (letter >= 'a' && letter <= 'z') {
            upper[hook->count][0] = (char)(letter - 32);
            cell->glyph = (NtByteView){upper[hook->count],1};
        }
        if (letter == '!') cell->lead.x = 2;
    }
    ++hook->count;
    cell->style.foreground = (NtRgba){(uint8_t)(cell->lead.x * 20),0,0,255};
    return NT_RESULT_OK;
}

static NtResult text_fill(void *user, NtPaintFill *fill, bool *keep)
{
    TextHook *hook = user;
    ++hook->fills;
    (void)keep;
    fill->color = (NtRgba){0,0,77,255};
    fill->bounds.size.columns = fill->assigned.columns - 1;
    return NT_RESULT_OK;
}

/* The per-glyph callback is offered text that a component draws through a
 * text layout, and the fill callback is offered its background. */
static void hook_text(void)
{
    NtTree *tree;
    NtNodeId label, panel;
    TextHook state = {{0},0,0};
    const NtPaintHook hook = {.glyph=text_glyph,.fill=text_fill,.user=&state};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    const NtLabelStyle style = {.width={.ambiguous=NT_WIDTH_ONE,.emoji=NT_WIDTH_TWO},.tab_stop=8,.color=ink};
    const NtLabelOptions text = {.text={"ab c!",5},.style=style};
    CHECK(nt_panel_mount(tree,root,display,&(NtPanelOptions){.fill={5,5,5,255},
          .padding={.top=1}},&panel) == NT_RESULT_OK);
    CHECK(nt_label_mount(tree,panel,display,&text,&label) == NT_RESULT_OK);
    CHECK(nt_tree_set_paint_hook(tree,label,&hook) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){6,2}) == NT_RESULT_OK);
    CHECK(state.count >= 4 && !memcmp(state.seen,"ab",2) && strchr(state.seen,'c') && strchr(state.seen,'!'));
    row(tree,1,(const char *const[]){"A","B","!","C","",""},6);
    CHECK(cell(tree,1,1).style.foreground.red == 20 && cell(tree,3,1).style.foreground.red == 60);

    /* The same hook on the panel recolors its fill and leaves the label alone. */
    state = (TextHook){{0},0,0};
    CHECK(nt_tree_set_paint_hook(tree,label,NULL) == NT_RESULT_OK);
    CHECK(nt_tree_set_paint_hook(tree,panel,&hook) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){6,2}) == NT_RESULT_OK);
    CHECK(state.fills == 1 && !state.count);
    CHECK(cell(tree,0,0).style.background.blue == 77 && cell(tree,5,0).style.background.blue != 77);
    row(tree,1,(const char *const[]){"a","b"," ","c","!",""},6);
    nt_tree_destroy(tree);
    puts("paint hook: label text glyphs and panel fills are offered to the callbacks");
}

static NtResult tap_recolor(void *user, NtSurfaceGlyph *glyph, bool *keep)
{
    ++*(unsigned *)user;
    (void)keep;
    glyph->style.foreground.red = (uint8_t)(100 + glyph->position.x);
    return NT_RESULT_OK;
}

/* A tap on a plain surface view, away from any tree: positions are relative
 * to its origin, child views inherit it, and an unusable origin is refused. */
static void surface_tap(void)
{
    NtFrame *frame;
    NtSurfaceView view, child;
    unsigned seen = 0;
    NtSurfaceTap tap = {.glyph=tap_recolor,.user=&seen,.origin={2,0}};
    CHECK(nt_frame_create(NULL,(NtCellSize){8,2},&frame) == NT_RESULT_OK);
    CHECK(nt_surface_root(frame,&view) == NT_RESULT_OK);
    view.tap = &tap;
    CHECK(nt_surface_glyph(&view,(NtCellPoint){5,0},(NtByteView){"a",1},1,ink,0) == NT_RESULT_OK);
    NtCellView seen_cell;
    CHECK(nt_frame_cell(frame,(NtCellPoint){5,0},&seen_cell) == NT_RESULT_OK);
    CHECK(seen == 1 && seen_cell.style.foreground.red == 103);
    CHECK(nt_surface_child(&view,(NtCellRect){{4,1},{4,1}},NULL,&child) == NT_RESULT_OK);
    CHECK(child.tap == &tap);
    CHECK(nt_surface_glyph(&child,(NtCellPoint){1,0},(NtByteView){"b",1},1,ink,0) == NT_RESULT_OK);
    CHECK(nt_frame_cell(frame,(NtCellPoint){5,1},&seen_cell) == NT_RESULT_OK);
    CHECK(seen == 2 && seen_cell.style.foreground.red == 103);
    tap.origin.x = INT32_MIN;
    CHECK(nt_surface_glyph(&view,(NtCellPoint){0,0},(NtByteView){"c",1},1,ink,0) == NT_RESULT_OUT_OF_RANGE);
    tap.glyph = NULL;
    CHECK(nt_surface_glyph(&view,(NtCellPoint){0,0},(NtByteView){"c",1},1,ink,0) == NT_RESULT_OK);
    CHECK(seen == 2);
    nt_frame_destroy(frame);
    puts("surface tap: origin-relative positions, inherited by child views, bad origin refused");
}

typedef struct Reduce { NtPaletteView palette; unsigned calls; bool fail_last; unsigned limit; } Reduce;

static NtResult reduce_color(void *user, const NtFrameColor *color, NtRgba *out)
{
    Reduce *reduce = user;
    if (reduce->fail_last && ++reduce->calls == reduce->limit) return NT_RESULT_OUT_OF_RANGE;
    size_t index;
    const NtResult result = nt_palette_nearest_encoded(reduce->palette,color->color,&index);
    if (result != NT_RESULT_OK) return result;
    *out = reduce->palette.colors[index];
    out->alpha = color->color.alpha;
    return NT_RESULT_OK;
}

static NtResult reduce_frame(void *user, NtFrame *frame, NtTimeUs now, NtMotionPolicy motion)
{
    (void)now; (void)motion;
    return nt_frame_map_colors(frame,reduce_color,user);
}

/* A post-process sees the whole painted frame before it is published. */
static void post_process(void)
{
    static const NtRgba three[] = {{0,0,0,255},{255,255,255,255},{255,0,0,255}};
    Reduce reduce = {{.colors=three,.count=3},0,false,0};
    size_t index;
    /* Encoded distance, lowest index on ties: (128,128,128) is as far from black as from white. */
    CHECK(nt_palette_nearest_encoded(reduce.palette,(NtRgba){200,30,30,255},&index) == NT_RESULT_OK && index == 2);
    CHECK(nt_palette_nearest_encoded((NtPaletteView){.colors=three,.count=2},(NtRgba){128,128,128,0},&index) == NT_RESULT_OK && index == 1);
    CHECK(nt_palette_nearest_encoded((NtPaletteView){.colors=three,.count=2},(NtRgba){127,127,127,255},&index) == NT_RESULT_OK && index == 0);
    CHECK(nt_palette_nearest_encoded((NtPaletteView){.colors=NULL,.count=0},(NtRgba){0},&index) == NT_RESULT_INVALID_ARGUMENT);

    NtTree *tree;
    NtNodeId panel, label;
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    const NtLabelStyle style = {.width={.ambiguous=NT_WIDTH_ONE,.emoji=NT_WIDTH_TWO},.tab_stop=8,.color={.foreground={230,40,20,255},.background={0}}};
    CHECK(nt_panel_mount(tree,root,display,&(NtPanelOptions){.fill={20,10,30,255}},&panel) == NT_RESULT_OK);
    CHECK(nt_label_mount(tree,panel,display,&(NtLabelOptions){.text={"hi",2},.style=style},&label) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OK);
    CHECK(cell(tree,0,0).style.foreground.red == 230 && cell(tree,3,0).style.background.blue == 30);
    CHECK(nt_tree_set_post_process(tree,reduce_frame,&reduce) == NT_RESULT_OK);
    CHECK(nt_tree_pending(tree) == NT_INVALIDATE_PAINT);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OK);
    glyph(tree,0,0,"h");
    CHECK(cell(tree,0,0).style.foreground.red == 255 && cell(tree,0,0).style.foreground.green == 0);
    CHECK(cell(tree,3,0).style.background.red == 0 && cell(tree,3,0).style.background.blue == 0);
    /* A failing pass fails the publish and keeps the last frame; a failing
     * colour map changes nothing in its frame. */
    reduce = (Reduce){{.colors=three,.count=2},0,true,3};
    CHECK(nt_tree_invalidate(tree,panel,NT_INVALIDATE_PAINT) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OUT_OF_RANGE);
    CHECK(cell(tree,0,0).style.foreground.red == 255 && cell(tree,0,0).style.foreground.green == 0);
    NtFrame *frame;
    CHECK(nt_frame_create(NULL,(NtCellSize){2,1},&frame) == NT_RESULT_OK);
    CHECK(nt_frame_set_glyph(frame,(NtCellPoint){0,0},(NtByteView){"a",1},1,(NtCellStyle){.foreground={200,200,200,255},.background={9,9,9,255}},0) == NT_RESULT_OK);
    reduce = (Reduce){{.colors=three,.count=3},0,true,2};
    CHECK(nt_frame_map_colors(frame,reduce_color,&reduce) == NT_RESULT_OUT_OF_RANGE);
    NtCellView view;
    CHECK(nt_frame_cell(frame,(NtCellPoint){0,0},&view) == NT_RESULT_OK && view.style.foreground.red == 200 &&
          view.style.background.red == 9);
    reduce.fail_last = false;
    CHECK(nt_frame_map_colors(frame,reduce_color,&reduce) == NT_RESULT_OK);
    CHECK(nt_frame_cell(frame,(NtCellPoint){0,0},&view) == NT_RESULT_OK && view.style.foreground.red == 255 &&
          view.style.background.red == 0);
    CHECK(nt_frame_map_colors(frame,NULL,NULL) == NT_RESULT_INVALID_ARGUMENT);
    nt_frame_destroy(frame);
    CHECK(nt_tree_set_post_process(tree,NULL,NULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OK);
    CHECK(cell(tree,0,0).style.foreground.red == 230);
    nt_tree_destroy(tree);
    puts("post-process: palette reduction of a published frame, failure keeps the last frame");
}

static void paint_hook(void)
{
    NtTree *tree;
    NtNodeId rule;
    Hook state = {0};
    NtPaintHook hook = {.glyph=hook_glyph,.user=&state};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_rule_mount(tree,root,display,(NtRuleOptions){.color=ink},&rule) == NT_RESULT_OK);
    CHECK(nt_tree_set_paint_hook(tree,rule,&hook) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,3,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(!nt_tree_next_update(tree).scheduled);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OK);
    CHECK(state.glyphs == 4);
    row(tree,0,(const char *const[]){"─","─","─","»"},4);
    CHECK(cell(tree,2,0).style.foreground.red == 23);

    /* Drop one glyph, paint beneath and above, and repaint on a cadence. */
    state = (Hook){.drop=true};
    hook.before = hook_before;
    hook.after = hook_after;
    hook.repaint_us = 100;
    CHECK(nt_tree_set_paint_hook(tree,rule,&hook) == NT_RESULT_OK);
    CHECK(nt_tree_next_update(tree).scheduled && nt_tree_next_update(tree).at == 3);
    CHECK(nt_tree_tick(tree,3,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_next_update(tree).scheduled && nt_tree_next_update(tree).at == 103);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OK);
    CHECK(state.before == 1 && state.after == 1 && state.glyphs == 4);
    row(tree,0,(const char *const[]){"*","","─","»"},4);
    CHECK(cell(tree,1,0).style.background.red == 9);
    CHECK(nt_tree_pending(tree) == NT_INVALIDATE_NONE);
    CHECK(nt_tree_tick(tree,103,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_pending(tree) == NT_INVALIDATE_PAINT);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OK);
    CHECK(cell(tree,2,0).style.foreground.red == 123);
    CHECK(nt_tree_tick(tree,203,NT_MOTION_REDUCED) == NT_RESULT_OK);
    CHECK(!nt_tree_next_update(tree).scheduled);
    CHECK(nt_tree_tick(tree,204,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_next_update(tree).scheduled && nt_tree_next_update(tree).at == 204);

    /* Replace the component's own paint, then fail a frame and keep the last one. */
    state = (Hook){0};
    hook.replace = true;
    hook.repaint_us = 0;
    CHECK(nt_tree_set_paint_hook(tree,rule,&hook) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OK);
    CHECK(!state.glyphs && state.before == 1 && state.after == 1);
    row(tree,0,(const char *const[]){"*","","",""},4);
    hook.replace = false;
    state.fail = true;
    CHECK(nt_tree_set_paint_hook(tree,rule,&hook) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OUT_OF_RANGE);
    row(tree,0,(const char *const[]){"*","","",""},4);

    CHECK(nt_tree_set_paint_hook(tree,rule,NULL) == NT_RESULT_OK);
    CHECK(!nt_tree_next_update(tree).scheduled);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,1}) == NT_RESULT_OK);
    row(tree,0,(const char *const[]){"─","─","─","─"},4);
    CHECK(nt_tree_set_paint_hook(NULL,rule,&hook) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_tree_set_paint_hook(tree,root,&hook) != NT_RESULT_OK);
    nt_tree_destroy(tree);
    puts("paint hook: restyle, drop, underlay, overlay, replace, cadence, reduced motion and failure");
    hook_text();
    surface_tap();
    post_process();
}

typedef struct Written { char bytes[256]; size_t count; } Written;

static NtResult collect(void *context, NtByteView bytes)
{
    Written *w = context;
    CHECK(w->count + bytes.count < sizeof w->bytes);
    memcpy(w->bytes + w->count,bytes.data,bytes.count);
    w->count += bytes.count;
    w->bytes[w->count] = 0;
    return NT_RESULT_OK;
}

/* A lone combining mark is a cell's glyph as given. The presenter writes
 * it on a dotted circle; a prompt stores it bare only when asked to. */
static void lone_marks(void)
{
    NtTree *tree;
    NtNodeId cursor;
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_cursor_mount(tree,root,display,(NtCursorOptions){.style=ink,.visible=true,.glyph=nt_glyph_text("\xcc\x81")},&cursor)
          == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){3,1}) == NT_RESULT_OK);
    glyph(tree,0,0,"\xcc\x81");
    Written plain = {.count = 0};
    NtAnsiPresenter presenter = {.capabilities = {.color=NT_COLOR_TRUECOLOR,.interactive=false,.utf8=true,.half_blocks=true,.braille=true,
                                                  .width={NT_WIDTH_ONE,NT_WIDTH_TWO}},
                                 .matte={0,0,0,255},.write=collect,.write_context=&plain};
    CHECK(nt_ansi_present(&presenter,nt_tree_frame(tree),0) == NT_RESULT_OK);
    CHECK(!strcmp(plain.bytes,"\xe2\x97\x8c\xcc\x81  \n"));
    presenter.capabilities.utf8 = false;
    plain.count = 0;
    CHECK(nt_ansi_present(&presenter,nt_tree_frame(tree),0) == NT_RESULT_OK && !strcmp(plain.bytes,"?  \n"));
    nt_tree_destroy(tree);

    for (int bare = 0; bare < 2; bare++) {
        NtEditor *editor;
        NtNodeId prompt;
        CHECK(nt_editor_create(NULL,(NtByteView){"e\xcc\x81",3},NULL,&editor) == NT_RESULT_OK);
        CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
        NtPromptOptions options = nt_prompt_options_default();
        options.editor = editor;
        options.unit = NT_PROMPT_SCALAR;
        options.bare_marks = bare;
        CHECK(nt_prompt_mount(tree,root,display,&options,&prompt) == NT_RESULT_OK);
        CHECK(nt_tree_publish(tree,(NtCellSize){6,1}) == NT_RESULT_OK);
        int found = 0;
        for (int32_t x = 0; x < 6; x++) {
            const NtCellView view = cell(tree,x,0);
            if (bare && view.glyph.count == 2 && !memcmp(view.glyph.data,"\xcc\x81",2)) found++;
            if (!bare && view.glyph.count == 5 && !memcmp(view.glyph.data,"\xe2\x97\x8c\xcc\x81",5)) found++;
        }
        CHECK(found == 1);
        nt_tree_destroy(tree);
        nt_editor_destroy(editor);
    }
    puts("lone marks: stored as given, presented on a dotted circle, bare in a scalar prompt on request");
}

int main(void)
{
    glyph_values();
    lone_marks();
    progress();
    scrollbar_cursor_wait();
    rule_and_frame();
    control_marks();
    sample_averages();
    charts();
    paint_hook();
    return 0;
}
