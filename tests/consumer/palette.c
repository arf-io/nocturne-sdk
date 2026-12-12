/* Palette sets: decoding, lookup, malformed JSON and allocation failure.
 *   nocturne_palette --dump < palettes.json
 * prints "id background ink color..." per palette (hex), for comparison
 * with a reference JSON reader.
 *   nocturne_palette --shipped palettes/nocturne.json
 * checks the palettes the SDK ships. */
#include <nocturne/palette.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

#define TEXT(s) ((NtByteView){(s), sizeof(s) - 1})

static const char sample[] =
    "[{\"id\": \"dusk\", \"name\": \"Dusk \\u2014 \\ud83c\\udf19\", \"group\": \"g\", \"background\": \"#11100e\",\n"
    "  \"ink\": \"#E2D9C9\", \"colors\": [\"#31354f\", 6649465, \"#abc\"], \"note\": \"\", \"extra\": {\"x\": [1, 2.5e3, null]}},\n"
    " {\"id\": \"plain\", \"colors\": [0]}]";

typedef struct Budget { long remaining, live; } Budget;
static void *allocate(void *c, size_t bytes, size_t alignment)
{
    Budget *b = c;
    (void)alignment;
    if (b->remaining == 0) return NULL;
    if (b->remaining > 0) --b->remaining;
    ++b->live;
    return malloc(bytes);
}
static void release(void *c, void *address, size_t bytes, size_t alignment)
{
    (void)bytes; (void)alignment;
    --((Budget *)c)->live;
    free(address);
}

static uint32_t rgb(NtRgba c) { return (uint32_t)c.red << 16 | (uint32_t)c.green << 8 | c.blue; }

static NtResult decode(const char *json, size_t length, const NtPaletteLimits *limits)
{
    NtPaletteSet *set = NULL;
    const NtResult r = nt_palette_set_decode_json((NtByteView){json, length}, limits, NULL, &set);
    CHECK((set != NULL) == (r == NT_RESULT_OK));
    nt_palette_set_destroy(set);
    return r;
}

