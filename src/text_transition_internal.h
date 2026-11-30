#ifndef NOCTURNE_TEXT_TRANSITION_INTERNAL_H
#define NOCTURNE_TEXT_TRANSITION_INTERNAL_H

#include <nocturne/text_transition.h>

/* A transition built in memory the caller owns (one block, no inner
 * allocations), so a scene element can keep it for one realization with
 * nt_scene_context_keep. measure validates exactly as create does and
 * reports the bytes; build fills the block. nt_text_transition_destroy
 * leaves such a block alone. */
NtResult nt_text_transition_measure_(const char *name, NtByteView text, const NtTextTransitionOptions *options, size_t *bytes);
NtResult nt_text_transition_build_(void *memory, size_t bytes, const char *name, uint32_t seed, NtByteView text,
                                   const NtTextTransitionOptions *options);

#endif
