/* The catalog vocabulary's ops whose art is the float family's: the old
 * simulation ops (glue/simulation.c), drawn by the simulation view with the
 * surface-flow-float example's formulas, compiled here where they are. */
#include "vocabulary.h"

#include "../../../examples/surface-flow-float/scene.h"

#include "simulation.c"

/* An old material's ink at rest (native/src/math.c nrInitMaterial): l 0.76,
 * c 0.08 and hue 55 (material 1), 190 (2) or 290 (0 and 3). */
static uint32_t material_ink(int material)
{
    return material_color(.76, .08, material == 1 ? 55 : material == 2 ? 190 : 290);
}

NtResult catalog_register_float(NtScene *scene, CatalogMaterialStatic material_static)
{
    return register_simulation(scene, &original_math, material_static);
}