static void valid(void)
{
    NtPaletteSet *set;
    CHECK(nt_palette_set_decode_json(TEXT(sample), NULL, NULL, &set) == NT_RESULT_OK);
    CHECK(nt_palette_set_count(set) == 2);
    NtNamedPalette p;
    CHECK(nt_palette_set_find(set, TEXT("dusk"), &p) == NT_RESULT_OK);
    CHECK(p.name.count == strlen("Dusk \xe2\x80\x94 \xf0\x9f\x8c\x99") &&
          !memcmp(p.name.data, "Dusk \xe2\x80\x94 \xf0\x9f\x8c\x99", p.name.count));
    CHECK(rgb(p.background) == 0x11100e && rgb(p.ink) == 0xe2d9c9 && p.ink.alpha == 255 && p.note.count == 0);
    CHECK(p.colors.count == 3 && rgb(p.colors.colors[0]) == 0x31354f && rgb(p.colors.colors[1]) == 6649465 &&
          rgb(p.colors.colors[2]) == 0xaabbcc);
    CHECK(nt_palette_set_entry(set, 1, &p) == NT_RESULT_OK && p.background.alpha == 0 && p.colors.count == 1);
    CHECK(nt_palette_set_entry(set, 2, &p) == NT_RESULT_OUT_OF_RANGE);
    CHECK(nt_palette_set_find(set, TEXT("none"), &p) == NT_RESULT_OUT_OF_RANGE);
    nt_palette_set_destroy(set);

    NtRgba c;
    CHECK(nt_palette_xterm(196, &c) == NT_RESULT_OK && rgb(c) == 0xff0000);
    CHECK(nt_palette_xterm(232, &c) == NT_RESULT_OK && rgb(c) == 0x080808);
    CHECK(nt_palette_xterm(11, &c) == NT_RESULT_OK && rgb(c) == 0xffff55);
    CHECK(nt_palette_xterm(256, &c) == NT_RESULT_OUT_OF_RANGE);
    CHECK(nt_color_parse_hex(TEXT("#12345"), &c) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_color_parse_hex(TEXT("#12345g"), &c) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(decode("[]", 2, NULL) == NT_RESULT_OK);
}

static void malformed(void)
{
    static const char *const bad[] = {
        "", "{}", "[{}]", "[{\"id\": \"a\"}]", "[{\"colors\": [1]}]", "[{\"id\": \"\", \"colors\": [1]}]",
        "[{\"id\": \"a\", \"colors\": []}]", "[{\"id\": \"a\", \"colors\": [16777216]}]",
        "[{\"id\": \"a\", \"colors\": [1.5]}]", "[{\"id\": \"a\", \"colors\": [-1]}]",
        "[{\"id\": \"a\", \"colors\": [\"#1234567\"]}]", "[{\"id\": \"a\", \"id\": \"b\", \"colors\": [1]}]",
        "[{\"id\": \"a\", \"colors\": [1]}, {\"id\": \"a\", \"colors\": [2]}]",
        "[{\"id\": \"a\\ud800\", \"colors\": [1]}]", "[{\"id\": \"\x80\", \"colors\": [1]}]",
        "[{\"id\": \"a\", \"colors\": [01]}]", "[{\"id\": \"a\", \"colors\": [1],}]", "[{\"id\": 1, \"colors\": [1]}]",
        "[{\"id\": \"a\", \"colors\": [1]}] x", "[{\"id\": \"a\nb\", \"colors\": [1]}]",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        const NtResult r = decode(bad[i], strlen(bad[i]), NULL);
        if (r != NT_RESULT_INVALID_ARGUMENT) {
            fprintf(stderr, "case %zu: %d\n", i, (int)r);
            exit(EXIT_FAILURE);
        }
    }
    char deep[300];
    size_t n = 0;
    n += (size_t)snprintf(deep, sizeof deep, "[{\"id\": \"a\", \"colors\": [1], \"x\": ");
    for (int i = 0; i < 100; ++i) deep[n++] = '[';
    for (int i = 0; i < 100; ++i) deep[n++] = ']';
    n += (size_t)snprintf(deep + n, sizeof deep - n, "}]");
    CHECK(decode(deep, n, NULL) == NT_RESULT_OUT_OF_RANGE);
    const NtPaletteLimits one = {.max_palettes = 1, .max_colors = 2};
    CHECK(decode(sample, sizeof sample - 1, &one) == NT_RESULT_OUT_OF_RANGE);
    const NtPaletteLimits few = {.max_palettes = 8, .max_colors = 2};
    CHECK(decode(sample, sizeof sample - 1, &few) == NT_RESULT_OUT_OF_RANGE);

    for (size_t cut = 0; cut < sizeof sample - 1; ++cut) CHECK(decode(sample, cut, NULL) != NT_RESULT_OK);
    unsigned long long state = 2030;
    char buffer[sizeof sample];
    for (int round = 0; round < 20000; ++round) {
        memcpy(buffer, sample, sizeof sample);
        for (int f = 0; f < 1 + round % 4; ++f) {
            state ^= state << 13; state ^= state >> 7; state ^= state << 17;
            buffer[state % (sizeof sample - 1)] ^= (char)(1u << (state >> 40) % 8);
        }
        NtPaletteSet *set = NULL;
        const NtResult r = nt_palette_set_decode_json((NtByteView){buffer, sizeof sample - 1}, NULL, NULL, &set);
        CHECK(r == NT_RESULT_OK || r == NT_RESULT_INVALID_ARGUMENT || r == NT_RESULT_OUT_OF_RANGE);
        if (set) {
            NtNamedPalette p;
            for (size_t i = 0; i < nt_palette_set_count(set); ++i)
                CHECK(nt_palette_set_entry(set, i, &p) == NT_RESULT_OK && p.id.count && p.colors.count);
        }
        nt_palette_set_destroy(set);
    }
    for (long fail = 0;; ++fail) {
        Budget budget = {fail, 0};
        const NtAllocator counted = {.context = &budget, .allocate = allocate, .release = release};
        NtPaletteSet *set = NULL;
        const NtResult r = nt_palette_set_decode_json(TEXT(sample), NULL, &counted, &set);
        if (r == NT_RESULT_OK) {
            nt_palette_set_destroy(set);
            CHECK(budget.live == 0 && fail == 4);
            break;
        }
        CHECK(r == NT_RESULT_ALLOCATION_FAILED && budget.live == 0 && !set);
    }
}

static int dump(void)
{
    size_t capacity = 1 << 16, length = 0;
    char *bytes = malloc(capacity);
    for (size_t got; bytes && (got = fread(bytes + length, 1, capacity - length, stdin)) > 0;) {
        length += got;
        if (length == capacity) bytes = realloc(bytes, capacity *= 2);
    }
    NtPaletteSet *set;
    if (!bytes || nt_palette_set_decode_json((NtByteView){bytes, length}, NULL, NULL, &set) != NT_RESULT_OK) return 1;
    for (size_t i = 0; i < nt_palette_set_count(set); ++i) {
        NtNamedPalette p;
        nt_palette_set_entry(set, i, &p);
        printf("%.*s %06x %06x", (int)p.id.count, p.id.data, rgb(p.background), rgb(p.ink));
        for (size_t k = 0; k < p.colors.count; ++k) printf(" %06x", rgb(p.colors.colors[k]));
        printf("\n");
    }
    nt_palette_set_destroy(set);
    free(bytes);
    return 0;
}

/* The palettes the SDK ships: forty-eight in eleven groups, each with a name, four to sixteen opaque colours, and an
 * ink that reads on its background. */
static int shipped(const char *path)
{
    static char text[1 << 16];
    FILE *file = fopen(path, "rb");
    CHECK(file);
    const size_t length = fread(text, 1, sizeof text, file);
    CHECK(feof(file) && !ferror(file));
    fclose(file);
    NtPaletteSet *set = NULL;
    CHECK(nt_palette_set_decode_json((NtByteView){text, length}, NULL, NULL, &set) == NT_RESULT_OK);
    CHECK(nt_palette_set_count(set) == 48);
    NtNamedPalette p, before = {0};
    int groups = 0;
    for (size_t i = 0; i < nt_palette_set_count(set); ++i) {
        CHECK(nt_palette_set_entry(set, i, &p) == NT_RESULT_OK);
        CHECK(p.id.count && p.name.count && p.group.count);
        CHECK(p.colors.count >= 4 && p.colors.count <= 16);
        CHECK(p.background.alpha == 255 && p.ink.alpha == 255);
        CHECK(p.ink.red > p.background.red + 128 && p.ink.green > p.background.green + 128);
        for (size_t k = 0; k < p.colors.count; ++k) CHECK(p.colors.colors[k].alpha == 255);
        if (!i || p.group.count != before.group.count || memcmp(p.group.data, before.group.data, p.group.count)) ++groups;
        before = p;
    }
    CHECK(groups == 11);
    CHECK(nt_palette_set_find(set, TEXT("molten-lava"), &p) == NT_RESULT_OK && p.colors.count == 5 && rgb(p.colors.colors[3]) == 0xee7f2d);
    CHECK(nt_palette_set_find(set, TEXT("ansi16"), &p) == NT_RESULT_OK && p.colors.count == 16);
    nt_palette_set_destroy(set);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--shipped")) return shipped(argv[2]);
    if (argc == 2 && !strcmp(argv[1], "--dump")) return dump();
    valid();
    malformed();
    return 0;
}
