#ifndef NOCTURNE_SCENE_FEED_H
#define NOCTURNE_SCENE_FEED_H

#include <nocturne/scene.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Live data for a scene, described as data. A list names, for each live
 * value, the element and option it writes and where the value comes from;
 * nt_scene_feeds_run turns the list into scene commands before each
 * advance. The Studio's preview runs it, and so does every program a
 * Studio screen exports, in any language, so all of them show the same
 * values at the same scene times.
 *
 *   [{"op": "progress", "id": "cpu", "field": "value", "source": "walk",
 *     "min": 10, "max": 90, "step": 6, "intervalUs": 400000, "round": true}, ...]
 *
 * Every entry needs op, id, field and source. Sources:
 *   walk      a number wandering between min (0) and max (100) by up to step (1)
 *   series    the last count (24) points of a walk, as plot data
 *   bars      count walks side by side, as plot bars (colors, optional)
 *   clock     the time of day through strftime format (default %H:%M:%S):
 *             the options' wall_seconds plus the scene's time
 *   counter   from min, adding step, back to min after max
 *   cycle     the next of lines
 *   log       the last count lines, each a template from lines with every
 *             "#" replaced by a number between min and max, as list entries
 *             ({member: line}, newest first; member defaults to "label");
 *             with from, only the lines holding the text typed into that
 *             editor or prompt
 *   messages  the next of lines, posted as a status-area message (mode,
 *             default "fade")
 *   follow    lines[k], where k is the live selection of the element named
 *             by from, or 0 and 1 for a checkbox unchecked and checked; a
 *             line that reads as a number, true or false is written as one
 *
 * Every source writes when it starts and then every intervalUs (default
 * 500000, at least 16000). With "restart": true it also writes startUs, the
 * scene time of the write, so a text effect plays again at every write. With
 * "restart": "change" it writes startUs only when the value is not the one
 * it wrote before, so the effect plays once for each new value however
 * short the interval. seed (default from the entry's position) seeds
 * its generator. When time goes backward every source starts over, seeded
 * the same way, so a loop repeats. At most 32 lines and 32 colors of at
 * most 511 bytes each, and count at most 128.
 *
 * Writes depend on the times run is called at: two hosts that call it at
 * the same times with the same scene show the same values. */
typedef struct NtSceneFeeds NtSceneFeeds;

/* What the clock source shows at scene time zero: wall_seconds (Unix
 * time) shifted by utc_offset_seconds (local time minus UTC). The library
 * reads no clock of its own, so zero members, or NULL options, show
 * midnight, 1 January 1970, plus the scene's time on every machine: what a
 * headless or recorded run uses. A program showing the real time gives
 * the wall clock and its zone's offset when the scene's time is zero. */
typedef struct NtSceneFeedOptions {
    int64_t wall_seconds;
    int32_t utc_offset_seconds;
} NtSceneFeedOptions;

/* Read a list. INVALID_ARGUMENT for text that is not a JSON array of
 * entries as above: an unknown source, a missing or overlong op, id or
 * field, too many lines, a non-string line. options may be NULL. */
NtResult nt_scene_feeds_create(const NtAllocator *allocator, NtByteView json, const NtSceneFeedOptions *options,
                               NtSceneFeeds **out);
void nt_scene_feeds_destroy(NtSceneFeeds *feeds);
/* The number of entries. */
size_t nt_scene_feeds_count(const NtSceneFeeds *feeds);
/* Send what is due at now. Every due source runs; the first refused
 * command's result is returned and nt_scene_feeds_error says which. */
NtResult nt_scene_feeds_run(NtSceneFeeds *feeds, NtScene *scene, NtTimeUs now);
/* "<id>.<field>: <the scene's reason>" for the last refused run, or "". */
const char *nt_scene_feeds_error(const NtSceneFeeds *feeds);

#ifdef __cplusplus
}
#endif
#endif
