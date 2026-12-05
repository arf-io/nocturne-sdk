#include <nocturne/modal_edit.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"modal consumer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)
#define TEXT(s) ((NtByteView){(s),sizeof(s)-1})

enum { NORMAL = 1, INSERT, LINE };
#define K(k) {.key=(uint32_t)(k),.modifiers=0}
static const NtModalBinding normal[] = {
    {.chord=K('h'),.action=NT_MODAL_MOVE,.value=NT_MODAL_CHAR_PREVIOUS,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K('l'),.action=NT_MODAL_MOVE,.value=NT_MODAL_CHAR_NEXT,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K('w'),.action=NT_MODAL_MOVE,.value=NT_MODAL_WORD_NEXT,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K('e'),.action=NT_MODAL_MOVE,.value=NT_MODAL_WORD_END,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K('j'),.action=NT_MODAL_MOVE,.value=NT_MODAL_ROW_DOWN,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K('0'),.action=NT_MODAL_MOVE,.value=NT_MODAL_LINE_START,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K(NT_KEY_LEFT),.action=NT_MODAL_MOVE,.value=NT_MODAL_CHAR_PREVIOUS,.big=false,.extend=false,.collapse=true,.not_after_operator=true,.next_mode=0},
    {.chord=K('i'),.action=NT_MODAL_ENTER,.value=0,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=INSERT},
    {.chord=K('x'),.action=NT_MODAL_COMMAND,.value=NT_MODAL_DELETE_UNDER,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K('d'),.action=NT_MODAL_OPERATOR,.value=NT_MODAL_DELETE,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K('c'),.action=NT_MODAL_OPERATOR,.value=NT_MODAL_CHANGE,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=INSERT},
    {.chord=K('y'),.action=NT_MODAL_OPERATOR,.value=NT_MODAL_YANK,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K('p'),.action=NT_MODAL_COMMAND,.value=NT_MODAL_PUT_AFTER,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K('P'),.action=NT_MODAL_COMMAND,.value=NT_MODAL_PUT_BEFORE,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K('u'),.action=NT_MODAL_COMMAND,.value=NT_MODAL_UNDO,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K('r'),.action=NT_MODAL_COMMAND,.value=NT_MODAL_REDO,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K('.'),.action=NT_MODAL_COMMAND,.value=NT_MODAL_REPEAT,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K('n'),.action=NT_MODAL_COMMAND,.value=NT_MODAL_SEARCH_NEXT,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K('"'),.action=NT_MODAL_REGISTER,.value=0,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
    {.chord=K(':'),.action=NT_MODAL_COMMAND_LINE,.value=0,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=LINE},
    {.chord=K('/'),.action=NT_MODAL_COMMAND_LINE,.value=0,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=LINE},
    {.chord=K(NT_KEY_ESCAPE),.action=NT_MODAL_COMMAND,.value=NT_MODAL_ESCAPE,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
};
static const NtModalBinding insert[] = {
    {.chord=K(NT_KEY_ESCAPE),.action=NT_MODAL_COMMAND,.value=NT_MODAL_ESCAPE,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=NORMAL},
    {.chord=K(NT_KEY_ENTER),.action=NT_MODAL_COMMAND,.value=NT_MODAL_INSERT_NEWLINE,.big=false,.extend=false,.collapse=false,.not_after_operator=false,.next_mode=0},
};

static NtEditor *editor;
static NtModalEditor *modal;
static int executed;

static NtResult execute(void *user, NtModalEditor *m, NtByteView line)
{
    (void)user;
    ++executed;
    return line.count == 3 && !memcmp(line.data,":hi",3) ? nt_modal_editor_set_message(m,TEXT("hello")) : NT_RESULT_OK;
}

/* Rows are hard lines here: the same column on the next line. */
static NtResult rows(void *user, size_t caret, int direction, size_t *out)
{
    (void)user;
    const NtByteView t = nt_text_bytes(nt_editor_text(editor));
    size_t start = caret;
    while (start && t.data[start - 1] != '\n') --start;
    size_t next = caret;
    while (next < t.count && t.data[next] != '\n') ++next;
    if (direction < 0 || next == t.count) { *out = caret; return NT_RESULT_OK; }
    const size_t column = caret - start;
    size_t at = next + 1;
    for (size_t i = 0; i < column && at < t.count && t.data[at] != '\n'; ++i) ++at;
    *out = at;
    return NT_RESULT_OK;
}

static NtResult key(uint32_t k)
{
    const NtEvent e = {.kind = NT_EVENT_KEY, .data.key = {.key=k,.modifiers=0,.state=NT_KEY_PRESS}};
    const NtModalView view = {.row=rows,.user=NULL};
    bool handled;
    return nt_modal_editor_input(modal,&e,&view,&handled);
}
static void keys(const char *s) { for (; *s; ++s) CHECK(key((unsigned char)*s) == NT_RESULT_OK); }
static bool text_is(const char *s)
{
    const NtByteView t = nt_text_bytes(nt_editor_text(editor));
    return t.count == strlen(s) && !memcmp(t.data,s,t.count);
}
static size_t caret(void) { return nt_editor_selection(editor).active.offset; }
static void reset(const char *s, size_t at)
{
    NtEditorSelection sel = nt_editor_selection(editor);
    sel.anchor.offset = 0;
    sel.active.offset = nt_text_bytes(nt_editor_text(editor)).count;
    CHECK(nt_editor_set_selection(editor,sel) == NT_RESULT_OK);
    CHECK(nt_editor_replace_selection(editor,(NtByteView){s,strlen(s)}) == NT_RESULT_OK);
    sel = nt_editor_selection(editor);
    sel.anchor.offset = sel.active.offset = at;
    CHECK(nt_editor_set_selection(editor,sel) == NT_RESULT_OK);
    CHECK(nt_modal_editor_set_mode(modal,0) == NT_RESULT_OK);
}

int main(void)
{
    /* nt_editor_replace leaves the given caret; undo restores the one before. */
    CHECK(nt_editor_create(NULL,TEXT("abc def"),NULL,&editor) == NT_RESULT_OK);
    CHECK(nt_editor_set_undo_limit(editor,64) == NT_RESULT_OK);
    NtEditorSelection at2 = nt_editor_selection(editor);
    at2.anchor.offset = at2.active.offset = 2;
    CHECK(nt_editor_set_selection(editor,at2) == NT_RESULT_OK);
    NtEditorSelection after = at2;
    after.anchor.offset = after.active.offset = 4;
    CHECK(nt_editor_replace(editor,(NtByteSpan){4,7},TEXT("XYZW"),after) == NT_RESULT_OK);
    CHECK(text_is("abc XYZW") && caret() == 4);
    bool changed;
    CHECK(nt_editor_undo(editor,&changed) == NT_RESULT_OK && changed && text_is("abc def") && caret() == 2);
    CHECK(nt_editor_replace(editor,(NtByteSpan){5,2},TEXT(""),after) == NT_RESULT_INVALID_ARGUMENT);

    const NtModalMode empty_mode = {0};
    const NtModalOptions unbound = {.modes=&empty_mode,.mode_count=1};
    CHECK(nt_modal_editor_create(NULL,editor,&unbound,&modal) == NT_RESULT_OK);
    CHECK(nt_modal_editor_mode_record(modal,0)->bindings == NULL);
    nt_modal_editor_destroy(modal);

    const NtModalMode modes[] = {
        {.label=TEXT("NORMAL"),.bindings=normal,.count=sizeof(normal)/sizeof(*normal),.inserts=false,.counts=true,.registers=true,.command_line=false,.return_mode=0,.own_caret=false,.caret={0}},
        {.label=TEXT("INSERT"),.bindings=insert,.count=sizeof(insert)/sizeof(*insert),.inserts=true,.counts=false,.registers=false,.command_line=false,.return_mode=0,.own_caret=false,.caret={0}},
        {.label=TEXT("LINE"),.bindings=NULL,.count=0,.inserts=false,.counts=false,.registers=false,.command_line=true,.return_mode=NORMAL,.own_caret=false,.caret={0}},
    };
    const NtModalOptions options = {.modes=modes,.mode_count=3,.initial_mode=0,.count_limit=99,.unnamed_register='"',.discard_register='_',.search_prefix='/',.word_class=NULL,.word_user=NULL,.execute=execute,.execute_user=NULL,.not_found=TEXT("Pattern not found")};
    CHECK(nt_modal_editor_create(NULL,editor,&options,&modal) == NT_RESULT_OK);
    CHECK(nt_modal_editor_mode(modal) == 0 && nt_modal_editor_mode_record(modal,1)->inserts);

    /* Counts, word motions and an operator over a motion. */
    reset("one two three four",0);
    keys("2w");
    CHECK(caret() == 8);
    keys("d2w");
    CHECK(text_is("one two ") && caret() == 8);
    keys("u");
    CHECK(text_is("one two three four") && caret() == 8);
    keys("r");
    CHECK(text_is("one two "));
    keys("u");
    /* Change over a word stops at its end and enters insert mode. */
    reset("one two",0);
    keys("cw");
    CHECK(text_is(" two") && nt_modal_editor_mode(modal) == 1);
    keys("ON");
    CHECK(text_is("ON two"));
    CHECK(key(NT_KEY_ESCAPE) == NT_RESULT_OK && nt_modal_editor_mode(modal) == 0);

    /* Linewise delete and put, named registers with append, discard. */
    reset("a\nb\nc",0);
    keys("dd");
    CHECK(text_is("b\nc"));
    NtByteView reg;
    bool linewise;
    CHECK(nt_modal_editor_register(modal,'"',&reg,&linewise) == NT_RESULT_OK && linewise && reg.count == 2);
    keys("p");
    CHECK(text_is("b\na\nc") && caret() == 2);
    reset("xy zw",0);
    keys("\"ayw");
    keys("w\"Aye");
    CHECK(nt_modal_editor_register(modal,'a',&reg,&linewise) == NT_RESULT_OK && reg.count == 5 && !memcmp(reg.data,"xy zw",5));
    keys("\"_x");
    CHECK(nt_modal_editor_register(modal,'"',&reg,NULL) == NT_RESULT_OK && reg.count == 5);

    /* x with a count, then repeat; a rejected key keeps the pending count. */
    reset("abcdef",0);
    keys("2x");
    CHECK(text_is("cdef"));
    keys(".");
    CHECK(text_is("ef"));
    keys("3");
    CHECK(key('Q') == NT_RESULT_UNSUPPORTED_CAPABILITY);
    CHECK(nt_modal_editor_pending(modal).count == 3);
    keys("9");
    CHECK(key('9') == NT_RESULT_OUT_OF_RANGE && nt_modal_editor_pending(modal).count == 39);
    CHECK(key(NT_KEY_ESCAPE) == NT_RESULT_OK && nt_modal_editor_pending(modal).count == 0);
    /* An operator does not take an arrow; rows make it linewise. */
    reset("a1\nb2\nc3",0);
    keys("d");
    CHECK(key(NT_KEY_LEFT) == NT_RESULT_UNSUPPORTED_CAPABILITY && nt_modal_editor_pending(modal).operating);
    keys("j");
    CHECK(text_is("c3"));

    /* Command lines: execute with message; search wraps; failure message. */
    reset("cat dog cat",4);
    keys(":hi");
    CHECK(nt_modal_editor_mode(modal) == 2 && nt_modal_editor_command_line(modal).count == 3);
    CHECK(key(NT_KEY_ENTER) == NT_RESULT_OK && executed == 1 && nt_modal_editor_mode(modal) == 0);
    CHECK(nt_modal_editor_message(modal).count == 5);
    keys("/cat");
    CHECK(key(NT_KEY_ENTER) == NT_RESULT_OK && caret() == 8);
    keys("n");
    CHECK(caret() == 0);
    keys("/zz");
    CHECK(key(NT_KEY_ENTER) == NT_RESULT_OK && nt_modal_editor_message(modal).count == 17);

    /* Insert mode inserts text and paste; newline on Enter. */
    reset("",0);
    keys("i");
    const NtEvent paste = {.kind = NT_EVENT_PASTE, .data.text = TEXT("pasted")};
    bool handled;
    CHECK(nt_modal_editor_input(modal,&paste,NULL,&handled) == NT_RESULT_OK && handled);
    CHECK(key(NT_KEY_ENTER) == NT_RESULT_OK && text_is("pasted\n"));
    nt_modal_editor_destroy(modal);
    nt_editor_destroy(editor);
    puts("modal consumer: ok");
    return 0;
}
