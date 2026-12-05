#include <nocturne/modal_edit.h>

#include "controls_internal.h"
#include "editor_internal.h"

#include <string.h>

enum { SLOTS = 26, LINE_LIMIT = 256, MESSAGE_LIMIT = 2048 };

typedef struct Buffer { char *bytes; size_t count, capacity; bool linewise; } Buffer;

/* The last repeatable deletion: a command, or delete over a motion. */
typedef struct Repeat {
    bool set, operator_kind;
    uint32_t command;
    NtModalBinding motion;
    bool own_key;              /* The operator's own key (linewise). */
    uint32_t count, name;
} Repeat;

struct NtModalEditor {
    NtAllocator allocator;
    NtEditor *editor;
    NtModalOptions options;
    NtModalMode *modes;
    NtModalBinding *bindings;
    size_t binding_total;
    uint32_t mode;
    uint32_t count;            /* Pending count. */
    bool operating;
    NtModalOperator op;
    NtKeyChord op_key;
    uint32_t op_count, op_next;
    bool naming;               /* A register prefix waits for its name. */
    uint32_t name;             /* Selected register scalar; zero: unnamed. */
    Buffer slots[SLOTS], unnamed, line, search, message;
    Repeat repeat;
    NtResult last;
    /* Undo returns to the caret before an edit, redo to the caret held when
     * that edit was undone: one caret per step in each direction. */
    size_t *back, *forward;
    size_t back_count, forward_count, history_capacity;
};

NT_DECLARE_ALIGNMENT(NtModalEditor);
NT_DECLARE_ALIGNMENT(NtModalMode);
NT_DECLARE_ALIGNMENT(NtModalBinding);

/* ---- The document as scalars ------------------------------------------ */

typedef struct Doc { NtAllocator allocator; uint32_t *g; size_t *off; size_t count, bytes; } Doc;
NT_DECLARE_ALIGNMENT(uint32_t);
NT_DECLARE_ALIGNMENT(size_t);

static void doc_free(Doc *d)
{
    if (d->g) nt_release(&d->allocator,d->g,(d->count + 1) * sizeof(uint32_t),NT_ALIGNMENT(uint32_t));
    if (d->off) nt_release(&d->allocator,d->off,(d->count + 1) * sizeof(size_t),NT_ALIGNMENT(size_t));
    d->g = NULL;
    d->off = NULL;
}

static NtResult doc_load(const NtModalEditor *m, Doc *d)
{
    const NtByteView bytes = nt_text_bytes(nt_editor_text(m->editor));
    size_t count = 0;
    NtResult r = nt_utf8_validate(bytes,&count);
    if (r != NT_RESULT_OK) return r;
    *d = (Doc){.allocator = m->allocator, .count = count, .bytes = bytes.count};
    d->g = nt_allocate(&d->allocator,(count + 1) * sizeof(uint32_t),NT_ALIGNMENT(uint32_t));
    d->off = nt_allocate(&d->allocator,(count + 1) * sizeof(size_t),NT_ALIGNMENT(size_t));
    if (!d->g || !d->off) { doc_free(d); return NT_RESULT_ALLOCATION_FAILED; }
    size_t at = 0;
    for (size_t i = 0; i < count; ++i) {
        d->off[i] = at;
        r = nt_utf8_decode(bytes,&at,&d->g[i]);
        if (r != NT_RESULT_OK) { doc_free(d); return r; }
    }
    d->off[count] = bytes.count;
    d->g[count] = 0;
    return NT_RESULT_OK;
}

static size_t scalar_at(const Doc *d, size_t offset)
{
    size_t i = 0;
    while (i < d->count && d->off[i] < offset) ++i;
    return i;
}

static size_t caret_of(const NtModalEditor *m, const Doc *d)
{
    return scalar_at(d,nt_editor_selection(m->editor).active.offset);
}

/* A collapsed selection has no anchor. */
static bool selected(const NtModalEditor *m, const Doc *d, size_t *first, size_t *last)
{
    const NtEditorSelection s = nt_editor_selection(m->editor);
    if (s.anchor.offset == s.active.offset) return false;
    const size_t a = scalar_at(d,s.anchor.offset), b = scalar_at(d,s.active.offset);
    *first = a < b ? a : b;
    *last = a < b ? b : a;
    return true;
}

static NtResult set_caret(NtModalEditor *m, const Doc *d, size_t caret, bool keep_anchor)
{
    NtEditorSelection s = nt_editor_selection(m->editor);
    s.active.offset = d->off[caret > d->count ? d->count : caret];
    s.active.affinity = s.active.offset ? NT_CARET_TRAILING : NT_CARET_LEADING;
    if (!keep_anchor) s.anchor = s.active;
    return nt_editor_set_selection(m->editor,s);
}

static bool line_end_scalar(uint32_t g) { return g == '\n' || g == '\r'; }

static NtResult history_push(NtModalEditor *m, size_t **stack, size_t *count, size_t value)
{
    if (*count == m->history_capacity) {
        const size_t capacity = m->history_capacity ? 2 * m->history_capacity : 64;
        size_t *grown[2] = {nt_allocate(&m->allocator,capacity * sizeof(size_t),NT_ALIGNMENT(size_t)),
                            nt_allocate(&m->allocator,capacity * sizeof(size_t),NT_ALIGNMENT(size_t))};
        if (!grown[0] || !grown[1]) {
            for (int i = 0; i < 2; ++i) if (grown[i]) nt_release(&m->allocator,grown[i],capacity * sizeof(size_t),NT_ALIGNMENT(size_t));
            return NT_RESULT_ALLOCATION_FAILED;
        }
        if (m->back_count) memcpy(grown[0],m->back,m->back_count * sizeof(size_t));
        if (m->forward_count) memcpy(grown[1],m->forward,m->forward_count * sizeof(size_t));
        if (m->back) nt_release(&m->allocator,m->back,m->history_capacity * sizeof(size_t),NT_ALIGNMENT(size_t));
        if (m->forward) nt_release(&m->allocator,m->forward,m->history_capacity * sizeof(size_t),NT_ALIGNMENT(size_t));
        const bool backward = *stack == m->back;
        m->back = grown[0];
        m->forward = grown[1];
        m->history_capacity = capacity;
        *stack = backward ? m->back : m->forward;
    }
    (*stack)[(*count)++] = value;
    return NT_RESULT_OK;
}

