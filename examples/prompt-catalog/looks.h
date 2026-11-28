#ifndef PROMPT_CATALOG_LOOKS_H
#define PROMPT_CATALOG_LOOKS_H

/* The prompt catalogue's formulas, shared with the scene-json runner. */
#include <nocturne/prompt.h>

/* The old compact caret breathes: 0xaaa0a2 tinted into the cell at
 * 0.25 + 0.15 sin(t / 12000 degrees). */
NtResult prompt_breathe(void *user, NtCaretState *caret);
/* The header bar: 0x0b1118 mixed in at 0.9 beneath the label. */
NtResult prompt_header_fill(void *user, NtPaintContext *paint, NtCellSize size);

#endif
