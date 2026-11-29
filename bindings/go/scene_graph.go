//go:build nocturne_graph

package nocturne

/*
#include <nocturne/scene_graph.h>
*/
import "C"

func init() {
	optionalSceneRegistrations = append(optionalSceneRegistrations,
		func(scene *C.NtScene) C.NtResult { return C.nt_scene_register_graph(scene) })
}