/* Replace scalars [a, b) with bytes holding n scalars and leave the caret
 * at scalar k of the edited document. Undo returns to the caret before. */
static NtResult edit(NtModalEditor *m, const Doc *d, size_t caret_before, size_t a, size_t b, NtByteView bytes,
                     size_t n, size_t k)
{
    NtResult r = set_caret(m,d,caret_before,false);
    if (r != NT_RESULT_OK) return r;
    size_t offset;
    if (k <= a) offset = d->off[k];
    else if (k <= a + n) {
        offset = d->off[a];
        size_t at = 0;
        uint32_t scalar;
        for (size_t i = 0; i < k - a; ++i) nt_utf8_decode(bytes,&at,&scalar);
        offset += at;
    } else {
        const size_t source = b + (k - a - n);
        offset = d->off[a] + bytes.count + (d->off[source > d->count ? d->count : source] - d->off[b]);
    }
    const NtCaret caret = {.offset=offset,.affinity=offset ? NT_CARET_TRAILING : NT_CARET_LEADING};
    m->repeat.set = false;
    const uint64_t serial = nt_editor_change_serial(m->editor);
    r = nt_editor_replace(m->editor,(NtByteSpan){d->off[a],d->off[b]},bytes,(NtEditorSelection){.anchor=caret,.active=caret});
    if (r == NT_RESULT_OK && serial != nt_editor_change_serial(m->editor)) {
        r = history_push(m,&m->back,&m->back_count,d->off[caret_before > d->count ? d->count : caret_before]);
        m->forward_count = 0;
    }
    return r;
}

/* ---- Buffers and registers -------------------------------------------- */

static NtResult buffer_set(NtModalEditor *m, Buffer *buffer, NtByteView bytes, bool append)
{
    const size_t keep = append ? buffer->count : 0;
    if (keep + bytes.count > buffer->capacity) {
        size_t capacity = buffer->capacity ? buffer->capacity : 64;
        while (capacity < keep + bytes.count) capacity *= 2;
        char *grown = nt_allocate(&m->allocator,capacity,1);
        if (!grown) return NT_RESULT_ALLOCATION_FAILED;
        if (keep) memcpy(grown,buffer->bytes,keep);
        if (buffer->bytes) nt_release(&m->allocator,buffer->bytes,buffer->capacity,1);
        buffer->bytes = grown;
        buffer->capacity = capacity;
    }
    if (bytes.count) memmove(buffer->bytes + keep,bytes.data,bytes.count);
    buffer->count = keep + bytes.count;
    return NT_RESULT_OK;
}

static void cancel_register(NtModalEditor *m) { m->naming = false; m->name = 0; }
static void cancel_pending(NtModalEditor *m) { m->count = 0; m->operating = false; cancel_register(m); }

static Buffer *slot_for(NtModalEditor *m, uint32_t name)
{
    const uint32_t lower = name >= 'A' && name <= 'Z' ? name + 32 : name;
    return lower >= 'a' && lower <= 'z' ? &m->slots[lower - 'a'] : NULL;
}

/* Store scalars [a, b) in the selected register (discard: nowhere). */
static NtResult store(NtModalEditor *m, const Doc *d, size_t a, size_t b, bool linewise)
{
    const uint32_t name = m->name;
    cancel_register(m);
    if (b <= a || (m->options.discard_register && name == m->options.discard_register)) return NT_RESULT_OK;
    const NtByteView text = {nt_text_bytes(nt_editor_text(m->editor)).data + d->off[a],d->off[b] - d->off[a]};
    Buffer *slot = name ? slot_for(m,name) : NULL;
    if (slot) {
        const bool append = name >= 'A' && name <= 'Z';
        const bool separator = append && slot->count && slot->bytes[slot->count - 1] != '\n' && (slot->linewise || linewise);
        NtResult r = NT_RESULT_OK;
        if (!append) { slot->count = 0; slot->linewise = false; }
        if (separator) r = buffer_set(m,slot,(NtByteView){"\n",1},true);
        if (r == NT_RESULT_OK) r = buffer_set(m,slot,text,true);
        if (r != NT_RESULT_OK) return r;
        slot->linewise = linewise || (append && slot->linewise);
        m->unnamed.linewise = slot->linewise;
        return buffer_set(m,&m->unnamed,(NtByteView){slot->bytes,slot->count},false);
    }
    m->unnamed.linewise = linewise;
    return buffer_set(m,&m->unnamed,text,false);
}

/* ---- Motions ------------------------------------------------------------ */

static int word_class(const NtModalEditor *m, uint32_t g)
{
    if (m->options.word_class) return m->options.word_class(m->options.word_user,g);
    if (g == ' ' || g == '\t' || g == '\n') return 0;
    if (g >= 128 || g == '_' || (g >= 'a' && g <= 'z') || (g >= 'A' && g <= 'Z') || (g >= '0' && g <= '9')) return 1;
    return 2;
}

/* Word destination: next start, previous start or next end. Words are runs
 * of one class (small) or of nonblanks (big); an empty line is a word.
 * Operator ends may stop at the caret's own end (end = 2) or the end of
 * the document (end >= 1). */
static size_t word_destination(const NtModalEditor *m, const Doc *d, size_t at, NtModalMotion motion, bool big,
                               int end)
{
    size_t destination = motion == NT_MODAL_WORD_PREVIOUS ? 0 : d->count;
    if (!end && d->count && d->g[d->count - 1] != '\n')
        destination = motion == NT_MODAL_WORD_PREVIOUS ? 0 : d->count - 1;
    for (size_t i = 0; i <= d->count;) {
        size_t start = i, stop = i;
        bool empty = false;
        if (i == d->count) {
            if (!i || d->g[i - 1] != '\n') break;
            empty = true;
            ++i;
        } else if (d->g[i] == '\n' && (i == 0 || d->g[i - 1] == '\n')) {
            empty = true;
            ++i;
        } else if (d->g[i] == ' ' || d->g[i] == '\t' || d->g[i] == '\n') {
            ++i;
            continue;
        } else {
            const int kind = word_class(m,d->g[i]);
            while (i < d->count && word_class(m,d->g[i]) && (big || word_class(m,d->g[i]) == kind)) ++i;
            stop = i;
        }
        if (motion == NT_MODAL_WORD_PREVIOUS) {
            if (start < at) destination = start;
            else break;
        } else if (motion == NT_MODAL_WORD_NEXT) {
            if (start > at) { destination = start; break; }
        } else if (!empty) {
            const size_t last = stop - 1;
            if (last > at || (end == 2 && last == at)) { destination = last; break; }
        }
    }
    return destination;
}

