#ifndef NOCTURNE_SCENE_GRAPH_H
#define NOCTURNE_SCENE_GRAPH_H

#include <nocturne/graph.h>
#include <nocturne/scene.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Register the "graph" element op (a graph view) with a scene. It lives in
 * the graph library and uses only the public scene API. */
NtResult nt_scene_register_graph(NtScene *scene);

#ifdef __cplusplus
}
#endif
#endif
