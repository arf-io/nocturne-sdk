/* The pointer in a prompt: a press places the caret, Shift+press and a
 * drag extend the selection, and a press past the text lands at the end
 * of its row or of the document. */
#include <nocturne/editor.h>
#include <nocturne/prompt.h>

#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "prompt pointer consumer line %d: %s\n", __LINE__, #condition); \
    exit(EXIT_FAILURE); \
} } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static const NtCellSize SIZE = {20, 3};

static void send(NtTree *tree, NtEventKind kind, int32_t x, int32_t y, uint32_t modifiers)
{
    NtEvent event = {.kind = kind};
    event.data.pointer = (NtPointerInput){.id = 1, .position = {x, y}, .has_position = true,
                                          .button = kind == NT_EVENT_POINTER_MOVE ? 0 : NT_BUTTON_PRIMARY,
                                          .pressed = kind == NT_EVENT_POINTER_UP ? 0 : NT_BUTTON_PRIMARY, .modifiers = modifiers};
    NtDispatchResult routed;
    OK(nt_tree_dispatch(tree, &event, (NtByteView){0}, NULL, &routed));
    OK(nt_tree_publish(tree, SIZE));
}

static void click(NtTree *tree, int32_t x, int32_t y, uint32_t modifiers)
{
    send(tree, NT_EVENT_POINTER_DOWN, x, y, modifiers);
    send(tree, NT_EVENT_POINTER_UP, x, y, modifiers);
}

static bool at(NtEditor *editor, size_t anchor, size_t active)
{
    const NtEditorSelection s = nt_editor_selection(editor);
    return s.anchor.offset == anchor && s.active.offset == active;
}

int main(void)
{
    NtEditor *editor;
    NtTree *tree;
    NtNodeId prompt;
    /* Two rows: "hello" and "world!", offsets 0..5 and 6..12. */
    OK(nt_editor_create(NULL, (NtByteView){"hello\nworld!", 12}, NULL, &editor));
    OK(nt_tree_create(NULL, &tree));
    NtPromptOptions options = nt_prompt_options_default();
    options.editor = editor;
    options.flow = NT_PROMPT_GROW;
    options.min_rows = options.max_rows = 3;
    options.text.color = (NtRgba){220, 220, 220, 255};
    OK(nt_prompt_mount(tree, (NtNodeId){0}, (NtMountOptions){.enabled = true, .focusable = true, .hit_testable = true}, &options, &prompt));
    OK(nt_tree_tick(tree, 0, NT_MOTION_FULL));
    OK(nt_tree_publish(tree, SIZE));
    CHECK(at(editor, 0, 0));

    click(tree, 2, 0, 0);
    CHECK(at(editor, 2, 2));
    click(tree, 3, 1, 0);
    CHECK(at(editor, 9, 9));                    /* row 1, column 3: 'l' of world */
    click(tree, 15, 0, 0);
    CHECK(at(editor, 5, 5));                    /* past the row: its end, before the break */
    click(tree, 15, 1, 0);
    CHECK(at(editor, 12, 12));
    click(tree, 4, 2, 0);
    CHECK(at(editor, 12, 12));                  /* below the text: the document's end */

    /* Shift+press extends from the caret. */
    click(tree, 1, 0, 0);
    click(tree, 2, 1, NT_MOD_SHIFT);
    CHECK(at(editor, 1, 8));

    /* A drag selects from the press to the pointer, across rows and back. */
    send(tree, NT_EVENT_POINTER_DOWN, 0, 0, 0);
    CHECK(at(editor, 0, 0));
    send(tree, NT_EVENT_POINTER_MOVE, 3, 0, 0);
    CHECK(at(editor, 0, 3));
    send(tree, NT_EVENT_POINTER_MOVE, 2, 1, 0);
    CHECK(at(editor, 0, 8));
    send(tree, NT_EVENT_POINTER_MOVE, 1, 0, 0);
    CHECK(at(editor, 0, 1));
    send(tree, NT_EVENT_POINTER_UP, 1, 0, 0);
    CHECK(at(editor, 0, 1));
    /* A move with no button held changes nothing. */
    NtEvent hover = {.kind = NT_EVENT_POINTER_MOVE};
    hover.data.pointer = (NtPointerInput){.id = 1, .position = {4, 1}, .has_position = true};
    NtDispatchResult routed;
    OK(nt_tree_dispatch(tree, &hover, (NtByteView){0}, NULL, &routed));
    CHECK(at(editor, 0, 1));

    /* The selection is drawn where the pointer put it. */
    options.selection = (NtTint){.color = {250, 200, 40, 255}, .alpha = 1};
    OK(nt_prompt_set(tree, prompt, &options));
    send(tree, NT_EVENT_POINTER_DOWN, 1, 1, 0);
    send(tree, NT_EVENT_POINTER_MOVE, 4, 1, 0);
    send(tree, NT_EVENT_POINTER_UP, 4, 1, 0);
    CHECK(at(editor, 7, 10));
    NtCellView in, out;
    OK(nt_frame_cell(nt_tree_frame(tree), (NtCellPoint){2, 1}, &in));
    OK(nt_frame_cell(nt_tree_frame(tree), (NtCellPoint){5, 1}, &out));
    CHECK(in.style.background.red > 200 && in.style.background.blue < 100 && out.style.background.red < 200);

    nt_tree_destroy(tree);
    nt_editor_destroy(editor);
    puts("prompt pointer: press places the caret, shift and drag select, ends clamp");
    return 0;
}