typedef struct Span { size_t start, end, first; } Span;
static Span line_span(const Doc *d, size_t at)
{
    if (at > 0 && at < d->count && d->g[at] == '\n' && d->g[at - 1] == '\r') --at;
    Span s = {at,at,0};
    while (s.start > 0 && !line_end_scalar(d->g[s.start - 1])) --s.start;
    while (s.end < d->count && !line_end_scalar(d->g[s.end])) ++s.end;
    s.first = s.start;
    while (s.first < s.end && (d->g[s.first] == ' ' || d->g[s.first] == '\t')) ++s.first;
    return s;
}

static NtResult move_once(NtModalEditor *m, const Doc *d, const NtModalView *view, size_t *caret, NtModalMotion motion,
                          bool big)
{
    const Span line = line_span(d,*caret);
    switch (motion) {
        case NT_MODAL_CHAR_PREVIOUS: *caret = *caret ? *caret - 1 : 0; break;
        case NT_MODAL_CHAR_NEXT: *caret = *caret < d->count ? *caret + 1 : d->count; break;
        case NT_MODAL_DOCUMENT_START: *caret = 0; break;
        case NT_MODAL_DOCUMENT_END: *caret = d->count; break;
        case NT_MODAL_LINE_START: *caret = line.start; break;
        case NT_MODAL_LINE_FIRST: *caret = line.first; break;
        case NT_MODAL_LINE_LAST: *caret = line.end > line.start ? line.end - 1 : line.start; break;
        case NT_MODAL_LINE_END: *caret = line.end; break;
        case NT_MODAL_WORD_NEXT: case NT_MODAL_WORD_PREVIOUS: case NT_MODAL_WORD_END:
            *caret = word_destination(m,d,*caret,motion,big,0);
            break;
        case NT_MODAL_ROW_UP: case NT_MODAL_ROW_DOWN: {
            if (!view || !view->row) return NT_RESULT_UNSUPPORTED_CAPABILITY;
            size_t out;
            const NtResult r = view->row(view->user,d->off[*caret],motion == NT_MODAL_ROW_UP ? -1 : 1,&out);
            if (r != NT_RESULT_OK) return r;
            *caret = scalar_at(d,out);
            break;
        }
        default: return NT_RESULT_INVALID_ARGUMENT;
    }
    return NT_RESULT_OK;
}

/* ---- Operators and commands -------------------------------------------- */

static NtResult enter_mode(NtModalEditor *m, uint32_t next)
{
    if (next && next <= m->options.mode_count) m->mode = next - 1;
    return NT_RESULT_OK;
}

static NtResult run_operator(NtModalEditor *m, const Doc *d, const NtModalBinding *motion, bool own_key,
                             uint32_t repeats, uint32_t next_mode)
{
    const uint32_t total_count = repeats * m->op_count;
    if (total_count > (m->options.count_limit ? m->options.count_limit : 9999)) return NT_RESULT_OUT_OF_RANGE;
    const NtModalOperator op = m->op;
    const size_t origin = caret_of(m,d);
    size_t a = origin, b = origin, reg_a = SIZE_MAX, reg_b = 0;
    const bool row = motion && motion->action == NT_MODAL_MOVE &&
        (motion->value == NT_MODAL_ROW_UP || motion->value == NT_MODAL_ROW_DOWN);
    const bool linewise = own_key || row;
    uint32_t total = total_count;
    if (linewise) {
        while (a > 0 && d->g[a - 1] != '\n') --a;
        if (row && motion->value == NT_MODAL_ROW_UP) {
            if (!a) { m->operating = false; cancel_register(m); return NT_RESULT_OK; }
            uint32_t previous = total;
            total = 1;
            while (previous-- > 0 && a > 0) {
                --a;
                while (a > 0 && d->g[a - 1] != '\n') --a;
                ++total;
            }
        } else if (row) {
            size_t next = a;
            while (next < d->count && d->g[next] != '\n') ++next;
            if (next == d->count) { m->operating = false; cancel_register(m); return NT_RESULT_OK; }
            ++total;
        }
        b = a;
        for (uint32_t i = 0; i < total && b < d->count; ++i) {
            while (b < d->count && d->g[b] != '\n') ++b;
            if (b < d->count) ++b;
        }
        reg_a = a;
        reg_b = b;
        if (op == NT_MODAL_CHANGE) {
            if (b > a && d->g[b - 1] == '\n') --b;
            if (b > a && d->g[b - 1] == '\r') --b;
        } else if (op == NT_MODAL_DELETE && b == d->count && a > 0 && (b == a || d->g[b - 1] != '\n')) {
            --a;
            if (a > 0 && d->g[a - 1] == '\r') --a;
        }
    } else {
        if (!motion || motion->action != NT_MODAL_MOVE) return NT_RESULT_UNSUPPORTED_CAPABILITY;
        NtModalMotion step = motion->value;
        const bool word = step == NT_MODAL_WORD_NEXT || step == NT_MODAL_WORD_PREVIOUS || step == NT_MODAL_WORD_END;
        if (!word && step != NT_MODAL_CHAR_PREVIOUS && step != NT_MODAL_CHAR_NEXT && step != NT_MODAL_LINE_START &&
            step != NT_MODAL_LINE_FIRST && step != NT_MODAL_LINE_LAST)
            return NT_RESULT_UNSUPPORTED_CAPABILITY;
        const bool change_word = op == NT_MODAL_CHANGE && step == NT_MODAL_WORD_NEXT && origin < d->count &&
            word_class(m,d->g[origin]);
        bool inclusive = step == NT_MODAL_WORD_END || step == NT_MODAL_LINE_LAST;
        if (change_word) { step = NT_MODAL_WORD_END; inclusive = true; }
        size_t caret = origin;
        for (uint32_t i = 0; i < total; ++i) {
            if (word) caret = word_destination(m,d,caret,step,motion->big,change_word && i == 0 ? 2 : 1);
            else if (step == NT_MODAL_CHAR_PREVIOUS) caret = caret ? caret - 1 : 0;
            else if (step == NT_MODAL_CHAR_NEXT) caret = caret < d->count ? caret + 1 : d->count;
            else if (step == NT_MODAL_LINE_LAST) {
                while (caret < d->count && !line_end_scalar(d->g[caret])) ++caret;
                inclusive = false;
            } else {
                while (caret > 0 && !line_end_scalar(d->g[caret - 1])) --caret;
                if (step == NT_MODAL_LINE_FIRST) while (caret < d->count && (d->g[caret] == ' ' || d->g[caret] == '\t')) ++caret;
            }
        }
        a = caret < origin ? caret : origin;
        b = caret < origin ? origin : caret;
        if (inclusive && b < d->count) ++b;
    }
    const Repeat remembered = {true,true,0,motion ? *motion : (NtModalBinding){.action = NT_MODAL_UNBOUND},own_key,total,m->name};
    m->operating = false;
    NtResult r = store(m,d,reg_a != SIZE_MAX && op != NT_MODAL_CHANGE ? reg_a : a,
                       reg_a != SIZE_MAX && op != NT_MODAL_CHANGE ? reg_b : b,linewise);
    if (r != NT_RESULT_OK || op == NT_MODAL_YANK) return r;
    r = set_caret(m,d,origin,false);
    if (r == NT_RESULT_OK && b > a) {
        r = edit(m,d,origin,a,b,(NtByteView){0},0,a);
        if (r == NT_RESULT_OK && op == NT_MODAL_DELETE) m->repeat = remembered;
    }
    if (r == NT_RESULT_OK && op == NT_MODAL_CHANGE) r = enter_mode(m,next_mode);
    return r;
}

