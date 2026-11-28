#ifndef NOCTURNE_PAINT_MATERIAL_INTERNAL_H
#define NOCTURNE_PAINT_MATERIAL_INTERNAL_H

#include <nocturne/paint_sample.h>

/* The color of a sampler paint, checked; any callback failure is
 * CALLBACK_FAILED. */
NtResult nt_paint_sampler_sample(const NtPaintSampler *sampler, NtPaintSample sample, double index,
                                 NtColor *out);

#endif
