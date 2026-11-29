#include "plot_internal.h"
#include "property_internal.h"

#include <limits.h>
#include <math.h>
#include <string.h>
#include "nt_math.h"

typedef struct Plot {
    NtAllocator allocator;
    NtPlotOptions options;
    NtPlotDatum *data;
    double *cumulative;
    double progress;
    NtMotionPolicy motion;
} Plot;

typedef struct ChartRaster {
    NtCanvas *canvas;
    const NtRgba *inks;
    NtPlotViewport viewport;
    NtCellRect clip;
    NtCellSize grid;
    bool centers;
} ChartRaster;

NT_DECLARE_ALIGNMENT(Plot);
NT_DECLARE_ALIGNMENT(NtPlotDatum);
typedef double PlotWeight;
NT_DECLARE_ALIGNMENT(PlotWeight);
NT_DECLARE_ALIGNMENT(NtRgba);

static bool radial(NtPlotKind kind)
{
    return kind == NT_PLOT_PIE || kind == NT_PLOT_DONUT;
}

static NtResult validate(const NtPlotOptions *options)
{
    if (!options || options->kind < NT_PLOT_BARS || options->kind > NT_PLOT_EDGES ||
        options->sampling < NT_SAMPLE_CELL || options->sampling > NT_SAMPLE_HYBRID ||
        options->reveal.easing < NT_LINEAR || options->reveal.easing > NT_BOUNCE_OUT ||
        (options->count && !options->data) || (options->kind == NT_PLOT_EDGES && options->count % 2) ||
        !nt_plot_aspect_valid(options->cell_aspect)) return NT_RESULT_INVALID_ARGUMENT;
    if (options->reveal.style < NT_PLOT_REVEAL_WIPE || options->reveal.style > NT_PLOT_REVEAL_GROW ||
        options->marker < NT_PLOT_MARK_POINT || options->marker > NT_PLOT_MARK_PLUS ||
        options->average < NT_AVERAGE_LINEAR || options->average > NT_AVERAGE_NEWEST ||
        options->line_rule < NT_LINE_ROUNDED || options->line_rule > NT_LINE_CUT_BRESENHAM ||
        !nt_plot_ground_valid(&options->ground) ||
        options->cell_rule < NT_CELL_RULE_MEAN || options->cell_rule > NT_CELL_RULE_BLOCK ||
        !(options->bar_fill >= 0 && options->bar_fill <= 1) ||
        !isfinite(options->start_degrees) ||
        !(options->sweep_degrees >= 0 && options->sweep_degrees <= 360) ||
        !(options->visible_degrees >= 0 && options->visible_degrees <= 360) ||
        !(options->rim_inset >= 0) || !isfinite(options->rim_inset) ||
        !(options->radius >= 0) || !isfinite(options->radius) ||
        !isfinite(options->center.x) || !isfinite(options->center.y)) return NT_RESULT_INVALID_ARGUMENT;
    const NtPlotKind kind = options->kind;
    if ((kind == NT_PLOT_BARS && !isfinite(options->baseline)) ||
        (kind == NT_PLOT_DONUT && (!isfinite(options->hole_ratio) || options->hole_ratio < 0 ||
                                  options->hole_ratio >= 1)) ||
        (!radial(kind) && ((!options->auto_y && !nt_plot_domain_valid(options->domain.y)) ||
         (kind != NT_PLOT_BARS && !options->auto_x && !nt_plot_domain_valid(options->domain.x)))))
        return NT_RESULT_INVALID_ARGUMENT;
    if ((options->data_limit && options->count > options->data_limit) ||
        options->count > SIZE_MAX / sizeof(NtPlotDatum) || options->count > SIZE_MAX / sizeof(PlotWeight) ||
        options->reveal.duration_us > UINT64_MAX - options->reveal.start_us) return NT_RESULT_OUT_OF_RANGE;
    for (size_t i = 0; i < options->count; ++i) {
        const NtPoint point = options->data[i].point;
        if (!isfinite(point.y) || (kind >= NT_PLOT_SCATTER && !isfinite(point.x)) ||
            (radial(kind) && point.y < 0)) return NT_RESULT_INVALID_ARGUMENT;
    }
    return NT_RESULT_OK;
}