static NtResult delete_scalars(NtModalEditor *m, const Doc *d, NtModalCommand command, uint32_t repeats,
                               uint32_t next_mode)
{
    size_t first, last;
    if (selected(m,d,&first,&last)) {
        NtResult r = store(m,d,first,last,false);
        if (r == NT_RESULT_OK) r = edit(m,d,caret_of(m,d),first,last,(NtByteView){0},0,first);
        return r == NT_RESULT_OK ? enter_mode(m,next_mode) : r;
    }
    const size_t caret = caret_of(m,d);
    const bool back = command == NT_MODAL_DELETE_BEFORE, tail = command == NT_MODAL_DELETE_TO_LINE_END;
    if (back && !caret) { cancel_register(m); return enter_mode(m,next_mode); }
    size_t a = back ? caret - 1 : caret, b = a + 1;
    if (tail) { b = a; while (b < d->count && !line_end_scalar(d->g[b])) ++b; }
    if (!tail && repeats > 1) {
        if (back) {
            for (uint32_t n = 1; n < repeats && a > 0 && !line_end_scalar(d->g[a - 1]); ++n) --a;
        } else {
            for (uint32_t n = 1; n < repeats && b < d->count && !line_end_scalar(d->g[b]); ++n) ++b;
        }
    }
    bool valid = a < d->count && b > a;
    for (size_t i = a; valid && i < b; ++i) if (line_end_scalar(d->g[i])) valid = false;
    if (!valid) { cancel_register(m); return enter_mode(m,next_mode); }
    const Repeat remembered = {.set = true, .command = command, .count = repeats, .name = m->name};
    NtResult r = store(m,d,a,b,false);
    if (r == NT_RESULT_OK) r = edit(m,d,caret,a,b,(NtByteView){0},0,a);
    if (r == NT_RESULT_OK && !next_mode) m->repeat = remembered;
    return r == NT_RESULT_OK ? enter_mode(m,next_mode) : r;
}

static NtResult put(NtModalEditor *m, const Doc *d, bool after, uint32_t repeats)
{
    const uint32_t name = m->name;
    cancel_register(m);
    const Buffer *source = name && slot_for(m,name) ? slot_for(m,name) : &m->unnamed;
    if ((m->options.discard_register && name == m->options.discard_register) || !source->count) return NT_RESULT_OK;
    size_t at = caret_of(m,d);
    bool prefix = false, suffix = false;
    const bool ends = source->bytes[source->count - 1] == '\n';
    if (source->linewise) {
        if (!after) while (at > 0 && d->g[at - 1] != '\n') --at;
        else {
            while (at < d->count && d->g[at] != '\n') ++at;
            if (at < d->count) ++at;
            else if (at > 0 && d->g[at - 1] != '\n') prefix = true;
        }
        suffix = !ends && at < d->count;
    } else if (after && at < d->count) ++at;
    size_t scalars = 0;
    nt_utf8_validate((NtByteView){source->bytes,source->count},&scalars);
    const size_t bytes = (size_t)repeats * source->count + prefix + suffix + (source->linewise && !ends ? repeats - 1 : 0);
    char *insert = nt_allocate(&m->allocator,bytes ? bytes : 1,1);
    if (!insert) return NT_RESULT_ALLOCATION_FAILED;
    size_t used = 0;
    if (prefix) insert[used++] = '\n';
    for (uint32_t i = 0; i < repeats; ++i) {
        memcpy(insert + used,source->bytes,source->count);
        used += source->count;
        if (source->linewise && !ends && i + 1 < repeats) insert[used++] = '\n';
    }
    if (suffix) insert[used++] = '\n';
    const size_t added = (size_t)repeats * scalars + prefix + suffix + (source->linewise && !ends ? repeats - 1 : 0);
    const size_t caret = source->linewise ? at + prefix : at + added - 1;
    const NtResult r = edit(m,d,caret_of(m,d),at,at,(NtByteView){insert,used},added,caret);
    nt_release(&m->allocator,insert,bytes ? bytes : 1,1);
    return r;
}

static NtResult search_next(NtModalEditor *m, const Doc *d)
{
    if (!m->search.count || !d->count) return NT_RESULT_OK;
    size_t needle = 0;
    nt_utf8_validate((NtByteView){m->search.bytes,m->search.count},&needle);
    const size_t caret = caret_of(m,d);
    const NtByteView text = nt_text_bytes(nt_editor_text(m->editor));
    for (size_t step = 1; step <= d->count; ++step) {
        const size_t at = (caret + step) % d->count;
        if (at + needle > d->count) continue;
        if (d->off[at + needle] - d->off[at] == m->search.count &&
            !memcmp(text.data + d->off[at],m->search.bytes,m->search.count))
            return set_caret(m,d,at,false);
    }
    return buffer_set(m,&m->message,m->options.not_found,false);
}

