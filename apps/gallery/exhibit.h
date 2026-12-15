#ifndef NOCTURNE_GALLERY_EXHIBIT_H
#define NOCTURNE_GALLERY_EXHIBIT_H

#include "nk.h"

#include <nocturne/scene.h>

/* An exhibit is a scene document: plain JSON commands over the SDK's stock
 * components, plus an optional feed that keeps it supplied with live data.
 * The same document plays in every language binding; only the feed is
 * rewritten (see apps/exhibits/<id>/). */
typedef struct Exhibit Exhibit;

enum { LANG_C, LANG_RUST, LANG_GO, LANG_PYTHON, LANG_TYPESCRIPT, LANG_WASM, LANG_COUNT };
extern const char *const language_names[LANG_COUNT];

typedef struct ExhibitSpec {
    const char *id, *title, *line, *medium;
    int story;
    const char *document;                       /* {"size", "timeUs", "steps": [...]} */
    void (*open)(Exhibit *exhibit);             /* register callbacks, allocate data */
    void (*feed)(Exhibit *exhibit, NtTimeUs now);
    void (*close)(Exhibit *exhibit);
    /* Optional: sees every event before the scene does (pointer positions
     * in the exhibit's cells); true keeps it from the scene. For the keys a
     * screen binds whatever element has the focus. */
    bool (*input)(Exhibit *exhibit, const NtEvent *event);
    /* Optional: Escape, which leaves the piece, is asked for here first;
     * true when the screen had something of its own to close. */
    bool (*back)(Exhibit *exhibit);
    const char *code[LANG_COUNT];               /* the feed in each language, for the sheet of source code */
    /* Featured exhibits are the ones the website's front page shows. Ours all
     * are, unless one says it is not. */
    bool not_featured;
} ExhibitSpec;

struct Exhibit {
    const ExhibitSpec *spec;
    NtScene *scene;
    const NtFrame *frame;
    NtCellSize size;
    NtTimeUs born, last_feed, moved;            /* moved: when the hall last advanced it */
    bool started, failed;
    char error[240];
    int palette;                                /* the page palette the scene is drawn in; at first the spec's story */
    bool card;                                  /* the hall shows it as a small card and nobody has stepped in; a room that holds private
                                                   writing keeps it covered. Zero where no hall hangs it. */
    bool visited;                               /* somebody has stepped into it in a hall and is there */
    bool away;                                  /* another thread advances it (side.h); still is its last picture meanwhile */
    bool still_fresh;                           /* still shows what frame does */
    NtFrame *still;
    char *words;                                /* room for a command and for the same in another palette */
    double spent[3];                            /* milliseconds in the feed, the advance and the render, and how often */
    unsigned long advances;
    void *data;
};

size_t exhibit_count(void);
const ExhibitSpec *exhibit_spec(size_t index);

bool exhibit_open(Exhibit *exhibit, const ExhibitSpec *spec);
void exhibit_close(Exhibit *exhibit);
/* Run the feed, advance the scene's clock and render it at size. */
void exhibit_advance(Exhibit *exhibit, NtTimeUs now, NtCellSize size);
/* What to show of it: its frame, or its last picture while it is away. NULL before the first. */
const NtFrame *exhibit_shown(const Exhibit *exhibit);
/* A copy of its frame that outlives the next advance; NULL without one. The caller destroys it. */
NtFrame *exhibit_picture(const Exhibit *exhibit);
bool exhibit_dispatch(Exhibit *exhibit, const NtEvent *event);
/* Redraw the exhibit in another of the SDK's page palettes, keeping its
 * state: every colour of the palette it is drawn in becomes the same role
 * of the new one (nt_page_palette_recolor over a snapshot, restored), and
 * the feed's later commands are redrawn the same way. */
bool exhibit_recolor(Exhibit *exhibit, int palette);
/* One scene command, printf-style. False (and exhibit->error) when the scene refuses it. */
bool exhibit_command(Exhibit *exhibit, const char *format, ...);

/* Print what the exhibits closed so far have cost. */
void exhibit_profile(void);

#endif
