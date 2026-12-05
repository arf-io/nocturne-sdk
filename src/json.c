#include <nocturne/json.h>

#include "heap_internal.h"

#include <stdio.h>

struct NtJson {
    NtAllocator allocator;
    char *text;
    size_t length;
    NtJsonToken *tokens;
    size_t count, capacity;
};

typedef struct Parser {
    NtJson *json;
    size_t pos, token_limit;
    uint32_t depth, depth_limit;
    NtJsonError *error;
    bool failed, memory;
} Parser;

enum { STOCK_BYTES = 16u << 20, STOCK_TOKENS = 16384, STOCK_DEPTH = 24 };

static int fail(Parser *p, const char *message)
{
    if (!p->failed && p->error) {
        p->error->offset = p->pos;
        snprintf(p->error->message, sizeof p->error->message, "%s", message);
    }
    p->failed = true;
    return -1;
}

static void ws(Parser *p)
{
    const char *s = p->json->text;
    while (p->pos < p->json->length && (s[p->pos] == ' ' || s[p->pos] == '\t' || s[p->pos] == '\r' || s[p->pos] == '\n'))
        p->pos++;
}

static int hex(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Read one scalar of string content (escape or UTF-8) from s[*p, end). */
static bool scalar(const char *s, size_t end, size_t *p, uint32_t *out)
{
    if (*p >= end) return false;
    uint32_t c = (uint8_t)s[(*p)++];
    if (c == '\\') {
        if (*p >= end) return false;
        const int a = s[(*p)++];
        switch (a) {
        case '"': c = '"'; break;
        case '\\': c = '\\'; break;
        case '/': c = '/'; break;
        case 'b': c = 8; break;
        case 'f': c = 12; break;
        case 'n': c = 10; break;
        case 'r': c = 13; break;
        case 't': c = 9; break;
        case 'u':
            c = 0;
            for (int i = 0; i < 4; i++) {
                if (*p >= end) return false;
                const int n = hex(s[(*p)++]);
                if (n < 0) return false;
                c = c * 16 + (uint32_t)n;
            }
            if (c >= 0xd800 && c <= 0xdbff) {
                if (*p + 6 > end || s[*p] != '\\' || s[*p + 1] != 'u') return false;
                *p += 2;
                uint32_t low = 0;
                for (int i = 0; i < 4; i++) {
                    const int n = hex(s[(*p)++]);
                    if (n < 0) return false;
                    low = low * 16 + (uint32_t)n;
                }
                if (low < 0xdc00 || low > 0xdfff) return false;
                c = 0x10000 + ((c - 0xd800) << 10) + low - 0xdc00;
            } else if (c >= 0xdc00 && c <= 0xdfff) return false;
            break;
        default: return false;
        }
    } else if (c >= 128) {
        int n;
        uint32_t min;
        if (c >= 0xc2 && c <= 0xdf) { n = 1; min = 128; c &= 31; }
        else if (c >= 0xe0 && c <= 0xef) { n = 2; min = 2048; c &= 15; }
        else if (c >= 0xf0 && c <= 0xf4) { n = 3; min = 65536; c &= 7; }
        else return false;
        for (int i = 0; i < n; i++) {
            if (*p >= end) return false;
            const uint32_t b = (uint8_t)s[(*p)++];
            if ((b & 0xc0) != 0x80) return false;
            c = (c << 6) | (b & 63);
        }
        if (c < min || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) return false;
    } else if (c < 32) return false;
    *out = c;
    return true;
}

static bool keys_equal(const NtJson *j, uint32_t a, uint32_t b)
{
    const NtJsonToken *l = &j->tokens[a], *r = &j->tokens[b];
    size_t x = l->start + 1, y = r->start + 1;
    while (x < l->end - 1 && y < r->end - 1) {
        uint32_t p, q;
        if (!scalar(j->text, l->end - 1, &x, &p) || !scalar(j->text, r->end - 1, &y, &q) || p != q) return false;
    }
    return x == l->end - 1 && y == r->end - 1;
}

/* Repeated keys. An object of up to KEYS_SCANNED members compares each key with those before it as it is read. A
 * larger one sorts its keys by their unescaped text when it closes (a heapsort: n log n comparisons at worst, whatever
 * the keys are) and compares neighbours. No input can make it slower: there is no hash to collide. */
enum { KEYS_SCANNED = 16 };

/* The order of two keys by their unescaped code points: below 0, 0 or above 0. */
static int key_order(const NtJson *j, uint32_t a, uint32_t b)
{
    const NtJsonToken *l = &j->tokens[a], *r = &j->tokens[b];
    size_t x = l->start + 1, y = r->start + 1;
    /* Valid UTF-8 sorts in scalar order. Most keys can be compared directly. */
    const size_t nx = l->end - 1 - x, ny = r->end - 1 - y;
    if (!memchr(j->text + x, '\\', nx) && !memchr(j->text + y, '\\', ny)) {
        const int cmp = memcmp(j->text + x, j->text + y, nx < ny ? nx : ny);
        return cmp ? cmp : (nx > ny) - (nx < ny);
    }
    for (;;) {
        const bool left = x < l->end - 1, right = y < r->end - 1;
        if (!left || !right) return left - right;
        uint32_t p, q;
        if (!scalar(j->text, l->end - 1, &x, &p) || !scalar(j->text, r->end - 1, &y, &q)) return 0;
        if (p != q) return p < q ? -1 : 1;
    }
}

static void sift(const NtJson *j, uint32_t *keys, size_t at, size_t count)
{
    for (;;) {
        size_t child = 2 * at + 1;
        if (child >= count) return;
        if (child + 1 < count && key_order(j, keys[child], keys[child + 1]) < 0) ++child;
        if (key_order(j, keys[at], keys[child]) >= 0) return;
        const uint32_t swap = keys[at];
        keys[at] = keys[child];
        keys[child] = swap;
        at = child;
    }
}

/* The later of two equal keys of the object at index object, or 0 when its keys differ; -2 without memory. */
static int64_t repeated_key(NtJson *j, uint32_t object)
{
    const size_t count = j->tokens[object].count;
    uint32_t *keys = (uint32_t *)nt_heap_alloc(&j->allocator, count * sizeof *keys);
    if (!keys) return -2;
    size_t n = 0;
    for (uint32_t k = object + 1; n < count; k = j->tokens[k + 1].next) keys[n++] = k;
    for (size_t at = n / 2; at-- > 0;) sift(j, keys, at, n);
    for (size_t end = n; end > 1; --end) {
        const uint32_t swap = keys[0];
        keys[0] = keys[end - 1];
        keys[end - 1] = swap;
        sift(j, keys, 0, end - 1);
    }
    int64_t later = 0;
    for (size_t at = 1; at < n && !later; ++at)
        if (!key_order(j, keys[at - 1], keys[at])) later = keys[at - 1] > keys[at] ? keys[at - 1] : keys[at];
    nt_heap_free(&j->allocator, keys);
    return later;
}

static int push(Parser *p)
{
    NtJson *j = p->json;
    if (j->count == j->capacity) {
        size_t next = j->capacity ? j->capacity * 2 : 64;
        if (next > p->token_limit) next = p->token_limit;
        NtJsonToken *grown = (NtJsonToken *)nt_heap_resize(&j->allocator, j->tokens, next * sizeof *grown);
        if (!grown) return -2;
        j->tokens = grown;
        j->capacity = next;
    }
    memset(&j->tokens[j->count], 0, sizeof *j->tokens);
    return (int)j->count++;
}

static int parse_value(Parser *p);

/* The members of an object or the items of an array, after its opening bracket. */
static int parse_items(Parser *p, int i, char c)
{
    NtJson *j = p->json;
    ws(p);
    const char close = c == '{' ? '}' : ']';
    if (p->pos < j->length && j->text[p->pos] == close) { p->pos++; return i; }
    for (uint32_t members = 0;; ++members) {
        if (c == '{') {
            const int key = parse_value(p);
            if (key < 0) return -1;
            if (j->tokens[key].type != NT_JSON_STRING) return fail(p, "Object key must be string");
            if (members < KEYS_SCANNED)
                for (uint32_t k = (uint32_t)i + 1; k < (uint32_t)key; k = j->tokens[k + 1].next)
                    if (keys_equal(j, k, (uint32_t)key)) return fail(p, "Duplicate object key");
            ws(p);
            if (p->pos >= j->length || j->text[p->pos++] != ':') return fail(p, "Missing colon");
        }
        if (parse_value(p) < 0) return -1;
        j->tokens[i].count++;
        ws(p);
        if (p->pos >= j->length) return fail(p, "Unclosed container");
        const char sep = j->text[p->pos++];
        if (sep == close) {
            if (c == '{' && j->tokens[i].count > KEYS_SCANNED) {
                const int64_t later = repeated_key(j, (uint32_t)i);
                if (later == -2) { p->memory = true; return fail(p, "JSON allocation failed"); }
                if (later) { p->pos = j->tokens[later].start; return fail(p, "Duplicate object key"); }
            }
            return i;
        }
        if (sep != ',') return fail(p, "Missing comma");
    }
}

static int parse_value(Parser *p)
{
    NtJson *j = p->json;
    ws(p);
    if (p->depth++ >= p->depth_limit || j->count >= p->token_limit) return fail(p, "JSON depth/token capacity");
    if (p->pos >= j->length) return fail(p, "Missing JSON value");
    const int i = push(p);
    if (i == -2) { p->memory = true; return fail(p, "JSON allocation failed"); }
    j->tokens[i].start = (uint32_t)p->pos;
    const char c = j->text[p->pos++];
    if (c == '{' || c == '[') {
        j->tokens[i].type = c == '{' ? NT_JSON_OBJECT : NT_JSON_ARRAY;
        if (parse_items(p, i, c) < 0) return -1;
    } else if (c == '"') {
        size_t at = p->pos;
        for (;;) {
            if (at >= j->length) return fail(p, "Unclosed string");
            if (j->text[at] == '"') { p->pos = at + 1; break; }
            uint32_t value;
            const size_t before = at;
            if (!scalar(j->text, j->length, &at, &value)) {
                p->pos = before;
                return fail(p, "Invalid Unicode or JSON escape");
            }
        }
        j->tokens[i].type = NT_JSON_STRING;
    } else if (c == 't' || c == 'f' || c == 'n') {
        const char *word = c == 't' ? "true" : c == 'f' ? "false" : "null";
        const size_t length = strlen(word), start = j->tokens[i].start;
        if (start + length > j->length || memcmp(j->text + start, word, length)) {
            p->pos = start;
            return fail(p, "Invalid literal");
        }
        p->pos = start + length;
        j->tokens[i].type = c == 't' ? NT_JSON_TRUE : c == 'f' ? NT_JSON_FALSE : NT_JSON_NULL;
    } else {
        const char *s = j->text;
        const size_t start = j->tokens[i].start, n = j->length;
        size_t q = start;
        p->pos = start;
        if (s[q] == '-') q++;
        if (q >= n) return fail(p, "Invalid number");
        if (s[q] == '0') q++;
        else {
            if (s[q] < '1' || s[q] > '9') return fail(p, "Invalid number");
            while (q < n && s[q] >= '0' && s[q] <= '9') q++;
        }
        if (q < n && s[q] == '.') {
            q++;
            if (q >= n || s[q] < '0' || s[q] > '9') return fail(p, "Invalid decimal");
            while (q < n && s[q] >= '0' && s[q] <= '9') q++;
        }
        if (q < n && (s[q] == 'e' || s[q] == 'E')) {
            q++;
            if (q < n && (s[q] == '-' || s[q] == '+')) q++;
            if (q >= n || s[q] < '0' || s[q] > '9') return fail(p, "Invalid exponent");
            while (q < n && s[q] >= '0' && s[q] <= '9') q++;
        }
        double value;
        if (nt_json_decimal((NtByteView){s + start, q - start}, &value) != NT_RESULT_OK)
            return fail(p, "Nonfinite number or numeric range");
        j->tokens[i].type = NT_JSON_NUMBER;
        j->tokens[i].number = value;
        p->pos = q;
    }
    j->tokens[i].end = (uint32_t)p->pos;
    j->tokens[i].next = (uint32_t)j->count;
    p->depth--;
    return i;
}

NtResult nt_json_parse(const NtAllocator *allocator, NtByteView text, const NtJsonLimits *limits,
                       NtJson **out, NtJsonError *error)
{
    NtAllocator a;
    if (!out || (!text.data && text.count) || !nt_allocator_get(allocator, &a)) return NT_RESULT_INVALID_ARGUMENT;
    NtJsonLimits l = limits ? *limits : (NtJsonLimits){0};
    if (!l.bytes) l.bytes = STOCK_BYTES;
    if (!l.tokens) l.tokens = STOCK_TOKENS;
    if (!l.depth) l.depth = STOCK_DEPTH;
    if (l.bytes > UINT32_MAX - 1) l.bytes = UINT32_MAX - 1;
    if (l.tokens > UINT32_MAX - 1) l.tokens = UINT32_MAX - 1;
    if (error) { error->offset = 0; error->message[0] = 0; }
    if (text.count > l.bytes) {
        if (error) { error->offset = l.bytes; snprintf(error->message, sizeof error->message, "JSON text exceeds limit"); }
        return NT_RESULT_OUT_OF_RANGE;
    }
    NtJson *j = (NtJson *)nt_heap_zalloc(&a, sizeof *j);
    if (!j) return NT_RESULT_ALLOCATION_FAILED;
    j->allocator = a;
    j->text = nt_heap_strndup(&a, text.data, text.count);
    if (!j->text) { nt_heap_free(&a, j); return NT_RESULT_ALLOCATION_FAILED; }
    j->length = text.count;
    Parser p = {j, 0, l.tokens, 0, l.depth, error, false, false};
    if (parse_value(&p) >= 0) {
        ws(&p);
        if (p.pos != j->length) fail(&p, "Unexpected text after JSON value");
    }
    if (p.failed) {
        const bool memory = p.memory;
        nt_json_destroy(j);
        return memory ? NT_RESULT_ALLOCATION_FAILED : NT_RESULT_INVALID_ARGUMENT;
    }
    *out = j;
    return NT_RESULT_OK;
}

void nt_json_destroy(NtJson *json)
{
    if (!json) return;
    NtAllocator a = json->allocator;
    nt_heap_free(&a, json->tokens);
    nt_heap_free(&a, json->text);
    nt_heap_free(&a, json);
}

size_t nt_json_count(const NtJson *json) { return json ? json->count : 0; }

const NtJsonToken *nt_json_token(const NtJson *json, uint32_t index)
{
    return json && index < json->count ? &json->tokens[index] : NULL;
}

NtByteView nt_json_text(const NtJson *json)
{
    return json ? (NtByteView){json->text, json->length} : (NtByteView){0};
}

NtByteView nt_json_span(const NtJson *json, uint32_t index)
{
    const NtJsonToken *t = nt_json_token(json, index);
    return t ? (NtByteView){json->text + t->start, t->end - t->start} : (NtByteView){0};
}

uint32_t nt_json_first(const NtJson *json, uint32_t container)
{
    const NtJsonToken *t = nt_json_token(json, container);
    if (!t || (t->type != NT_JSON_OBJECT && t->type != NT_JSON_ARRAY) || !t->count) return NT_JSON_NONE;
    return container + 1;
}

uint32_t nt_json_after(const NtJson *json, uint32_t container, uint32_t child)
{
    const NtJsonToken *t = nt_json_token(json, container);
    if (!t || child <= container || child >= t->next) return NT_JSON_NONE;
    const uint32_t next = t->type == NT_JSON_OBJECT ? json->tokens[child + 1].next : json->tokens[child].next;
    return next < t->next ? next : NT_JSON_NONE;
}

NtResult nt_json_scalars(const NtJson *json, uint32_t index, uint32_t *out, size_t capacity, size_t *count)
{
    const NtJsonToken *t = nt_json_token(json, index);
    if (!t || t->type != NT_JSON_STRING || (!out && capacity)) return NT_RESULT_INVALID_ARGUMENT;
    size_t at = t->start + 1, n = 0;
    while (at < t->end - 1) {
        uint32_t value;
        if (!scalar(json->text, t->end - 1, &at, &value)) return NT_RESULT_INVALID_ARGUMENT;
        if (n < capacity) out[n] = value;
        n++;
    }
    if (count) *count = n;
    return n > capacity ? NT_RESULT_INSUFFICIENT_BUFFER : NT_RESULT_OK;
}

static size_t encode(uint32_t c, char *out)
{
    if (c < 128) { out[0] = (char)c; return 1; }
    if (c < 2048) { out[0] = (char)(0xc0 | (c >> 6)); out[1] = (char)(0x80 | (c & 63)); return 2; }
    if (c < 65536) {
        out[0] = (char)(0xe0 | (c >> 12)); out[1] = (char)(0x80 | ((c >> 6) & 63)); out[2] = (char)(0x80 | (c & 63));
        return 3;
    }
    out[0] = (char)(0xf0 | (c >> 18)); out[1] = (char)(0x80 | ((c >> 12) & 63));
    out[2] = (char)(0x80 | ((c >> 6) & 63)); out[3] = (char)(0x80 | (c & 63));
    return 4;
}

NtResult nt_json_string(const NtJson *json, uint32_t index, char *out, size_t capacity, size_t *length)
{
    const NtJsonToken *t = nt_json_token(json, index);
    if (!t || t->type != NT_JSON_STRING || !out || !capacity) return NT_RESULT_INVALID_ARGUMENT;
    size_t at = t->start + 1, k = 0;
    while (at < t->end - 1) {
        uint32_t c;
        char bytes[4];
        if (!scalar(json->text, t->end - 1, &at, &c) || c == 0) return NT_RESULT_INVALID_ARGUMENT;
        const size_t need = encode(c, bytes);
        if (k + need >= capacity) return NT_RESULT_INSUFFICIENT_BUFFER;
        memcpy(out + k, bytes, need);
        k += need;
    }
    out[k] = 0;
    if (length) *length = k;
    return NT_RESULT_OK;
}

bool nt_json_string_equal(const NtJson *json, uint32_t index, const char *utf8)
{
    const NtJsonToken *t = nt_json_token(json, index);
    if (!t || t->type != NT_JSON_STRING || !utf8) return false;
    size_t at = t->start + 1, k = 0;
    const size_t n = strlen(utf8);
    while (at < t->end - 1) {
        uint32_t c;
        char bytes[4];
        if (!scalar(json->text, t->end - 1, &at, &c)) return false;
        const size_t need = encode(c, bytes);
        if (k + need > n || memcmp(utf8 + k, bytes, need)) return false;
        k += need;
    }
    return k == n;
}

uint32_t nt_json_field(const NtJson *json, uint32_t object, const char *key)
{
    const NtJsonToken *t = nt_json_token(json, object);
    if (!t || t->type != NT_JSON_OBJECT || !key) return NT_JSON_NONE;
    for (uint32_t k = object + 1; k < t->next; k = json->tokens[k + 1].next)
        if (nt_json_string_equal(json, k, key)) return k + 1;
    return NT_JSON_NONE;
}

static bool strings_equal(const NtJson *a, uint32_t ai, const NtJson *b, uint32_t bi)
{
    const NtJsonToken *l = &a->tokens[ai], *r = &b->tokens[bi];
    size_t x = l->start + 1, y = r->start + 1;
    while (x < l->end - 1 && y < r->end - 1) {
        uint32_t p, q;
        if (!scalar(a->text, l->end - 1, &x, &p) || !scalar(b->text, r->end - 1, &y, &q) || p != q) return false;
    }
    return x == l->end - 1 && y == r->end - 1;
}

bool nt_json_equal(const NtJson *a, uint32_t ai, const NtJson *b, uint32_t bi)
{
    const NtJsonToken *x = nt_json_token(a, ai), *y = nt_json_token(b, bi);
    if (!x || !y || x->type != y->type) return false;
    switch (x->type) {
    case NT_JSON_NUMBER: return x->number == y->number;
    case NT_JSON_TRUE: case NT_JSON_FALSE: case NT_JSON_NULL: return true;
    case NT_JSON_STRING: return strings_equal(a, ai, b, bi);
    case NT_JSON_ARRAY: {
        if (x->count != y->count) return false;
        for (uint32_t l = ai + 1, r = bi + 1, k = 0; k < x->count; k++, l = a->tokens[l].next, r = b->tokens[r].next)
            if (!nt_json_equal(a, l, b, r)) return false;
        return true;
    }
    case NT_JSON_OBJECT: {
        if (x->count != y->count) return false;
        for (uint32_t l = ai + 1, k = 0; k < x->count; k++, l = a->tokens[l + 1].next) {
            uint32_t match = NT_JSON_NONE;
            for (uint32_t r = bi + 1, n = 0; n < y->count; n++, r = b->tokens[r + 1].next)
                if (strings_equal(a, l, b, r)) { match = r; break; }
            if (match == NT_JSON_NONE || !nt_json_equal(a, l + 1, b, match + 1)) return false;
        }
        return true;
    }
    }
    return false;
}

/* ---- writer ---- */

struct NtJsonWriter {
    NtAllocator allocator;
    char *data;
    size_t length, capacity, limit;
    NtResult status;
    uint32_t depth;
    uint64_t comma, keyed, object; /* Per level: a member was written; a key awaits its value; braces. */
};

NtResult nt_json_writer_create(const NtAllocator *allocator, size_t limit, NtJsonWriter **out)
{
    NtAllocator a;
    if (!out || !nt_allocator_get(allocator, &a)) return NT_RESULT_INVALID_ARGUMENT;
    NtJsonWriter *w = (NtJsonWriter *)nt_heap_zalloc(&a, sizeof *w);
    if (!w) return NT_RESULT_ALLOCATION_FAILED;
    w->allocator = a;
    w->limit = limit ? limit : STOCK_BYTES;
    *out = w;
    return NT_RESULT_OK;
}

void nt_json_writer_destroy(NtJsonWriter *writer)
{
    if (!writer) return;
    NtAllocator a = writer->allocator;
    nt_heap_free(&a, writer->data);
    nt_heap_free(&a, writer);
}

void nt_json_writer_reset(NtJsonWriter *writer)
{
    if (!writer) return;
    writer->length = 0;
    writer->status = NT_RESULT_OK;
    writer->depth = 0;
    writer->comma = writer->keyed = writer->object = 0;
    if (writer->data) writer->data[0] = 0;
}

NtResult nt_json_writer_status(const NtJsonWriter *writer)
{
    return writer ? writer->status : NT_RESULT_INVALID_ARGUMENT;
}

NtByteView nt_json_writer_view(const NtJsonWriter *writer)
{
    return writer && writer->data ? (NtByteView){writer->data, writer->length} : (NtByteView){"", 0};
}

static NtResult put(NtJsonWriter *w, const char *bytes, size_t n)
{
    if (w->status) return w->status;
    if (n > w->limit || w->length > w->limit - n) return w->status = NT_RESULT_OUT_OF_RANGE;
    if (w->length + n + 1 > w->capacity) {
        size_t next = w->capacity ? w->capacity : 256;
        while (next < w->length + n + 1) next *= 2;
        char *grown = (char *)nt_heap_resize(&w->allocator, w->data, next);
        if (!grown) return w->status = NT_RESULT_ALLOCATION_FAILED;
        w->data = grown;
        w->capacity = next;
    }
    memcpy(w->data + w->length, bytes, n);
    w->length += n;
    w->data[w->length] = 0;
    return NT_RESULT_OK;
}

/* Prepare to write one value at the current level. */
static NtResult value(NtJsonWriter *w)
{
    if (w->status) return w->status;
    const uint64_t bit = w->depth ? 1ull << ((w->depth - 1) & 63) : 0;
    if (bit && (w->keyed & bit)) { w->keyed &= ~bit; return NT_RESULT_OK; }
    if (bit && (w->comma & bit)) return put(w, ",", 1);
    if (bit) w->comma |= bit;
    return NT_RESULT_OK;
}

NtResult nt_json_write_begin(NtJsonWriter *writer, char bracket)
{
    if (!writer || (bracket != '{' && bracket != '[')) return NT_RESULT_INVALID_ARGUMENT;
    if (writer->depth >= 64) return writer->status = NT_RESULT_OUT_OF_RANGE;
    if (value(writer) || put(writer, &bracket, 1)) return writer->status;
    writer->depth++;
    const uint64_t bit = 1ull << (writer->depth - 1);
    writer->comma &= ~bit;
    writer->keyed &= ~bit;
    if (bracket == '{') writer->object |= bit; else writer->object &= ~bit;
    return NT_RESULT_OK;
}

NtResult nt_json_write_end(NtJsonWriter *writer)
{
    if (!writer || !writer->depth) return NT_RESULT_INVALID_ARGUMENT;
    if (writer->status) return writer->status;
    const uint64_t bit = 1ull << (writer->depth - 1);
    if (writer->keyed & bit) return writer->status = NT_RESULT_INVALID_ARGUMENT;
    const char close = (writer->object & bit) ? '}' : ']';
    writer->depth--;
    return put(writer, &close, 1);
}

NtResult nt_json_write_key(NtJsonWriter *writer, const char *key)
{
    if (!writer || !key || !writer->depth) return NT_RESULT_INVALID_ARGUMENT;
    const uint64_t bit = 1ull << (writer->depth - 1);
    if (!(writer->object & bit) || (writer->keyed & bit)) return writer->status = NT_RESULT_INVALID_ARGUMENT;
    if (nt_json_write_text(writer, key) || put(writer, ":", 1)) return writer->status;
    writer->keyed |= bit;
    return NT_RESULT_OK;
}

static bool utf8_valid(NtByteView s)
{
    size_t at = 0;
    while (at < s.count) {
        const uint8_t c = (uint8_t)s.data[at];
        int n;
        uint32_t v, min;
        if (c < 128) { at++; continue; }
        if (c >= 0xc2 && c <= 0xdf) { n = 1; min = 128; v = c & 31; }
        else if (c >= 0xe0 && c <= 0xef) { n = 2; min = 2048; v = c & 15; }
        else if (c >= 0xf0 && c <= 0xf4) { n = 3; min = 65536; v = c & 7; }
        else return false;
        if (s.count - at - 1 < (size_t)n) return false;
        for (int i = 1; i <= n; i++) {
            const uint8_t b = (uint8_t)s.data[at + (size_t)i];
            if ((b & 0xc0) != 0x80) return false;
            v = (v << 6) | (b & 63);
        }
        if (v < min || v > 0x10ffff || (v >= 0xd800 && v <= 0xdfff)) return false;
        at += (size_t)n + 1;
    }
    return true;
}

NtResult nt_json_write_string(NtJsonWriter *writer, NtByteView utf8)
{
    if (!writer || (!utf8.data && utf8.count)) return NT_RESULT_INVALID_ARGUMENT;
    if (!utf8_valid(utf8)) return writer->status = NT_RESULT_INVALID_ARGUMENT;
    if (value(writer) || put(writer, "\"", 1)) return writer->status;
    size_t run = 0;
    for (size_t i = 0; i < utf8.count; i++) {
        const uint8_t c = (uint8_t)utf8.data[i];
        if (c >= 32 && c != '"' && c != '\\') continue;
        if (put(writer, utf8.data + run, i - run)) return writer->status;
        char escape[8];
        const char *named = c == '"' ? "\\\"" : c == '\\' ? "\\\\" : c == '\n' ? "\\n" : c == '\r' ? "\\r" :
                            c == '\t' ? "\\t" : c == 8 ? "\\b" : c == 12 ? "\\f" : NULL;
        if (!named) { snprintf(escape, sizeof escape, "\\u%04x", c); named = escape; }
        if (put(writer, named, strlen(named))) return writer->status;
        run = i + 1;
    }
    if (run < utf8.count && put(writer, utf8.data + run, utf8.count - run)) return writer->status;
    return put(writer, "\"", 1);
}

NtResult nt_json_write_text(NtJsonWriter *writer, const char *utf8)
{
    if (!utf8) return NT_RESULT_INVALID_ARGUMENT;
    return nt_json_write_string(writer, (NtByteView){utf8, strlen(utf8)});
}

NtResult nt_json_write_number(NtJsonWriter *writer, double number)
{
    if (!writer) return NT_RESULT_INVALID_ARGUMENT;
    char text[1100];
    size_t n;
    if (nt_json_number_format(number, text, sizeof text, &n)) return writer->status = NT_RESULT_OUT_OF_RANGE;
    if (value(writer)) return writer->status;
    return put(writer, text, n);
}

NtResult nt_json_write_integer(NtJsonWriter *writer, int64_t number)
{
    if (!writer) return NT_RESULT_INVALID_ARGUMENT;
    char text[32];
    const int n = snprintf(text, sizeof text, "%lld", (long long)number);
    if (value(writer)) return writer->status;
    return put(writer, text, (size_t)n);
}

NtResult nt_json_write_bool(NtJsonWriter *writer, bool flag)
{
    if (!writer) return NT_RESULT_INVALID_ARGUMENT;
    if (value(writer)) return writer->status;
    return flag ? put(writer, "true", 4) : put(writer, "false", 5);
}

NtResult nt_json_write_null(NtJsonWriter *writer)
{
    if (!writer) return NT_RESULT_INVALID_ARGUMENT;
    if (value(writer)) return writer->status;
    return put(writer, "null", 4);
}

NtResult nt_json_write_raw(NtJsonWriter *writer, NtByteView json)
{
    if (!writer || !json.data || !json.count) return NT_RESULT_INVALID_ARGUMENT;
    if (value(writer)) return writer->status;
    return put(writer, json.data, json.count);
}

static int base64_value(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 :
           c == '+' ? 62 : c == '/' ? 63 : -1;
}

NtResult nt_base64_decode(NtByteView text, void *out, size_t capacity, size_t *count)
{
    if ((!text.data && text.count) || !count || text.count % 4) return NT_RESULT_INVALID_ARGUMENT;
    const unsigned char *in = (const unsigned char *)text.data;
    size_t pad = 0;
    if (text.count && in[text.count - 1] == '=') pad++;
    if (text.count > 1 && in[text.count - 2] == '=') pad++;
    const size_t n = text.count / 4 * 3 - pad;
    for (size_t i = 0; i < text.count - pad; i++) if (base64_value(in[i]) < 0) return NT_RESULT_INVALID_ARGUMENT;
    if (pad == 2 && (base64_value(in[text.count - 3]) & 15)) return NT_RESULT_INVALID_ARGUMENT;
    if (pad == 1 && (base64_value(in[text.count - 2]) & 3)) return NT_RESULT_INVALID_ARGUMENT;
    if (!out) { *count = n; return NT_RESULT_OK; }
    if (capacity < n) return NT_RESULT_OUT_OF_RANGE;
    unsigned char *o = out;
    size_t at = 0;
    for (size_t i = 0; i < text.count; i += 4) {
        const uint32_t v = (uint32_t)base64_value(in[i]) << 18 | (uint32_t)base64_value(in[i + 1]) << 12 |
                           (uint32_t)(in[i + 2] == '=' ? 0 : base64_value(in[i + 2])) << 6 |
                           (uint32_t)(in[i + 3] == '=' ? 0 : base64_value(in[i + 3]));
        if (at < n) o[at++] = (unsigned char)(v >> 16);
        if (at < n) o[at++] = (unsigned char)(v >> 8);
        if (at < n) o[at++] = (unsigned char)v;
    }
    *count = n;
    return NT_RESULT_OK;
}