static NtResult insert_text(NtModalEditor *m, const Doc *d, NtByteView text)
{
    size_t first, last, scalars = 0;
    const size_t caret = caret_of(m,d);
    if (!selected(m,d,&first,&last)) first = last = caret;
    NtResult r = nt_utf8_validate(text,&scalars);
    if (r != NT_RESULT_OK) return r;
    /* The selection is replaced; undo returns to the caret before. */
    return edit(m,d,caret,first,last,text,scalars,first + scalars);
}

static NtResult undo_steps(NtModalEditor *m, bool redo, uint32_t repeats)
{
    for (uint32_t i = 0; i < repeats; ++i) {
        bool changed;
        const size_t here = nt_editor_selection(m->editor).active.offset;
        NtResult r = redo ? nt_editor_redo(m->editor,&changed) : nt_editor_undo(m->editor,&changed);
        if (r != NT_RESULT_OK || !changed) return r;
        size_t *from = redo ? m->forward : m->back, *count = redo ? &m->forward_count : &m->back_count;
        NtEditorSelection s = nt_editor_selection(m->editor);
        if (*count) {
            s.active.offset = from[--*count];
            s.active.affinity = s.active.offset ? NT_CARET_TRAILING : NT_CARET_LEADING;
        }
        s.anchor = s.active;
        r = nt_editor_set_selection(m->editor,s);
        if (r == NT_RESULT_OK) r = redo ? history_push(m,&m->back,&m->back_count,here) :
                                         history_push(m,&m->forward,&m->forward_count,here);
        if (r != NT_RESULT_OK) return r;
    }
    return NT_RESULT_OK;
}

NtResult nt_modal_editor_history(NtModalEditor *m, bool redo, uint32_t steps)
{
    return m ? undo_steps(m,redo,steps) : NT_RESULT_INVALID_ARGUMENT;
}

static NtResult run_command(NtModalEditor *m, const Doc *d, const NtModalView *view, const NtModalBinding *b,
                            uint32_t repeats, bool explicit_count)
{
    const size_t caret = caret_of(m,d);
    size_t first, last;
    switch ((NtModalCommand)b->value) {
        case NT_MODAL_INSERT_NEWLINE: return insert_text(m,d,(NtByteView){"\n",1});
        case NT_MODAL_DELETE_BACKWARD: case NT_MODAL_DELETE_FORWARD: {
            if (selected(m,d,&first,&last)) return edit(m,d,caret,first,last,(NtByteView){0},0,first);
            const bool back = b->value == NT_MODAL_DELETE_BACKWARD;
            if (back ? !caret : caret >= d->count) return NT_RESULT_OK;
            const size_t a = back ? caret - 1 : caret;
            return edit(m,d,caret,a,a + 1,(NtByteView){0},0,a);
        }
        case NT_MODAL_DELETE_UNDER: case NT_MODAL_DELETE_BEFORE: case NT_MODAL_DELETE_TO_LINE_END:
            return delete_scalars(m,d,(NtModalCommand)b->value,repeats,b->next_mode);
        case NT_MODAL_PUT_AFTER: case NT_MODAL_PUT_BEFORE:
            return put(m,d,b->value == NT_MODAL_PUT_AFTER,repeats);
        case NT_MODAL_OPEN_BELOW: case NT_MODAL_OPEN_ABOVE: {
            size_t at = caret;
            if (b->value == NT_MODAL_OPEN_ABOVE) while (at > 0 && d->g[at - 1] != '\n') --at;
            else while (at < d->count && d->g[at] != '\n') ++at;
            const NtResult r = edit(m,d,caret,at,at,(NtByteView){"\n",1},1,at + (b->value == NT_MODAL_OPEN_BELOW));
            return r == NT_RESULT_OK ? enter_mode(m,b->next_mode) : r;
        }
        case NT_MODAL_STEP_RIGHT: {
            const NtResult r = caret < d->count ? set_caret(m,d,caret + 1,false) : NT_RESULT_OK;
            return r == NT_RESULT_OK ? enter_mode(m,b->next_mode) : r;
        }
        case NT_MODAL_UNDO: case NT_MODAL_REDO: return undo_steps(m,b->value == NT_MODAL_REDO,repeats);
        case NT_MODAL_REPEAT: {
            if (!m->repeat.set) return NT_RESULT_UNSUPPORTED_CAPABILITY;
            const Repeat saved = m->repeat;
            const uint32_t count = explicit_count ? repeats : saved.count;
            m->name = saved.name;
            if (!saved.operator_kind) {
                return delete_scalars(m,d,(NtModalCommand)saved.command,count,0);
            }
            m->operating = true;
            m->op = NT_MODAL_DELETE;
            m->op_count = count;
            return run_operator(m,d,saved.own_key ? NULL : &saved.motion,saved.own_key,1,0);
        }
        case NT_MODAL_ESCAPE:
            cancel_pending(m);
            if (selected(m,d,&first,&last)) return set_caret(m,d,caret,false);
            return enter_mode(m,b->next_mode);
        case NT_MODAL_SEARCH_NEXT: return search_next(m,d);
        case NT_MODAL_SELECT_ALL: {
            NtEditorSelection s = nt_editor_selection(m->editor);
            s.anchor.offset = 0;
            s.active.offset = d->bytes;
            return nt_editor_set_selection(m->editor,s);
        }
        default: return NT_RESULT_INVALID_ARGUMENT;
    }
    (void)view;
}