static NtPlotDomain automatic_domain(const NtPlotOptions *options, bool vertical)
{
    NtPlotDomain domain = {.min=0,.max=1};
    if (!options->count) return domain;
    const NtPoint first = options->data[0].point;
    const double seed = vertical ? first.y : first.x;
    domain = (NtPlotDomain){.min=seed,.max=seed};
    if (options->kind == NT_PLOT_BARS) {
        domain.min = fmin(seed,options->baseline);
        domain.max = fmax(seed,options->baseline);
    }
    for (size_t i = 1; i < options->count; ++i) {
        const NtPoint point = options->data[i].point;
        const double value = vertical ? point.y : point.x;
        domain.min = fmin(domain.min,value);
        domain.max = fmax(domain.max,value);
    }
    return domain;
}

static void release_data(Plot *state)
{
    nt_release(&state->allocator,state->cumulative,state->options.count * sizeof(PlotWeight),NT_ALIGNMENT(PlotWeight));
    nt_release(&state->allocator,state->data,state->options.count * sizeof(NtPlotDatum),NT_ALIGNMENT(NtPlotDatum));
}

static NtResult configure(Plot *state, const NtPlotOptions *options)
{
    state->options = *options;
    state->data = NULL;
    state->cumulative = NULL;
    const size_t count = options->count;
    if (count) {
        state->data = nt_allocate(&state->allocator,count * sizeof(NtPlotDatum),NT_ALIGNMENT(NtPlotDatum));
        if (!state->data) return NT_RESULT_ALLOCATION_FAILED;
        memcpy(state->data,options->data,count * sizeof(NtPlotDatum));
    }
    state->options.data = state->data;
    if (radial(options->kind)) {
        if (!count) return NT_RESULT_OK;
        state->cumulative = nt_allocate(&state->allocator,count * sizeof(PlotWeight),NT_ALIGNMENT(PlotWeight));
        if (!state->cumulative) {
            release_data(state);
            return NT_RESULT_ALLOCATION_FAILED;
        }
        double largest = 0;
        for (size_t i = 0; i < count; ++i) largest = fmax(largest,state->data[i].point.y);
        double sum = 0;
        for (size_t i = 0; i < count; ++i) {
            if (largest > 0) sum += state->data[i].point.y / largest;
            state->cumulative[i] = sum;
        }
    } else {
        if (options->kind == NT_PLOT_BARS) state->options.domain.x = (NtPlotDomain){.min=0,.max=1};
        else if (options->auto_x) state->options.domain.x = automatic_domain(&state->options,false);
        if (options->auto_y) state->options.domain.y = automatic_domain(&state->options,true);
    }
    return NT_RESULT_OK;
}

double nt_plot_reveal_at(NtPlotReveal reveal, NtTimeUs now, NtMotionPolicy motion)
{
    if (motion == NT_MOTION_REDUCED || !reveal.duration_us) return 1;
    const NtTween tween = {.from=0,.to=1,.duration_us=reveal.duration_us,.delay_us=reveal.start_us,.easing=reveal.easing,.repeat=NT_ONCE};
    NtAnimationSample sample;
    return nt_tween_sample(&tween,now,&sample) == NT_OK ? sample.value : 0;
}

NtTimeUs nt_plot_cadence(NtTimeUs ink, NtPlotPaint paint)
{
    const NtTimeUs sample = paint.paint ? paint.repaint_us : 0;
    return !ink ? sample : !sample || ink < sample ? ink : sample;
}

bool nt_plot_reveal_valid(NtPlotReveal reveal)
{
    return reveal.easing >= NT_LINEAR && reveal.easing <= NT_BOUNCE_OUT &&
           reveal.style >= NT_PLOT_REVEAL_WIPE && reveal.style <= NT_PLOT_REVEAL_GROW &&
           reveal.duration_us <= UINT64_MAX - reveal.start_us;
}

void nt_plot_reveal_schedule(NtPlotReveal reveal, NtTimeUs cadence, NtUpdateInfo info, NtUpdateReply *reply)
{
    if (info.motion != NT_MOTION_FULL) return;
    if (cadence && cadence <= UINT64_MAX - info.now) {
        reply->invalidate = NT_INVALIDATE_PAINT;
        reply->next = (NtDeadline){.scheduled=true,.at=info.now + cadence};
    }
    const NtTimeUs end = reveal.start_us + reveal.duration_us;
    if (reveal.duration_us && info.now < end) {
        const NtTimeUs interval = reveal.duration_us / 60;
        const NtTimeUs quantum = info.now < reveal.start_us || interval > 16667 ? 16667 :
                                 interval ? interval : 1;
        NtTimeUs next = end - info.now <= quantum ? end : info.now + quantum;
        if (info.now < reveal.start_us && reveal.start_us < next) next = reveal.start_us;
        if (!reply->next.scheduled || next < reply->next.at) reply->next = (NtDeadline){.scheduled=true,.at=next};
    }
}

