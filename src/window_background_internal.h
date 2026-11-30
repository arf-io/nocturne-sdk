#ifndef NOCTURNE_WINDOW_BACKGROUND_INTERNAL_H
#define NOCTURNE_WINDOW_BACKGROUND_INTERNAL_H

#include <nocturne/scene.h>
#include <nocturne/window_background.h>

/* A background built in memory the caller owns (nt_window_background_size_
 * bytes), so a scene element can keep it for one realization. init
 * validates exactly as create does; nt_window_background_destroy leaves
 * such a block alone. */
size_t nt_window_background_size_(void);
NtResult nt_window_background_init_(void *memory, const char *name, const NtWindowBackgroundOptions *options);
/* The variant a background was made with, for the warp's starfield. */
NtWindowBackgroundVariant nt_window_background_variant_(const NtWindowBackground *background);

/* The scene's window background fields (scene_views.c): a background's
 * options with its palette, read into kept memory for one realization;
 * `field` names the element field errors point at. */
#define WINDOW_BACKGROUNDS "linear double-axis wave plasma caustics vortex contours aurora woven moire tunnel diamond bilinear checker warp"
extern const NtSceneField scene_window_background_fields[15];
NtResult scene_window_background(NtSceneContext *c, const char *field, NtSceneArg name, NtSceneArg options, NtWindowBackground **out);

#endif
