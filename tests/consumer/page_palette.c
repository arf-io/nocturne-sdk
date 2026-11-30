/* The stock page palettes (<nocturne/page_palette.h>): every name resolves,
 * every palette has sixteen opaque roles that differ from each other, dark
 * pages with type that reads (each weight lighter than the last, all
 * lighter than the paper); and recolor maps each role of one palette to
 * the same role of another in any text, keeping alpha digits and leaving
 * every other colour and longer hex runs alone. */
#include <nocturne/page_palette.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) do { if (!(condition)) { ++failures; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static double light(NtRgba c) { return .2126 * c.red + .7152 * c.green + .0722 * c.blue; }

static void palettes(void)
{
    static const char *const names[] = {"velvet", "tidal", "copper", "pearl", "ember", "moss", "dusk", "frost"};
    CHECK(nt_page_palette_count() == 8);
    for (size_t i = 0; i < nt_page_palette_count(); ++i) {
        NtPagePalette p;
        size_t index = 99;
        OK(nt_page_palette_get(i, &p));
        CHECK(!strcmp(p.name, names[i]) && p.title && p.title[0] && p.subtitle && p.subtitle[0]);
        OK(nt_page_palette_find(p.name, &index));
        CHECK(index == i);
        for (int r = 0; r < NT_PAGE_ROLES; ++r) {
            CHECK(p.roles[r].alpha == 255);
            for (int q = 0; q < r; ++q) CHECK(memcmp(&p.roles[r], &p.roles[q], sizeof p.roles[r]) != 0);
        }
        CHECK(light(p.roles[NT_PAGE_INK]) < 30);
        for (int r = NT_PAGE_DEEP; r <= NT_PAGE_BRIGHT; ++r) CHECK(light(p.roles[r]) > light(p.roles[r - 1]));
    }
    NtPagePalette p;
    size_t index;
    CHECK(nt_page_palette_get(8, &p) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_page_palette_find("aurora", &index) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_page_palette_find(NULL, &index) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(!strcmp(nt_page_role_name(NT_PAGE_INK), "ink") && !strcmp(nt_page_role_name(NT_PAGE_BAD), "bad") &&
          nt_page_role_name(NT_PAGE_ROLES) == NULL);
    printf("page palettes: 8 resolve by name, 16 distinct opaque roles each, type lighter weight by weight\n");
}

static void recolor(void)
{
    NtPagePalette velvet, ember;
    OK(nt_page_palette_get(0, &velvet));
    OK(nt_page_palette_get(4, &ember));
    const char *text = "{\"fill\":\"#0c0d16\",\"ink\":\"#AF88BB\",\"glass\":\"#11121dcc\",\"other\":\"#123456\",\"long\":\"#0c0d16ff00\","
                       "\"id\":\"#0c0d1\",\"end\":\"#e07a86\"}";
    char out[512];
    size_t written = 0;
    OK(nt_page_palette_recolor(&velvet, &ember, (NtByteView){text, strlen(text)}, out, sizeof out, &written));
    const char *expected = "{\"fill\":\"#140b0c\",\"ink\":\"#e08a4f\",\"glass\":\"#1c1012cc\",\"other\":\"#123456\",\"long\":\"#0c0d16ff00\","
                           "\"id\":\"#0c0d1\",\"end\":\"#ea7a74\"}";
    CHECK(!strcmp(out, expected) && written == strlen(expected));
    if (strcmp(out, expected)) fprintf(stderr, "got %s\n", out);
    /* Back again gives the text in lower case. */
    char back[512];
    OK(nt_page_palette_recolor(&ember, &velvet, (NtByteView){out, written}, back, sizeof back, &written));
    CHECK(strstr(back, "\"fill\":\"#0c0d16\"") && strstr(back, "\"ink\":\"#af88bb\"") && strstr(back, "\"glass\":\"#11121dcc\""));
    /* Too small: the length it needs, a terminated prefix. */
    char small[8];
    CHECK(nt_page_palette_recolor(&velvet, &ember, (NtByteView){text, strlen(text)}, small, sizeof small, &written) == NT_RESULT_OUT_OF_RANGE);
    CHECK(written == strlen(expected) && small[7] == 0 && !strncmp(small, expected, 7));
    CHECK(nt_page_palette_recolor(&velvet, &ember, (NtByteView){text, strlen(text)}, NULL, 0, &written) == NT_RESULT_OUT_OF_RANGE &&
          written == strlen(expected));
    CHECK(nt_page_palette_recolor(NULL, &ember, (NtByteView){text, 3}, out, sizeof out, &written) == NT_RESULT_INVALID_ARGUMENT);
    printf("page palettes: recolor maps roles in text, keeps alpha, leaves other colours and longer runs\n");
}

int main(void)
{
    palettes();
    recolor();
    if (failures) fprintf(stderr, "%d failures\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