static NtResult update(void *value, NtUpdateInfo info, NtUpdateReply *reply)
{
    Plot *state = value;
    const NtPlotReveal reveal = state->options.reveal;
    const double fraction = nt_plot_reveal_at(reveal,info.now,info.motion);
    if (fraction != state->progress) reply->invalidate = NT_INVALIDATE_PAINT;
    state->progress = fraction;
    state->motion = info.motion;
    nt_plot_reveal_schedule(reveal,nt_plot_cadence(state->options.ink.color ? state->options.ink.repaint_us : 0,
                                                   state->options.sample_paint),info,reply);
    return NT_RESULT_OK;
}

static uint32_t fit_extent(uint32_t value, NtExtentRange range)
{
    if (value < range.min) return range.min;
    return range.bounded && value > range.max ? range.max : value;
}

static NtResult measure(const void *value, NtMeasureContext *ctx, NtConstraints bounds, NtCellSize *preferred)
{
    const Plot *chart = value;
    if (nt_measure_child_count(ctx)) return NT_RESULT_INVALID_ARGUMENT;
    const NtCellSize desired = chart->options.preferred;
    *preferred = (NtCellSize){fit_extent(desired.columns ? desired.columns : 16,bounds.columns),
                              fit_extent(desired.rows ? desired.rows : 6,bounds.rows)};
    return NT_RESULT_OK;
}

static NtResult layout(const void *value, NtLayoutContext *ctx, NtCellSize size)
{
    (void)value;
    (void)size;
    return nt_layout_child_count(ctx) ? NT_RESULT_INVALID_ARGUMENT : NT_RESULT_OK;
}

static NtRgba stock_ink(const Plot *state, size_t index)
{
    return state->options.sample_colors ? state->data[index].color : state->options.foreground;
}

static bool growing(const Plot *chart)
{
    return chart->options.kind == NT_PLOT_BARS && chart->options.reveal.style == NT_PLOT_REVEAL_GROW;
}

/* A bar's end inside the value domain, raised by the reveal when it grows. */
static double bar_end(const Plot *chart, NtPlotDomain domain, double baseline, size_t index)
{
    const double end = fmin(domain.max,fmax(domain.min,chart->data[index].point.y));
    return growing(chart) ? baseline + (end - baseline) * chart->progress : end;
}

static double bar_baseline(const Plot *chart, NtPlotDomain domain)
{
    return fmin(domain.max,fmax(domain.min,chart->options.baseline));
}

