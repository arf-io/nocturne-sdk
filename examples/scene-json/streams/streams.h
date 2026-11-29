#ifndef SCENE_JSON_STREAMS_H
#define SCENE_JSON_STREAMS_H

/* Each stream's named callbacks: the same formulas its C example uses,
 * compiled from that example's own sources. */
#include <nocturne/scene.h>

#include <stdbool.h>

NtResult register_text_stream(NtScene *scene);
NtResult register_prompt_stream(NtScene *scene);
NtResult register_graph_stream(NtScene *scene);
NtResult register_stage_stream(NtScene *scene);
NtResult register_window_stream(NtScene *scene);
NtResult register_weather_stream(NtScene *scene);
NtResult register_sky_stream(NtScene *scene);
NtResult register_float_stream(NtScene *scene);

/* Parameter helpers for callback factories. at is the params object. */
const char *param_text(const NtJson *params, uint32_t at, const char *name, char *buffer, size_t size);
bool param_number(const NtJson *params, uint32_t at, const char *name, double *out);

#endif