static NtResult run_move(NtModalEditor *m, const Doc *d, const NtModalView *view, const NtModalBinding *b, uint32_t repeats)
{
    size_t caret = caret_of(m,d), first, last;
    const bool has = selected(m,d,&first,&last);
    if (b->extend) {
        for (uint32_t i = 0; i < repeats; ++i) {
            const NtResult r = move_once(m,d,view,&caret,b->value,b->big);
            if (r != NT_RESULT_OK) return r;
        }
        const NtResult r = set_caret(m,d,caret,true);
        return r == NT_RESULT_OK ? enter_mode(m,b->next_mode) : r;
    }
    if (has && b->collapse && (b->value == NT_MODAL_CHAR_PREVIOUS || b->value == NT_MODAL_CHAR_NEXT))
        return set_caret(m,d,b->value == NT_MODAL_CHAR_PREVIOUS ? first : last,false);
    const bool once = b->value == NT_MODAL_LINE_START || b->value == NT_MODAL_LINE_FIRST ||
        b->value == NT_MODAL_LINE_LAST || b->value == NT_MODAL_LINE_END;
    for (uint32_t i = 0; i < (once ? 1 : repeats); ++i) {
        const NtResult r = move_once(m,d,view,&caret,b->value,b->big);
        if (r != NT_RESULT_OK) return r;
    }
    const NtResult r = set_caret(m,d,caret,false);
    return r == NT_RESULT_OK ? enter_mode(m,b->next_mode) : r;
}

static const NtModalBinding *lookup(const NtModalMode *mode, NtKeyChord chord)
{
    for (size_t i = 0; i < mode->count; ++i)
        if (mode->bindings[i].chord.key == chord.key && mode->bindings[i].chord.modifiers == chord.modifiers)
            return &mode->bindings[i];
    return NULL;
}

static NtResult end_line(NtModalEditor *m, const Doc *d, bool run)
{
    const NtModalMode *mode = &m->modes[m->mode];
    NtResult r = NT_RESULT_OK;
    const NtByteView line = {m->line.bytes,m->line.count};
    if (run) {
        uint32_t first = 0;
        size_t at = 0;
        if (line.count) nt_utf8_decode(line,&at,&first);
        if (line.count && m->options.search_prefix && first == m->options.search_prefix) {
            r = buffer_set(m,&m->search,(NtByteView){line.data + at,line.count - at},false);
            if (r == NT_RESULT_OK) r = search_next(m,d);
        } else {
            m->message.count = 0;
            if (m->options.execute) r = m->options.execute(m->options.execute_user,m,line);
        }
    }
    m->line.count = 0;
    cancel_pending(m);
    if (r == NT_RESULT_OK) enter_mode(m,mode->return_mode);
    return r;
}

static NtResult command_line_key(NtModalEditor *m, const Doc *d, const NtEvent *event)
{
    if (event->kind == NT_EVENT_KEY) {
        const uint32_t key = event->data.key.key;
        if (key == NT_KEY_ESCAPE) return end_line(m,d,false);
        if (key == NT_KEY_ENTER) return end_line(m,d,true);
        if (key == NT_KEY_BACKSPACE) {
            size_t at = m->line.count;
            while (at && ((unsigned char)m->line.bytes[at - 1] & 0xc0) == 0x80) --at;
            if (at) --at;
            m->line.count = at;
            return NT_RESULT_OK;
        }
        if (key >= 0x110000) return NT_RESULT_OK;
        char utf8[4];
        size_t n = 0;
        if (key < 0x80) utf8[n++] = (char)key;
        else if (key < 0x800) { utf8[n++] = (char)(0xc0 | key >> 6); utf8[n++] = (char)(0x80 | (key & 63)); }
        else if (key < 0x10000) { utf8[n++] = (char)(0xe0 | key >> 12); utf8[n++] = (char)(0x80 | ((key >> 6) & 63)); utf8[n++] = (char)(0x80 | (key & 63)); }
        else { utf8[n++] = (char)(0xf0 | key >> 18); utf8[n++] = (char)(0x80 | ((key >> 12) & 63)); utf8[n++] = (char)(0x80 | ((key >> 6) & 63)); utf8[n++] = (char)(0x80 | (key & 63)); }
        size_t scalars = 0;
        nt_utf8_validate((NtByteView){m->line.bytes,m->line.count},&scalars);
        return scalars < LINE_LIMIT ? buffer_set(m,&m->line,(NtByteView){utf8,n},true) : NT_RESULT_OK;
    }
    size_t scalars = 0;
    nt_utf8_validate((NtByteView){m->line.bytes,m->line.count},&scalars);
    return scalars < LINE_LIMIT ? buffer_set(m,&m->line,event->data.text,true) : NT_RESULT_OK;
}

/* One normalized key: text events are split into scalar keys outside
 * inserting modes by the caller. */
