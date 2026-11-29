//go:build nocturne_spatial

package nocturne

/*
#include <nocturne/scene_spatial.h>
*/
import "C"

func init() {
	optionalSceneRegistrations = append(optionalSceneRegistrations,
		func(scene *C.NtScene) C.NtResult { return C.nt_scene_register_spatial(scene) })
}
