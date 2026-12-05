#ifndef NOCTURNE_INTERNAL_SPATIAL_MESH_H
#define NOCTURNE_INTERNAL_SPATIAL_MESH_H

#include <nocturne/spatial_mesh.h>
#include "allocator.h"

struct NtSpatialMesh {
    NtAllocator allocator;
    NtSpatialVertex *vertices;
    NtSpatialFace *faces;
    NtRgba *vertex_colors, *face_colors;       /* Optional. */
    size_t vertex_count, face_count;
};

bool nt_spatial_mesh_counts_valid(size_t vertices, size_t faces);
NtResult nt_spatial_mesh_allocate(const NtAllocator *allocator, size_t vertices, size_t faces,
                                   NtSpatialMesh **out);
NtResult nt_spatial_mesh_color_vertices(NtSpatialMesh *mesh);
/* nt_spatial_mesh_decode_obj_with, and on refusal the 1-based line at fault
 * (0 when no one line is) and a sentence saying why (NULL when unknown). */
NtResult spatial_obj_decode(const NtAllocator *allocator, NtByteView source, const NtSpatialObjOptions *options,
                            NtSpatialMesh **out, size_t *line, const char **reason);
bool nt_spatial_polygon_triangulate(NtSpatialMesh *mesh, size_t base, size_t count, size_t first_face,
                                    bool strict);

#endif