static NtResult key(NtModalEditor *m, const Doc *d, const NtModalView *view, NtKeyChord chord, bool *handled)
{
    const NtModalMode *mode = &m->modes[m->mode];
    const bool modified = (chord.modifiers & (NT_MOD_CONTROL | NT_MOD_ALT | NT_MOD_META)) != 0;
    const uint32_t typed_count = m->count;
    if (modified) cancel_pending(m);
    const bool pending = mode->registers;
    if (pending && m->naming) {
        const uint32_t k = chord.key;
        if (modified || !((k >= 'a' && k <= 'z') || (k >= 'A' && k <= 'Z') ||
                          (m->options.discard_register && k == m->options.discard_register) ||
                          (m->options.unnamed_register && k == m->options.unnamed_register)))
            return NT_RESULT_UNSUPPORTED_CAPABILITY;
        m->name = k == m->options.unnamed_register ? 0 : k;
        m->naming = false;
        *handled = true;
        return NT_RESULT_OK;
    }
    const NtModalBinding *b = lookup(mode,chord);
    if (pending && !modified && !m->operating && b && b->action == NT_MODAL_REGISTER) {
        cancel_register(m);
        m->naming = true;
        *handled = true;
        return NT_RESULT_OK;
    }
    if (mode->counts && !modified && chord.key >= '0' && chord.key <= '9' && (chord.key != '0' || m->count)) {
        const uint32_t next = m->count * 10 + (chord.key - '0');
        if (next > (m->options.count_limit ? m->options.count_limit : 9999)) return NT_RESULT_OUT_OF_RANGE;
        m->count = next;
        *handled = true;
        return NT_RESULT_OK;
    }
    const bool explicit_count = (modified ? typed_count : m->count) != 0;
    const uint32_t repeats = modified ? (typed_count ? typed_count : 1) : m->count ? m->count : 1;
    m->count = 0;
    /* Escape, command lines and searches stand outside a pending operator. */
    const bool outside = b && ((b->action == NT_MODAL_COMMAND && (b->value == NT_MODAL_ESCAPE ||
                                                                  b->value == NT_MODAL_SEARCH_NEXT)) ||
                               b->action == NT_MODAL_COMMAND_LINE);
    if (outside) cancel_pending(m);
    if (pending && m->operating && !outside) {
        const bool own = b && b->action == NT_MODAL_OPERATOR && b->value == (uint32_t)m->op &&
            chord.key == m->op_key.key && chord.modifiers == m->op_key.modifiers;
        if (!own && (!b || b->action != NT_MODAL_MOVE || b->not_after_operator)) return NT_RESULT_UNSUPPORTED_CAPABILITY;
        *handled = true;
        return run_operator(m,d,own ? NULL : b,own,repeats,m->op_next);
    }
    if (!b) {
        if (!mode->inserts || modified || chord.key >= 0x110000 || chord.key < 0x20) return NT_RESULT_UNSUPPORTED_CAPABILITY;
        char utf8[4];
        const uint32_t k = chord.key;
        size_t n = 0;
        if (k < 0x80) utf8[n++] = (char)k;
        else if (k < 0x800) { utf8[n++] = (char)(0xc0 | k >> 6); utf8[n++] = (char)(0x80 | (k & 63)); }
        else if (k < 0x10000) { utf8[n++] = (char)(0xe0 | k >> 12); utf8[n++] = (char)(0x80 | ((k >> 6) & 63)); utf8[n++] = (char)(0x80 | (k & 63)); }
        else { utf8[n++] = (char)(0xf0 | k >> 18); utf8[n++] = (char)(0x80 | ((k >> 12) & 63)); utf8[n++] = (char)(0x80 | ((k >> 6) & 63)); utf8[n++] = (char)(0x80 | (k & 63)); }
        *handled = true;
        return insert_text(m,d,(NtByteView){utf8,n});
    }
    *handled = true;
    const bool keeps_register = b->action == NT_MODAL_OPERATOR ||
        (b->action == NT_MODAL_COMMAND && (b->value == NT_MODAL_DELETE_UNDER || b->value == NT_MODAL_DELETE_BEFORE ||
                                          b->value == NT_MODAL_DELETE_TO_LINE_END || b->value == NT_MODAL_PUT_AFTER ||
                                          b->value == NT_MODAL_PUT_BEFORE || b->value == NT_MODAL_REPEAT));
    if (!keeps_register) cancel_register(m);
    switch (b->action) {
        case NT_MODAL_MOVE: return run_move(m,d,view,b,repeats);
        case NT_MODAL_OPERATOR:
            m->operating = true;
            m->op = (NtModalOperator)b->value;
            m->op_key = chord;
            m->op_count = repeats;
            m->op_next = b->next_mode;
            return NT_RESULT_OK;
        case NT_MODAL_COMMAND: return run_command(m,d,view,b,repeats,explicit_count);
        case NT_MODAL_COMMAND_LINE: {
            m->line.count = 0;
            char utf8[4];
            size_t n = 0;
            const uint32_t k = chord.key;
            if (k < 0x80) utf8[n++] = (char)k;
            const NtResult r = n ? buffer_set(m,&m->line,(NtByteView){utf8,n},false) : NT_RESULT_OK;
            return r == NT_RESULT_OK ? enter_mode(m,b->next_mode) : r;
        }
        case NT_MODAL_ENTER: return enter_mode(m,b->next_mode);
        default: return NT_RESULT_UNSUPPORTED_CAPABILITY;
    }
}

/* State to restore when a key is rejected. */
typedef struct Saved {
    uint32_t mode, count, op_count, name;
    bool operating, naming;
    NtModalOperator op;
    NtKeyChord op_key;
    size_t line;
    NtEditorSelection selection;
    uint64_t serial;
} Saved;

NtResult nt_modal_editor_input(NtModalEditor *m, const NtEvent *event, const NtModalView *view, bool *handled)
{
    if (!m || !event || !handled) return NT_RESULT_INVALID_ARGUMENT;
    *handled = false;
    if (event->kind != NT_EVENT_KEY && event->kind != NT_EVENT_TEXT && event->kind != NT_EVENT_PASTE)
        return NT_RESULT_OK;
    if (event->kind == NT_EVENT_KEY && event->data.key.state == NT_KEY_RELEASE) return NT_RESULT_OK;
    Doc d;
    NtResult r = doc_load(m,&d);
    if (r != NT_RESULT_OK) return r;
    const Saved saved = {m->mode,m->count,m->op_count,m->name,m->operating,m->naming,m->op,m->op_key,m->line.count,
                         nt_editor_selection(m->editor),nt_editor_change_serial(m->editor)};
    const NtModalMode *mode = &m->modes[m->mode];
    if (mode->command_line && event->kind != NT_EVENT_PASTE) {
        *handled = true;
        r = command_line_key(m,&d,event);
    } else if (event->kind == NT_EVENT_PASTE || (event->kind == NT_EVENT_TEXT && mode->inserts)) {
        if (!mode->inserts) r = NT_RESULT_UNSUPPORTED_CAPABILITY;
        else { *handled = true; r = insert_text(m,&d,event->data.text); }
    } else if (event->kind == NT_EVENT_TEXT) {
        size_t at = 0;
        uint32_t scalar;
        if (nt_utf8_decode(event->data.text,&at,&scalar) != NT_RESULT_OK || at != event->data.text.count)
            r = NT_RESULT_UNSUPPORTED_CAPABILITY;
        else r = key(m,&d,view,(NtKeyChord){.key=scalar,.modifiers=0},handled);
    } else {
        r = key(m,&d,view,(NtKeyChord){.key=event->data.key.key,.modifiers=event->data.key.modifiers & ~(uint32_t)(NT_MOD_CAPS_LOCK |
                                                                                                  NT_MOD_NUM_LOCK)},handled);
    }
    if (r != NT_RESULT_OK && nt_editor_change_serial(m->editor) == saved.serial) {
        /* A rejected key changes nothing. */
        m->mode = saved.mode; m->count = saved.count; m->op_count = saved.op_count; m->name = saved.name;
        m->operating = saved.operating; m->naming = saved.naming; m->op = saved.op; m->op_key = saved.op_key;
        m->line.count = saved.line;
        nt_editor_set_selection(m->editor,saved.selection);
        *handled = false;
    }
    doc_free(&d);
    m->last = r;
    return r;
}

/* ---- Construction and queries --------------------------------------------- */

