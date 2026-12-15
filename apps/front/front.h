/* What the front is made of. main.c has what every host shows alike: the sky, the word, the lines under it, the doors
 * and the input. What hangs below them is a view of its own: wall.c in a terminal or a window, where two exhibits run
 * in this program's own cells, and page.c on a web page, which has the room and the pixels to run them as programs of
 * their own at the size of a real screen. A build has one of the two (CMakeLists.txt). */
#ifndef NOCTURNE_FRONT_H
#define NOCTURNE_FRONT_H

#include "nk.h"
#include "nk_sky.h"

#include <nocturne/text_transition.h>

#define PI 3.14159265358979323846

enum { HIT_DOOR = 1, HIT_VIEW };        /* a view's own targets are HIT_VIEW and up */
enum { DOOR_COUNT = 4 };

typedef struct Front {
    NtTextLayout *notice_layout;
    NtTextTransition *notice_show, *notice_hide;
    int notice_index, notice_x, notice_y, notice_w;
    NtTree *tree;
    NtNodeId node;
    NkSky *sky;
    NtTimeUs now;
    NtCellSize size;
    NkHits hits;
    NkDots dots;
    bool pointer_in;
    NkSpring light_x, light_y;
    int hover_id, hover_data;
    NkSpring door_glow[DOOR_COUNT];
} Front;

/* ---- what main.c has for both views ---------------------------------- */

/* When the pen goes down, and when the line that keeps changing first says something, how long each statement has and
 * when it begins to leave. */
#define FRONT_PEN_DOWN 0.5
static const NtTimeUs NOTICE_FIRST_US = 4600000, NOTICE_TURN_US = 7200000, NOTICE_LEAVE_US = 5400000;
extern const char FRONT_WORD[];

/* A letter is a pen path in a unit box, y downward: segments in the order a hand would draw them. */
typedef struct Segment { double x0, y0, x1, y1; } Segment;
typedef struct Path { Segment s[40]; int n; } Path;
Path front_letter(char c);
/* Each letter starts LETTER_DELAY seconds after the one before it and is drawn in LETTER_TIME; the space between two
 * letters is LETTER_GAP of a letter. */
#define LETTER_DELAY 0.14
#define LETTER_TIME 1.15
#define LETTER_GAP 0.42
/* Where the light that crosses the finished word is at t seconds, as a share of the word's width. */
double front_sweep(double t);

/* The word in braille at (x, y), w by h cells, and a glow at each pen that is still moving. False: out of memory. */
bool front_word(Front *front, NkInk *ink, int x, int y, int w, int h, double pen);
/* What it is, and the languages, at rows y and y + 1. Returns how far the second line has faded in. */
double front_claim(const NkInk *ink, int w, int y, double pen);
/* The statement of the moment at row y and the name of its transition under it. */
void front_notice(Front *front, NkInk *ink, int w, int h, int y);
void front_notice_free(Front *front);
/* The name, with so many cells between its letters, and the doors on row 1. */
void front_top(Front *front, const NkInk *ink, int w, int spacing);

/* ---- what a view has ------------------------------------------------- */

/* Takes its own flags out of argv. False when there is nothing to open with. */
bool view_open(Front *front, int *argc, char **argv);
void view_close(Front *front);
/* Once the front's node is mounted. */
bool view_mount(Front *front);
/* Before the tree is ticked and painted: advance, and invalidate what changed. */
void view_frame(Front *front, NtTimeUs now, NtCellSize size);
NtResult view_layout(Front *front, NtLayoutContext *context, NtCellSize size);
NtResult view_paint(Front *front, NkInk *ink);
void view_hover(Front *front, int id, int data, NtTimeUs now);
void view_press(Front *front, const NkHit *hit, NtTimeUs now);
bool view_key(Front *front, uint32_t key, NtTimeUs now);

#endif
