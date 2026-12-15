#ifndef NOCTURNE_MODEL_VIEW_INTERNAL_H
#define NOCTURNE_MODEL_VIEW_INTERNAL_H

#include <nocturne/model_view.h>

/* Where a model view's camera is at a time: what the scene vocabulary's
 * flights use. NtModelViewOptions is a public record and cannot grow a
 * member for it, and setting the options at every frame would walk the mesh
 * at every frame. */
typedef NtResult (*NtModelCamera_)(void *user, NtTimeUs now, NtSpatialCamera *out);

/* Samples `camera` at every paint, in place of the orbit, and repaints every
 * frame_us (zero: 33 ms) under full motion. `until` is the last time the
 * camera moves by itself (UINT64_MAX: it never stops): the view paints once
 * past it and then rests. Under reduced motion the camera holds where it was
 * when the motion stopped, as a backdrop's does. The options' field of view
 * or fitted orthographic size applies; the near plane is a thousandth of the
 * mesh's radius, so the camera can pass through the mesh, and the far plane
 * lies behind the whole of it. `user` is borrowed until the next
 * nt_model_view_set, which puts the options' own camera back. A view with
 * custom_camera is refused. */
NtResult nt_model_view_camera_(NtTree *tree, NtNodeId node, NtModelCamera_ camera, void *user, NtTimeUs until);

#endif