NtResult nt_modal_editor_create(const NtAllocator *allocator, NtEditor *editor, const NtModalOptions *options,
                         NtModalEditor **out)
{
    if (!editor || !options || !out || !options->mode_count || !options->modes ||
        options->initial_mode >= options->mode_count)
        return NT_RESULT_INVALID_ARGUMENT;
    size_t total = 0;
    for (size_t i = 0; i < options->mode_count; ++i) {
        const NtModalMode *mode = &options->modes[i];
        if ((mode->count && !mode->bindings) || mode->return_mode > options->mode_count ||
            (mode->label.count && !mode->label.data))
            return NT_RESULT_INVALID_ARGUMENT;
        for (size_t k = 0; k < mode->count; ++k) {
            const NtModalBinding *b = &mode->bindings[k];
            if (b->action > NT_MODAL_ENTER || b->next_mode > options->mode_count ||
                (b->action == NT_MODAL_MOVE && b->value > NT_MODAL_WORD_END) ||
                (b->action == NT_MODAL_OPERATOR && b->value > NT_MODAL_YANK) ||
                (b->action == NT_MODAL_COMMAND && b->value > NT_MODAL_SELECT_ALL))
                return NT_RESULT_INVALID_ARGUMENT;
        }
        total += mode->count;
    }
    NtAllocator resolved;
    if (!nt_allocator_get(allocator,&resolved)) return NT_RESULT_INVALID_ARGUMENT;
    const NtAllocator *chosen = &resolved;
    NtModalEditor *m = nt_allocate(chosen,sizeof(*m),NT_ALIGNMENT(NtModalEditor));
    if (!m) return NT_RESULT_ALLOCATION_FAILED;
    *m = (NtModalEditor){.allocator = resolved, .editor = editor, .options = *options, .mode = options->initial_mode};
    m->modes = nt_allocate(chosen,options->mode_count * sizeof(NtModalMode),NT_ALIGNMENT(NtModalMode));
    m->bindings = total ? nt_allocate(chosen,total * sizeof(NtModalBinding),NT_ALIGNMENT(NtModalBinding)) : NULL;
    if (!m->modes || (total && !m->bindings)) { nt_modal_editor_destroy(m); return NT_RESULT_ALLOCATION_FAILED; }
    m->binding_total = total;
    size_t at = 0;
    for (size_t i = 0; i < options->mode_count; ++i) {
        m->modes[i] = options->modes[i];
        if (options->modes[i].count) memcpy(m->bindings + at,options->modes[i].bindings,options->modes[i].count * sizeof(NtModalBinding));
        m->modes[i].bindings = m->bindings ? m->bindings + at : NULL;
        at += options->modes[i].count;
    }
    m->options.modes = m->modes;
    *out = m;
    return NT_RESULT_OK;
}

void nt_modal_editor_destroy(NtModalEditor *m)
{
    if (!m) return;
    const NtAllocator allocator = m->allocator;
    Buffer *buffers[] = {&m->unnamed,&m->line,&m->search,&m->message};
    for (size_t i = 0; i < 4; ++i) if (buffers[i]->bytes) nt_release(&allocator,buffers[i]->bytes,buffers[i]->capacity,1);
    for (size_t i = 0; i < SLOTS; ++i) if (m->slots[i].bytes) nt_release(&allocator,m->slots[i].bytes,m->slots[i].capacity,1);
    if (m->modes) nt_release(&allocator,m->modes,m->options.mode_count * sizeof(NtModalMode),NT_ALIGNMENT(NtModalMode));
    if (m->back) nt_release(&allocator,m->back,m->history_capacity * sizeof(size_t),NT_ALIGNMENT(size_t));
    if (m->forward) nt_release(&allocator,m->forward,m->history_capacity * sizeof(size_t),NT_ALIGNMENT(size_t));
    if (m->bindings) nt_release(&allocator,m->bindings,m->binding_total * sizeof(NtModalBinding),NT_ALIGNMENT(NtModalBinding));
    nt_release(&allocator,m,sizeof(*m),NT_ALIGNMENT(NtModalEditor));
}

uint32_t nt_modal_editor_mode(const NtModalEditor *m) { return m ? m->mode : 0; }

NtResult nt_modal_editor_set_mode(NtModalEditor *m, uint32_t mode)
{
    if (!m || mode >= m->options.mode_count) return NT_RESULT_INVALID_ARGUMENT;
    m->mode = mode;
    cancel_pending(m);
    return NT_RESULT_OK;
}

const NtModalMode *nt_modal_editor_mode_record(const NtModalEditor *m, uint32_t mode)
{
    return m && mode < m->options.mode_count ? &m->modes[mode] : NULL;
}

NtByteView nt_modal_editor_command_line(const NtModalEditor *m)
{
    return m ? (NtByteView){m->line.bytes,m->line.count} : (NtByteView){0};
}

NtByteView nt_modal_editor_message(const NtModalEditor *m)
{
    return m ? (NtByteView){m->message.bytes,m->message.count} : (NtByteView){0};
}

NtResult nt_modal_editor_set_message(NtModalEditor *m, NtByteView message)
{
    if (!m || (message.count && !message.data) || message.count > MESSAGE_LIMIT ||
        nt_utf8_validate(message,NULL) != NT_RESULT_OK)
        return NT_RESULT_INVALID_ARGUMENT;
    return buffer_set(m,&m->message,message,false);
}

NtResult nt_modal_editor_register(const NtModalEditor *m, uint32_t name, NtByteView *text, bool *linewise)
{
    if (!m || !text) return NT_RESULT_INVALID_ARGUMENT;
    const Buffer *b = name == 0 || name == m->options.unnamed_register ? &m->unnamed : slot_for((NtModalEditor *)m,name);
    if (!b) return NT_RESULT_OUT_OF_RANGE;
    *text = (NtByteView){b->bytes,b->count};
    if (linewise) *linewise = b->linewise;
    return NT_RESULT_OK;
}

NtModalPending nt_modal_editor_pending(const NtModalEditor *m)
{
    return m ? (NtModalPending){.count=m->count,.register_name=m->name,.operating=m->operating,.naming=m->naming} : (NtModalPending){0};
}

NtResult nt_modal_editor_last_result(const NtModalEditor *m) { return m ? m->last : NT_RESULT_INVALID_ARGUMENT; }
