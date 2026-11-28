/* The original default starfield, carried over from nocturne-tui-sdk
 * native/src/render.c stars() (MIT, same copyright holder): 50-unit lattice
 * cells, table-sine twinkle, OKLCH star colors and a halo dot. Shared by
 * the camera-sky and scenic-art examples. */
#include "old_stars.h"
#include "old_math.h"

static NtRgba rgba(uint32_t rgb) { return (NtRgba){(uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, 255}; }

NtResult old_star_cell(void *user, const NtBackdropView *view, int32_t x, int32_t y, int32_t z, uint32_t k,
                          NtStar *out)
{
    (void)view;
    const OldStars *s = user;
    const double side = 50;
    const uint32_t seed = old_hash(s->seed ^ (uint32_t)x * 0x9e3779b9u ^ (uint32_t)y * 0x85ebca6bu ^ (uint32_t)z * 0xc2b2ae35u);
    *out = (NtStar){.position = {(x + old_random(seed, k, 1)) * side, (y + old_random(seed, k, 2)) * side,
                                 (z + old_random(seed, k, 3)) * side},
                    .luminance = old_random(seed, k, 5), .hue = old_random(seed, k, 6),
                    .phase = old_random(seed, k, 4), .seed = seed};
    return NT_RESULT_OK;
}

NtResult old_star_look(void *user, const NtBackdropView *view, const NtStar *star, double distance_ignored,
                          double depth, NtStarLook *out)
{
    (void)distance_ignored; (void)depth;
    const OldStars *s = user;
    const NtVec3 d = {star->position.x - view->camera.position.x, star->position.y - view->camera.position.y,
                      star->position.z - view->camera.position.z};
    const double distance = old_sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    *out = (NtStarLook){0};
    if (distance > s->far || distance < .4) return NT_RESULT_OK;
    double exposure = old_clamp(1 / (.65 + distance * distance / 1800), .12, 1);
    exposure *= old_ease((s->far - distance) / (s->far * .2), 3) * old_ease((distance - .4) / 1.5, 3);
    const double twinkle = .83 + .17 * old_sin(view->time / 1e6 * 40 + star->phase * 360);
    out->color = rgba(old_oklch((int32_t)((.73 + star->luminance * .16) * 1e6), 20000,
                                (int32_t)((40 + star->hue * 270) * 1000)));
    out->marks[out->mark_count++] = (NtStarMark){.alpha = exposure * twinkle};
    if (exposure > .7) out->marks[out->mark_count++] = (NtStarMark){.dx = 1, .alpha = exposure * .2};
    return NT_RESULT_OK;
}