/* Every datum's ink for this paint, through the ink callback when set. */
static NtResult resolve_inks(const Plot *chart, NtTimeUs now, NtRgba *inks)
{
    const NtPlotOptions *options = &chart->options;
    const NtPlotDomain domain = options->domain.y;
    for (size_t i = 0; i < options->count; ++i) {
        inks[i] = stock_ink(chart,i);
        if (!options->ink.color) continue;
        NtPlotInkAt at = {.index=i,.point=chart->data[i].point,.progress=chart->progress,.now=now,.motion=chart->motion};
        if (options->kind == NT_PLOT_BARS) at.point.y = bar_end(chart,domain,bar_baseline(chart,domain),i);
        const NtResult result = options->ink.color(options->ink.user,&at,&inks[i]);
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

static int32_t sample_axis(double cells, unsigned pitch, uint32_t extent)
{
    const double sample = cells * pitch;
    if (sample <= 0) return 0;
    return sample < extent ? (int32_t)sample : (int32_t)(extent - 1);
}

/* The nearest sample when the axis spans first to last sample center. */
static int32_t sample_center(double cells, double extent_cells, uint32_t extent)
{
    if (!extent || extent_cells <= 0) return 0;
    const double sample = floor(cells / extent_cells * (extent - 1u) + .5);
    return sample <= 0 ? 0 : sample < extent ? (int32_t)sample : (int32_t)(extent - 1);
}

static NtCellPoint sample_position(const ChartRaster *raster, NtPoint data)
{
    const NtPoint p = nt_plot_project_inside(&raster->viewport,data);
    if (raster->centers) {
        const NtCellSize cells = raster->viewport.cells.size;
        return (NtCellPoint){sample_center(p.x,cells.columns,raster->grid.columns) - 2*raster->clip.origin.x,
                             sample_center(p.y,cells.rows,raster->grid.rows) - 4*raster->clip.origin.y};
    }
    return (NtCellPoint){sample_axis(p.x,2,raster->grid.columns) - 2*raster->clip.origin.x,
                         sample_axis(p.y,4,raster->grid.rows) - 4*raster->clip.origin.y};
}

static NtResult segment(const ChartRaster *raster, NtPoint a, NtPoint b, NtRgba color, NtLineRule rule)
{
    if (!color.alpha) return NT_RESULT_OK;
    bool visible;
    const NtResult result = nt_plot_clip_segment(raster->viewport.domain,a,b,&visible,&a,&b);
    if (result != NT_RESULT_OK || !visible) return result;
    return nt_canvas_line_with(raster->canvas,sample_position(raster,a),sample_position(raster,b),
                               (NtCanvasInk){.color=color},rule);
}

static NtResult scatter_point(const ChartRaster *raster, NtPoint p, NtRgba color, NtPlotMarker marker)
{
    const NtPlotBounds b = raster->viewport.domain;
    if (!color.alpha || p.x < b.x.min || p.x > b.x.max || p.y < b.y.min || p.y > b.y.max) return NT_RESULT_OK;
    const NtCellPoint at = sample_position(raster,p);
    const NtCellSize size = nt_canvas_size(raster->canvas);
    static const int8_t arms[][2] = {{0,0},{-1,0},{1,0},{0,-1},{0,1}};
    const unsigned count = marker == NT_PLOT_MARK_PLUS ? 5 : 1;
    for (unsigned i = 0; i < count; ++i) {
        const int64_t x = (int64_t)at.x + arms[i][0], y = (int64_t)at.y + arms[i][1];
        if (x < 0 || y < 0 || x >= size.columns || y >= size.rows) continue;
        const NtResult result = nt_canvas_point(raster->canvas,(NtCellPoint){(int32_t)x,(int32_t)y},
                                                (NtCanvasInk){.color=color});
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

static int64_t grid_edge(double cells, unsigned pitch, uint32_t extent)
{
    return (int64_t)fmin(extent,fmax(0,ceil(cells * pitch - .5)));
}

/* Bars stand on the baseline in slots across the columns, or run from it
 * across the columns in slots stacked down the rows. */
static NtResult bars(const Plot *chart, const ChartRaster *raster)
{
    const NtPlotDomain domain = raster->viewport.domain.y;
    const double baseline = bar_baseline(chart,domain);
    const size_t count = chart->options.count;
    const NtPlotOptions *options = &chart->options;
    const bool across = options->bar_horizontal;
    /* Slots divide the slot axis; values run along the other. */
    const int64_t slots_extent = across ? raster->grid.rows : raster->grid.columns;
    const unsigned slot_pitch = across ? 4 : 2, value_pitch = across ? 2 : 4;
    const uint32_t value_extent = across ? raster->grid.columns : raster->grid.rows;
    const double width = across ? raster->viewport.cells.size.rows : raster->viewport.cells.size.columns;
    const double length = across ? raster->viewport.cells.size.columns : 0;
    /* The stock tenth of a slot on each side is kept as written, so that an
     * unset fill reproduces earlier frames exactly. */
    const double lead = options->bar_fill ? (1 - options->bar_fill) * .5 : .10;
    const double trail = options->bar_fill ? 1 - lead : .90;
    int64_t slot = count ? (int64_t)(slots_extent / (int64_t)count) : 0;
    if (slot < 1) slot = 1;
    const double span = domain.max - domain.min;
    /* Position along the value axis, in cells from the leading edge. */
#define VALUE_CELLS(v) (across ? ((v) - domain.min) / span * length : \
                        nt_plot_project_inside(&raster->viewport,(NtPoint){0,(v)}).y)
    const int64_t base = grid_edge(VALUE_CELLS(baseline),value_pitch,value_extent);
    for (size_t i = 0; i < count; ++i) {
        const NtRgba color = raster->inks[i];
        if (!color.alpha) continue;
        const double end = bar_end(chart,domain,baseline,i);
        if (end == baseline) continue;
        const int64_t y = grid_edge(VALUE_CELLS(end),value_pitch,value_extent);
        int64_t l, r;
        if (options->bar_snap) {
            if ((int64_t)i * slot >= slots_extent) break;
            const int64_t inset = (int64_t)floor((double)slot * lead + .5);
            l = (int64_t)i * slot + inset;
            r = (int64_t)(i + 1) * slot - inset;
            if (r > slots_extent) r = slots_extent;
        } else {
            const double first = ((double)i + lead) * (width / (double)count);
            const double last = ((double)i + trail) * (width / (double)count);
            l = grid_edge(first,slot_pitch,(uint32_t)slots_extent);
            r = grid_edge(last,slot_pitch,(uint32_t)slots_extent);
        }
        if (r - l > (int64_t)options->bar_gap) r -= options->bar_gap;
        if (r <= l) continue;
        const int64_t near = y < base ? y : base, far = y < base ? base : y;
        const int64_t x0 = 2*(int64_t)raster->clip.origin.x, y0 = 4*(int64_t)raster->clip.origin.y;
        const NtCellRect rect = across ?
            (NtCellRect){{(int32_t)(near - x0),(int32_t)(l - y0)},{(uint32_t)(far - near),(uint32_t)(r - l)}} :
            (NtCellRect){{(int32_t)(l - x0),(int32_t)(near - y0)},{(uint32_t)(r - l),(uint32_t)(far - near)}};
        const NtResult result = nt_canvas_fill(raster->canvas,rect,(NtCanvasInk){.color=color});
        if (result != NT_RESULT_OK) return result;
    }
#undef VALUE_CELLS
    return NT_RESULT_OK;
}

static NtResult plot_series(const Plot *chart, const ChartRaster *raster)
{
    const size_t count = chart->options.count;
    const size_t stride = chart->options.sample_stride ? chart->options.sample_stride : 1;
    const NtPlotKind kind = chart->options.kind;
    if (kind == NT_PLOT_BARS) return bars(chart,raster);
    if (kind == NT_PLOT_EDGES) {
        for (size_t i = 0; i < count/2;) {
            const NtResult result = segment(raster,chart->data[2*i].point,chart->data[2*i+1].point,raster->inks[2*i],
                                            chart->options.line_rule);
            if (result != NT_RESULT_OK) return result;
            if (stride >= count/2-i) break;
            i += stride;
        }
        return NT_RESULT_OK;
    }
    for (size_t i = 0, previous = 0; i < count;) {
        NtResult result = NT_RESULT_OK;
        if (kind == NT_PLOT_LINE && i)
            result = segment(raster,chart->data[previous].point,chart->data[i].point,raster->inks[i],
                             chart->options.line_rule);
        else if (kind != NT_PLOT_LINE || count == 1)
            result = scatter_point(raster,chart->data[i].point,raster->inks[i],chart->options.marker);
        if (result != NT_RESULT_OK) return result;
        if (i == count-1) break;
        previous = i;
        i = stride < count-1-i ? i+stride : count-1;
    }
    return NT_RESULT_OK;
}

static NtResult radial_pixel(const Plot *chart, const NtRgba *inks, NtPoint size, NtPoint fitted, NtPoint sample,
                             NtCanvasPixel *out)
{
    *out = (NtCanvasPixel){0};
    const size_t count = chart->options.count;
    const double total = chart->cumulative[count-1];
    const NtPlotOptions *options = &chart->options;
    const bool placed = options->radius > 0;
    if (total <= 0 || (!placed && (fitted.x <= 0 || fitted.y <= 0))) return NT_RESULT_OK;
    /* A placed circle measures in sample columns, rows corrected by the cell aspect. */
    const double aspect = options->cell_aspect ? options->cell_aspect : .5;
    const NtPoint offset = placed ? (NtPoint){(sample.x - options->center.x) * 2,(sample.y - options->center.y) * 4} :
                                    (NtPoint){0,0};
    const double x = placed ? offset.x / options->radius : (sample.x - size.x*.5) / (fitted.x*.5);
    const double y = placed ? -offset.y * .5 / aspect / options->radius : (size.y*.5 - sample.y) / (fitted.y*.5);
    const double radius = fma(x,x,y*y);
    /* The inset is in sample columns, two to a cell, against a radius of half the fitted width. */
    const double reach = placed ? options->radius : fitted.x;
    const double rim = options->rim_inset ? fmax(0,1 - options->rim_inset / reach) : 1;
    const double hole = (options->hole_ratio ? options->hole_ratio : .5) * rim;
    if (radius > rim*rim || (options->kind == NT_PLOT_DONUT && radius < hole*hole)) return NT_RESULT_OK;
    double turn = nt_atan2(x,y) / 6.283185307179586476925286766559;
    if (options->turn) {
        const NtResult result = options->turn(options->turn_user,placed ? offset :
            (NtPoint){(sample.x - size.x*.5) * 2,(sample.y - size.y*.5) * 4},&turn);
        if (result != NT_RESULT_OK) return result;
        if (!(turn >= 0 && turn < 1)) return NT_RESULT_CALLBACK_FAILED;
    }
    turn -= options->start_degrees / 360;
    if (options->counterclockwise) turn = -turn;
    turn -= floor(turn);
    const double sweep = options->sweep_degrees ? options->sweep_degrees / 360 : 1;
    const double visible = options->visible_degrees ? fmin(sweep,options->visible_degrees / 360) : sweep;
    if (turn >= visible || (turn >= chart->progress * visible && chart->progress < 1))
        return NT_RESULT_OK;
    const double weight = fmin(turn / sweep * total,nextafter(total,0));
    size_t left = 0, right = count;
    while (left < right) {
        const size_t middle = left + (right-left)/2;
        if (chart->cumulative[middle] > weight) right = middle;
        else left = middle+1;
    }
    const NtRgba ink = inks[left];
    *out = (NtCanvasPixel){.color=ink,.covered=ink.alpha!=0};
    return NT_RESULT_OK;
}

static NtResult paint_cells(const Plot *chart, NtPaintContext *paint, const ChartRaster *raster)
{
    const NtCellRect clip = raster->clip;
    const NtPoint size = {raster->viewport.cells.size.columns,raster->viewport.cells.size.rows};
    const bool circle = radial(chart->options.kind);
    const NtPoint fitted = circle ? nt_plot_fit(size,chart->options.cell_aspect,1,1) : size;
    const bool grow = growing(chart);
    const NtPlotOptions *options = &chart->options;
    const NtChartCellRule rule = {
        .sample = {.mode=options->ascii ? NT_SAMPLE_BRAILLE : options->sampling,.average=options->average},.cell = options->cell_rule,
        .ground = options->ground,.background = options->background,.ascii = options->ascii,
        .paint = options->sample_paint,.now = nt_paint_time(paint),.motion = nt_paint_motion(paint)};
    for (uint32_t y = 0; y < clip.size.rows; ++y) {
        for (uint32_t x = 0; x < clip.size.columns; ++x) {
            NtCellSamples samples = {0};
            for (unsigned i = 0; i < 8; ++i) {
                const int32_t sx = (int32_t)(2*x + i%2), sy = (int32_t)(4*y + i/2);
                const double px = clip.origin.x + (sx + .5)/2, py = clip.origin.y + (sy + .5)/4;
                NtCanvasPixel *pixel = &samples.pixels[i];
                if (circle) {
                    const NtResult result = radial_pixel(chart,raster->inks,size,fitted,(NtPoint){px,py},pixel);
                    if (result != NT_RESULT_OK) return result;
                } else if (grow || px <= chart->progress * size.x) {
                    const NtResult read = nt_canvas_pixel(raster->canvas,(NtCellPoint){sx,sy},pixel);
                    if (read != NT_RESULT_OK) return read;
                }
            }
            const NtCellPoint point = {clip.origin.x + (int32_t)x,clip.origin.y + (int32_t)y};
            const NtResult result = nt_chart_cell(paint,point,&samples,&rule);
            if (result != NT_RESULT_OK) return result;
        }
    }
    return NT_RESULT_OK;
}

static NtResult paint_plot(const void *value, NtPaintContext *paint, NtCellSize assigned)
{
    const Plot *chart = value;
    const NtCellRect clip = nt_paint_clip(paint);
    if (!clip.size.columns || !clip.size.rows) return NT_RESULT_OK;
    if (assigned.columns > INT32_MAX/2 || assigned.rows > INT32_MAX/4) return NT_RESULT_OUT_OF_RANGE;
    const NtPlotOptions *options = &chart->options;
    NtResult result = options->ground.kind == NT_PLOT_GROUND_BENEATH ? NT_RESULT_OK :
                      nt_paint_fill(paint,clip,options->background);
    if (result != NT_RESULT_OK || !options->count || chart->progress <= 0) return result;
    const NtAllocator *allocator = chart->allocator.allocate ? &chart->allocator : NULL;
    NtRgba *inks = nt_allocate(&chart->allocator,options->count * sizeof(NtRgba),NT_ALIGNMENT(NtRgba));
    if (!inks) return NT_RESULT_ALLOCATION_FAILED;
    result = resolve_inks(chart,nt_paint_time(paint),inks);
    const NtPlotViewport viewport = {.domain=options->domain,.cells={.size=assigned},
        .cell_aspect=options->cell_aspect,.equal_units=options->equal_units && options->kind!=NT_PLOT_BARS};
    ChartRaster raster = {.viewport=viewport,.clip=clip,.grid={2*assigned.columns,4*assigned.rows},
                          .centers=options->sample_centers,.inks=inks};
    if (result == NT_RESULT_OK && !radial(options->kind)) {
        result = nt_canvas_create(allocator,(NtCellSize){2*clip.size.columns,4*clip.size.rows},&raster.canvas);
        if (result == NT_RESULT_OK) result = plot_series(chart,&raster);
    }
    if (result == NT_RESULT_OK) result = paint_cells(chart,paint,&raster);
    nt_canvas_destroy(raster.canvas);
    nt_release(&chart->allocator,inks,options->count * sizeof(NtRgba),NT_ALIGNMENT(NtRgba));
    return result;
}

bool nt_plot_ground_valid(const NtPlotGround *ground)
{
    return ground->kind >= NT_PLOT_GROUND_FILL && ground->kind <= NT_PLOT_GROUND_BENEATH &&
           ground->ink_alpha >= 0 && ground->ink_alpha <= 1 &&
           ground->mix.ink >= NT_MIX_INK_KEEP && ground->mix.ink <= NT_MIX_INK_ALL &&
           ground->mix.erase >= NT_MIX_ERASE_NONE && ground->mix.erase <= NT_MIX_ERASE_ALL &&
           nt_mix_rules_valid(&ground->mix.rules);
}

NtResult nt_chart_cell(NtPaintContext *paint, NtCellPoint cell, NtCellSamples *samples,
                       const NtChartCellRule *rule)
{
    bool covered = false;
    for (unsigned i = 0; i < 8; ++i) covered |= samples->pixels[i].covered;
    if (!covered) return NT_RESULT_OK;
    if (rule->paint.paint) {
        for (unsigned i = 0; i < 8; ++i) {
            NtCanvasPixel *pixel = &samples->pixels[i];
            if (!pixel->covered) continue;
            const NtPaintSample at = {.x=rule->paint.origin.x + cell.x + (i%2) * .5 + .25,
                                      .y=rule->paint.origin.y + cell.y + (i/2) * .25 + .125,.elapsed_us=rule->now,.motion=rule->motion};
            const NtResult result = nt_paint_sample_index_rgba(rule->paint.paint,at,rule->paint.index,
                                                               rule->paint.conversion,&pixel->color);
            if (result != NT_RESULT_OK) return result;
        }
    }
    const NtPlotGround *ground = &rule->ground;
    const bool beneath = ground->kind == NT_PLOT_GROUND_BENEATH;
    NtRgba base = rule->background;
    if (beneath) {
        NtCellView view;
        if (!nt_paint_peek(paint,cell,&view)) return NT_RESULT_OK;
        base = nt_glyph_flatten(view.glyph,view.style,&ground->mix.rules);
    }
    if (beneath || ground->ink_alpha > 0) {
        const double alpha = ground->ink_alpha > 0 ? ground->ink_alpha : 1;
        for (unsigned i = 0; i < 8; ++i) {
            NtCanvasPixel *pixel = &samples->pixels[i];
            if (pixel->covered) {
                NtRgba ink = pixel->color;
                const double coverage = alpha * ink.alpha / 255.0;
                ink.alpha = base.alpha;
                pixel->color = nt_rgba_mix(base,ink,coverage,&ground->mix.rules);
            } else if (beneath) pixel->color = base;
            if (beneath) samples->background[i] = base;
        }
    }
    NtSampledCell sampled;
    const NtResult result = nt_cell_sample_rule(samples,rule->sample,rule->cell,&sampled);
    if (result != NT_RESULT_OK) return result;
    const NtByteView glyph = rule->ascii ? (NtByteView){"#",1} : (NtByteView){sampled.glyph,sampled.glyph_size};
    return nt_paint_glyph(paint,cell,glyph,1,sampled.style);
}

static void dispose(void *value)
{
    Plot *state = value;
    const NtAllocator allocator = state->allocator;
    release_data(state);
    nt_release(&allocator,state,sizeof(*state),NT_ALIGNMENT(Plot));
}

static NtResult read_foreground(const void *value, NtValue *out)
{
    *out = (NtValue){.kind=NT_VALUE_RGBA,.as.rgba=((const Plot *)value)->options.foreground};
    return NT_RESULT_OK;
}

static NtResult read_background(const void *value, NtValue *out)
{
    *out = (NtValue){.kind=NT_VALUE_RGBA,.as.rgba=((const Plot *)value)->options.background};
    return NT_RESULT_OK;
}

static void write_foreground(void *state, NtValue value, void *prepared, bool commit)
{
    (void)prepared;
    if (commit) ((Plot *)state)->options.foreground = value.as.rgba;
}

static void write_background(void *state, NtValue value, void *prepared, bool commit)
{
    (void)prepared;
    if (commit) ((Plot *)state)->options.background = value.as.rgba;
}

static const NtPropertyDescriptor properties[] = {
    {.id=NT_PROPERTY_FOREGROUND,.kind=NT_VALUE_RGBA,.invalidation=NT_INVALIDATE_PAINT,.read=read_foreground,.prepare=NULL,.finish=write_foreground},
    {.id=NT_PROPERTY_BACKGROUND,.kind=NT_VALUE_RGBA,.invalidation=NT_INVALIDATE_PAINT,.read=read_background,.prepare=NULL,.finish=write_background}
};

static const NtComponentOps plot_ops = {.measure=measure,.layout=layout,.update=update,.paint=paint_plot,.event=NULL,.dispose=dispose};

NtResult nt_plot_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                       const NtPlotOptions *options, NtNodeId *out)
{
    if (!tree || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    NtResult result = nt_node_null(parent) ? NT_RESULT_OK : nt_node_validate(tree,parent);
    if (result == NT_RESULT_OK) result = validate(options);
    if (result != NT_RESULT_OK) return result;
    tree->busy = true;
    Plot *state = nt_allocate(&tree->allocator,sizeof(*state),NT_ALIGNMENT(Plot));
    if (state) {
        *state = (Plot){.allocator=tree->allocator,.motion=NT_MOTION_FULL};
        result = configure(state,options);
        if (result != NT_RESULT_OK) nt_release(&tree->allocator,state,sizeof(*state),NT_ALIGNMENT(Plot));
    } else result = NT_RESULT_ALLOCATION_FAILED;
    tree->busy = false;
    if (result != NT_RESULT_OK) return result;
    state->progress = nt_plot_reveal_at(options->reveal,tree->watermark,state->motion);
    NtNodeId node;
    result = nt_tree_mount(tree,parent,&plot_ops,state,mount,&node);
    if (result == NT_RESULT_OK) {
        nt_property_stock_table(tree,node,properties,sizeof(properties)/sizeof(*properties));
        *out = node;
    } else {
        tree->busy = true;
        dispose(state);
        tree->busy = false;
    }
    return result;
}

NtResult nt_plot_set(NtTree *tree, NtNodeId node, const NtPlotOptions *options)
{
    if (!tree) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    NtResult result = nt_node_validate(tree,node);
    if (result != NT_RESULT_OK) return result;
    NtNode *mount = &tree->nodes[node.slot];
    if (mount->ops.paint != paint_plot) return NT_RESULT_INVALID_ARGUMENT;
    result = validate(options);
    if (result != NT_RESULT_OK) return result;
    Plot *state = mount->state;
    Plot replacement = {.allocator=state->allocator,.motion=state->motion};
    tree->busy = true;
    result = configure(&replacement,options);
    if (result == NT_RESULT_OK) {
        replacement.progress = nt_plot_reveal_at(options->reveal,tree->watermark,replacement.motion);
        const NtCellSize before = state->options.preferred, after = options->preferred;
        release_data(state);
        *state = replacement;
        mount->updated = false;
        nt_tree_dirty(tree,before.columns == after.columns && before.rows == after.rows ?
                      NT_INVALIDATE_PAINT : NT_INVALIDATE_LAYOUT);
    }
    tree->busy = false;
    return result;
}
