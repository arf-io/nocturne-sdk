#ifndef NOCTURNE_WINDOW_TRANSITION_INTERNAL_H
#define NOCTURNE_WINDOW_TRANSITION_INTERNAL_H

#include <nocturne/window_transition.h>

/* A transition built in memory the caller owns (one block of
 * nt_window_transition_size_ bytes), so a scene element can keep it for one
 * realization with nt_scene_context_keep. init validates exactly as create
 * does. nt_window_transition_destroy leaves such a block alone. */
size_t nt_window_transition_size_(void);
NtResult nt_window_transition_init_(void *memory, const char *name, uint32_t seed, const NtWindowTransitionOptions *options);

#endif
