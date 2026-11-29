#ifndef NOCTURNE_INTERNAL_PLOT_H
#define NOCTURNE_INTERNAL_PLOT_H

#include <nocturne/plot.h>

bool nt_plot_domain_valid(NtPlotDomain domain);
bool nt_plot_aspect_valid(double aspect);
/* Fit continuous extents with an authored ratio of physical width to height. */
NtPoint nt_plot_fit(NtPoint extents, double aspect, double width, double height);
NtPoint nt_plot_project_inside(const NtPlotViewport *viewport, NtPoint value);

/* Reveal progress in [0,1]; reduced motion and a zero duration are 1. */
double nt_plot_reveal_at(NtPlotReveal reveal, NtTimeUs now, NtMotionPolicy motion);
/* Wake on the reveal's frames until it ends, and on a cadence when nonzero. */
void nt_plot_reveal_schedule(NtPlotReveal reveal, NtTimeUs cadence, NtUpdateInfo info, NtUpdateReply *reply);
bool nt_plot_reveal_valid(NtPlotReveal reveal);
/* The shorter of two nonzero cadences, for an ink and a sample paint. */
NtTimeUs nt_plot_cadence(NtTimeUs ink, NtPlotPaint paint);

/* How a chart turns one tile of samples into a cell. */
typedef struct NtChartCellRule {
    NtSampleOptions sample;
    NtCellRule cell;
    NtPlotGround ground;
    NtRgba background;          /* The ground under NT_PLOT_GROUND_FILL. */
    NtPlotPaint paint;
    NtTimeUs now;
    NtMotionPolicy motion;
    bool ascii;
} NtChartCellRule;
bool nt_plot_ground_valid(const NtPlotGround *ground);
/* Reduce a tile whose covered pixels carry their ink and write it at a
 * paint-local cell; a tile without coverage is skipped. The samples are
 * rewritten with the ground. */
NtResult nt_chart_cell(NtPaintContext *paint, NtCellPoint cell, NtCellSamples *samples,
                       const NtChartCellRule *rule);

#endif
