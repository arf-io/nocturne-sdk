#include "nk_pace.h"

static NtTimeUs time_of(const NkPace *pace, uint64_t beat) { return pace->from + (NtTimeUs)(beat * 1000000 / NK_PACE_SECOND); }

NtTimeUs nk_pace_due(const NkPace *pace) { return pace->every ? time_of(pace, pace->beat) : 0; }

NtTimeUs nk_pace_at(const NkPace *pace, NtTimeUs now)
{
    const NtTimeUs due = nk_pace_due(pace);
    return pace->every && now >= due && now - due < 1000000 / NK_PACE_SECOND ? due : now;
}

NtTimeUs nk_pace_step(const NkPace *pace, NtTimeUs usual)
{
    if (!pace->every) return usual;
    const NtTimeUs picture = pace->every * (NtTimeUs)1000000 / NK_PACE_SECOND, pictures = pace->every > 1 ? 1 : (usual + picture / 2) / picture;
    return (pictures ? pictures : 1) * picture - picture / 2;
}

/* How many beats a picture that takes so long needs. */
static unsigned beats_for(NtTimeUs took)
{
    const uint64_t beats = took * NK_PACE_SECOND / 1000000 + 1;
    return beats > NK_PACE_MOST ? NK_PACE_MOST : (unsigned)beats;
}

void nk_pace_done(NkPace *pace, NtTimeUs began, NtTimeUs done)
{
    if (done < began) done = began;
    if (!pace->every) *pace = (NkPace){.from = began, .every = 1};
    const unsigned needs = beats_for(done - began);
    if (needs > pace->every) {
        pace->late += NK_PACE_LATE;
        if (needs > pace->need) pace->need = needs;
    } else if (pace->late && !--pace->late) {
        pace->need = 0;
    }
    if (pace->late >= NK_PACE_TURN) {
        pace->every = pace->need;
        pace->late = pace->need = pace->spare = 0;
    }
    /* Quicker only where nearly every picture would have a quarter of its time to spare there: a beat that changes back
     * and forth is the thing to avoid. */
    if (pace->every > 1 && (done - began) * 4 < (NtTimeUs)(pace->every - 1) * 3 * 1000000 / NK_PACE_SECOND) ++pace->spare;
    else pace->spare -= pace->spare < 2 * NK_PACE_LATE ? pace->spare : 2 * NK_PACE_LATE;
    if (pace->spare >= NK_PACE_SPARE / pace->every) {
        --pace->every;
        pace->late = pace->need = pace->spare = 0;
    }
    /* Between beats, after a key on a picture that stood still, the beat that was next stays next. */
    if (began >= nk_pace_due(pace)) pace->beat += pace->every;
    if (done >= nk_pace_due(pace)) pace->beat = (uint64_t)(done - pace->from) * NK_PACE_SECOND / 1000000 + 1;
    while (nk_pace_due(pace) <= done) ++pace->beat;
}
