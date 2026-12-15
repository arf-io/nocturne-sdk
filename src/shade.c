#include "shade_internal.h"

#include "component_internal.h"

NtShadeCell nt_shade_cell_at(const NtFrame *frame, size_t index)
{
    const FrameCell *cell = &frame->cells[index];
    NtShadeCell out = {.style={.background=cell->background.color}};
    if (cell->continuation || !cell->columns) return out;
    out.glyph = nt_frame_glyph_view(cell);
    out.columns = cell->columns;
    out.style.foreground = cell->foreground;
    return out;
}

NtResult nt_shade_write(NtFrame *stage, NtCellPoint at, int64_t limit, const NtShadeCell *cell,
                        NtOwnerToken owner)
{
    if (cell->glyph.count && cell->columns != 1 && cell->columns != 2) return NT_RESULT_INVALID_ARGUMENT;
    const size_t index = nt_frame_index(stage,at);
    const bool glyph = cell->glyph.count && (cell->columns == 1 || (int64_t)at.x+1 < limit);
    /* Background is per physical cell, so a background-only write keeps the
     * glyph a continuation belongs to. */
    if ((glyph && stage->cells[index].continuation) || (!glyph && stage->cells[index].columns))
        nt_frame_remove_glyph(stage,index,true);
    if (!glyph) {
        stage->cells[index].background = (NtCellBackground){.color=cell->style.background,
                                                            .owner=cell->style.background.alpha ? owner : 0};
        stage->cells[index].attached_background = false;
        return NT_RESULT_OK;
    }
    if (cell->columns == 2 && !stage->cells[index+1].continuation && stage->cells[index+1].columns)
        nt_frame_remove_glyph(stage,index+1,true);
    return nt_frame_set_glyph(stage,at,cell->glyph,cell->columns,cell->style,owner);
}

static const NtMixRules stock_rules = {0};

static NtRgba opaque(NtRgba color)
{
    color.alpha = 255;
    return color;
}

NtShadeCell nt_shade_tint(NtShadeCell cell, NtRgba color, double alpha, bool flatten, const NtMixRules *rules)
{
    const NtRgba from = flatten ? nt_glyph_flatten(cell.glyph,cell.style,rules) : cell.style.background;
    cell.style.background = opaque(nt_rgba_mix(from,color,alpha,rules));
    return cell;
}

NtShadeCell nt_shade_glyph(NtShadeCell cell, NtByteView glyph, NtRgba color, double alpha, const NtMixRules *rules)
{
    const NtRgba under = nt_glyph_flatten(cell.glyph,cell.style,rules);
    return (NtShadeCell){.glyph=glyph,.columns=1,.style={.foreground=opaque(nt_rgba_mix(under,color,alpha,rules)),.background=under}};
}

static NtResult shade_region(const NtSurfaceView *view, NtCellRect local, NtTimeUs now, NtMotionPolicy motion,
                             NtCellShade shade, void *context, NtOwnerToken owner)
{
    if (!view || !view->frame || !shade || (motion != NT_MOTION_FULL && motion != NT_MOTION_REDUCED))
        return NT_RESULT_INVALID_ARGUMENT;
    NtCellRect frame_clip;
    NtResult result = nt_surface_clip(view,&frame_clip);
    if (result != NT_RESULT_OK) return result;
    const NtCellRect placed = {{(int32_t)((int64_t)view->bounds.origin.x+local.origin.x),
                                (int32_t)((int64_t)view->bounds.origin.y+local.origin.y)},local.size};
    const NtCellRect clip = nt_shade_intersect(frame_clip,placed);
    if (!clip.size.columns || !clip.size.rows) return NT_RESULT_OK;
    NtFrame stage;
    result = nt_frame_stage(view->frame,&stage);
    if (result != NT_RESULT_OK) return result;
    for (int64_t y = clip.origin.y; y < nt_shade_bottom(clip) && result == NT_RESULT_OK; ++y) {
        for (int64_t x = clip.origin.x; x < nt_shade_right(clip) && result == NT_RESULT_OK; ++x) {
            const NtCellPoint view_local = {(int32_t)(x-view->bounds.origin.x),(int32_t)(y-view->bounds.origin.y)};
            double weight;
            result = nt_surface_coverage(view,view_local,&weight);
            if (result != NT_RESULT_OK || !(weight > 0)) continue;
            const NtCellPoint at = {(int32_t)x,(int32_t)y};
            const NtShadeSample sample = {
                .position={(int32_t)(x-placed.origin.x),(int32_t)(y-placed.origin.y)},.size=local.size,.now=now,.motion=motion,
                .below=nt_shade_cell_at(&stage,nt_frame_index(&stage,at)),.cell=view_local,.rules=&stock_rules
            };
            NtShadeCell out = sample.below;
            bool keep = true;
            result = shade(context,&sample,&out,&keep);
            if (result == NT_RESULT_OK && keep) result = nt_shade_write(&stage,at,nt_shade_right(clip),&out,owner);
        }
    }
    if (result == NT_RESULT_OK) nt_frame_publish(view->frame,&stage);
    else nt_frame_discard(&stage);
    return result;
}

NtResult nt_surface_shade(const NtSurfaceView *view, NtCellRect local, NtTimeUs now, NtMotionPolicy motion,
                          NtCellShade shade, void *context, NtOwnerToken owner)
{
    return shade_region(view,local,now,motion,shade,context,owner);
}

NtResult nt_paint_shade(NtPaintContext *paint, NtCellRect local, NtCellShade shade, void *context)
{
    if (paint && paint->read_time) *paint->read_time = true;
    return paint ? shade_region(paint->surface,local,paint->now,paint->motion,shade,context,paint->owner)
                 : NT_RESULT_INVALID_ARGUMENT;
}

static const char braille[256][4] = {
    "\xe2\xa0\x80",
    "\xe2\xa0\x81",
    "\xe2\xa0\x82",
    "\xe2\xa0\x83",
    "\xe2\xa0\x84",
    "\xe2\xa0\x85",
    "\xe2\xa0\x86",
    "\xe2\xa0\x87",
    "\xe2\xa0\x88",
    "\xe2\xa0\x89",
    "\xe2\xa0\x8a",
    "\xe2\xa0\x8b",
    "\xe2\xa0\x8c",
    "\xe2\xa0\x8d",
    "\xe2\xa0\x8e",
    "\xe2\xa0\x8f",
    "\xe2\xa0\x90",
    "\xe2\xa0\x91",
    "\xe2\xa0\x92",
    "\xe2\xa0\x93",
    "\xe2\xa0\x94",
    "\xe2\xa0\x95",
    "\xe2\xa0\x96",
    "\xe2\xa0\x97",
    "\xe2\xa0\x98",
    "\xe2\xa0\x99",
    "\xe2\xa0\x9a",
    "\xe2\xa0\x9b",
    "\xe2\xa0\x9c",
    "\xe2\xa0\x9d",
    "\xe2\xa0\x9e",
    "\xe2\xa0\x9f",
    "\xe2\xa0\xa0",
    "\xe2\xa0\xa1",
    "\xe2\xa0\xa2",
    "\xe2\xa0\xa3",
    "\xe2\xa0\xa4",
    "\xe2\xa0\xa5",
    "\xe2\xa0\xa6",
    "\xe2\xa0\xa7",
    "\xe2\xa0\xa8",
    "\xe2\xa0\xa9",
    "\xe2\xa0\xaa",
    "\xe2\xa0\xab",
    "\xe2\xa0\xac",
    "\xe2\xa0\xad",
    "\xe2\xa0\xae",
    "\xe2\xa0\xaf",
    "\xe2\xa0\xb0",
    "\xe2\xa0\xb1",
    "\xe2\xa0\xb2",
    "\xe2\xa0\xb3",
    "\xe2\xa0\xb4",
    "\xe2\xa0\xb5",
    "\xe2\xa0\xb6",
    "\xe2\xa0\xb7",
    "\xe2\xa0\xb8",
    "\xe2\xa0\xb9",
    "\xe2\xa0\xba",
    "\xe2\xa0\xbb",
    "\xe2\xa0\xbc",
    "\xe2\xa0\xbd",
    "\xe2\xa0\xbe",
    "\xe2\xa0\xbf",
    "\xe2\xa1\x80",
    "\xe2\xa1\x81",
    "\xe2\xa1\x82",
    "\xe2\xa1\x83",
    "\xe2\xa1\x84",
    "\xe2\xa1\x85",
    "\xe2\xa1\x86",
    "\xe2\xa1\x87",
    "\xe2\xa1\x88",
    "\xe2\xa1\x89",
    "\xe2\xa1\x8a",
    "\xe2\xa1\x8b",
    "\xe2\xa1\x8c",
    "\xe2\xa1\x8d",
    "\xe2\xa1\x8e",
    "\xe2\xa1\x8f",
    "\xe2\xa1\x90",
    "\xe2\xa1\x91",
    "\xe2\xa1\x92",
    "\xe2\xa1\x93",
    "\xe2\xa1\x94",
    "\xe2\xa1\x95",
    "\xe2\xa1\x96",
    "\xe2\xa1\x97",
    "\xe2\xa1\x98",
    "\xe2\xa1\x99",
    "\xe2\xa1\x9a",
    "\xe2\xa1\x9b",
    "\xe2\xa1\x9c",
    "\xe2\xa1\x9d",
    "\xe2\xa1\x9e",
    "\xe2\xa1\x9f",
    "\xe2\xa1\xa0",
    "\xe2\xa1\xa1",
    "\xe2\xa1\xa2",
    "\xe2\xa1\xa3",
    "\xe2\xa1\xa4",
    "\xe2\xa1\xa5",
    "\xe2\xa1\xa6",
    "\xe2\xa1\xa7",
    "\xe2\xa1\xa8",
    "\xe2\xa1\xa9",
    "\xe2\xa1\xaa",
    "\xe2\xa1\xab",
    "\xe2\xa1\xac",
    "\xe2\xa1\xad",
    "\xe2\xa1\xae",
    "\xe2\xa1\xaf",
    "\xe2\xa1\xb0",
    "\xe2\xa1\xb1",
    "\xe2\xa1\xb2",
    "\xe2\xa1\xb3",
    "\xe2\xa1\xb4",
    "\xe2\xa1\xb5",
    "\xe2\xa1\xb6",
    "\xe2\xa1\xb7",
    "\xe2\xa1\xb8",
    "\xe2\xa1\xb9",
    "\xe2\xa1\xba",
    "\xe2\xa1\xbb",
    "\xe2\xa1\xbc",
    "\xe2\xa1\xbd",
    "\xe2\xa1\xbe",
    "\xe2\xa1\xbf",
    "\xe2\xa2\x80",
    "\xe2\xa2\x81",
    "\xe2\xa2\x82",
    "\xe2\xa2\x83",
    "\xe2\xa2\x84",
    "\xe2\xa2\x85",
    "\xe2\xa2\x86",
    "\xe2\xa2\x87",
    "\xe2\xa2\x88",
    "\xe2\xa2\x89",
    "\xe2\xa2\x8a",
    "\xe2\xa2\x8b",
    "\xe2\xa2\x8c",
    "\xe2\xa2\x8d",
    "\xe2\xa2\x8e",
    "\xe2\xa2\x8f",
    "\xe2\xa2\x90",
    "\xe2\xa2\x91",
    "\xe2\xa2\x92",
    "\xe2\xa2\x93",
    "\xe2\xa2\x94",
    "\xe2\xa2\x95",
    "\xe2\xa2\x96",
    "\xe2\xa2\x97",
    "\xe2\xa2\x98",
    "\xe2\xa2\x99",
    "\xe2\xa2\x9a",
    "\xe2\xa2\x9b",
    "\xe2\xa2\x9c",
    "\xe2\xa2\x9d",
    "\xe2\xa2\x9e",
    "\xe2\xa2\x9f",
    "\xe2\xa2\xa0",
    "\xe2\xa2\xa1",
    "\xe2\xa2\xa2",
    "\xe2\xa2\xa3",
    "\xe2\xa2\xa4",
    "\xe2\xa2\xa5",
    "\xe2\xa2\xa6",
    "\xe2\xa2\xa7",
    "\xe2\xa2\xa8",
    "\xe2\xa2\xa9",
    "\xe2\xa2\xaa",
    "\xe2\xa2\xab",
    "\xe2\xa2\xac",
    "\xe2\xa2\xad",
    "\xe2\xa2\xae",
    "\xe2\xa2\xaf",
    "\xe2\xa2\xb0",
    "\xe2\xa2\xb1",
    "\xe2\xa2\xb2",
    "\xe2\xa2\xb3",
    "\xe2\xa2\xb4",
    "\xe2\xa2\xb5",
    "\xe2\xa2\xb6",
    "\xe2\xa2\xb7",
    "\xe2\xa2\xb8",
    "\xe2\xa2\xb9",
    "\xe2\xa2\xba",
    "\xe2\xa2\xbb",
    "\xe2\xa2\xbc",
    "\xe2\xa2\xbd",
    "\xe2\xa2\xbe",
    "\xe2\xa2\xbf",
    "\xe2\xa3\x80",
    "\xe2\xa3\x81",
    "\xe2\xa3\x82",
    "\xe2\xa3\x83",
    "\xe2\xa3\x84",
    "\xe2\xa3\x85",
    "\xe2\xa3\x86",
    "\xe2\xa3\x87",
    "\xe2\xa3\x88",
    "\xe2\xa3\x89",
    "\xe2\xa3\x8a",
    "\xe2\xa3\x8b",
    "\xe2\xa3\x8c",
    "\xe2\xa3\x8d",
    "\xe2\xa3\x8e",
    "\xe2\xa3\x8f",
    "\xe2\xa3\x90",
    "\xe2\xa3\x91",
    "\xe2\xa3\x92",
    "\xe2\xa3\x93",
    "\xe2\xa3\x94",
    "\xe2\xa3\x95",
    "\xe2\xa3\x96",
    "\xe2\xa3\x97",
    "\xe2\xa3\x98",
    "\xe2\xa3\x99",
    "\xe2\xa3\x9a",
    "\xe2\xa3\x9b",
    "\xe2\xa3\x9c",
    "\xe2\xa3\x9d",
    "\xe2\xa3\x9e",
    "\xe2\xa3\x9f",
    "\xe2\xa3\xa0",
    "\xe2\xa3\xa1",
    "\xe2\xa3\xa2",
    "\xe2\xa3\xa3",
    "\xe2\xa3\xa4",
    "\xe2\xa3\xa5",
    "\xe2\xa3\xa6",
    "\xe2\xa3\xa7",
    "\xe2\xa3\xa8",
    "\xe2\xa3\xa9",
    "\xe2\xa3\xaa",
    "\xe2\xa3\xab",
    "\xe2\xa3\xac",
    "\xe2\xa3\xad",
    "\xe2\xa3\xae",
    "\xe2\xa3\xaf",
    "\xe2\xa3\xb0",
    "\xe2\xa3\xb1",
    "\xe2\xa3\xb2",
    "\xe2\xa3\xb3",
    "\xe2\xa3\xb4",
    "\xe2\xa3\xb5",
    "\xe2\xa3\xb6",
    "\xe2\xa3\xb7",
    "\xe2\xa3\xb8",
    "\xe2\xa3\xb9",
    "\xe2\xa3\xba",
    "\xe2\xa3\xbb",
    "\xe2\xa3\xbc",
    "\xe2\xa3\xbd",
    "\xe2\xa3\xbe",
    "\xe2\xa3\xbf"
};

NtResult nt_shade_subcells(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    const NtSubcellPaint *paint = context;
    if (!paint || !sample || !out || !keep || !paint->sample || paint->layout < NT_SUBCELL_CELL ||
        paint->layout > NT_SUBCELL_BRAILLE) return NT_RESULT_INVALID_ARGUMENT;
    const double x = sample->position.x, y = sample->position.y;
    NtSubcellQuery query = {.position={x+.5,y+.5},.size=sample->size,.now=sample->now,.motion=sample->motion};
    NtRgba first, second;
    double level;
    NtResult result;
    switch (paint->layout) {
    case NT_SUBCELL_CELL:
        result = paint->sample(paint->sample_context,&query,&first,&level);
        if (result == NT_RESULT_OK) *out = (NtShadeCell){.glyph={" ",1},.columns=1,.style={.foreground=paint->ink,.background=first}};
        return result;
    case NT_SUBCELL_UPPER_LOWER:
    case NT_SUBCELL_LEFT_RIGHT: {
        const bool upper = paint->layout == NT_SUBCELL_UPPER_LOWER;
        query.position = upper ? (NtPoint){x+.5,y+.25} : (NtPoint){x+.25,y+.5};
        result = paint->sample(paint->sample_context,&query,&first,&level);
        if (result != NT_RESULT_OK) return result;
        query.position = upper ? (NtPoint){x+.5,y+.75} : (NtPoint){x+.75,y+.5};
        result = paint->sample(paint->sample_context,&query,&second,&level);
        if (result == NT_RESULT_OK)
            *out = (NtShadeCell){.glyph={upper ? "\xe2\x96\x80" : "\xe2\x96\x8c",3},.columns=1,.style={.foreground=first,.background=second}};
        return result;
    }
    default: {
        static const unsigned bits[8] = {1,8,2,16,4,32,64,128};
        unsigned mask = 0;
        for (unsigned k = 0; k < 8; ++k) {
            query.position = (NtPoint){x+(k%2+.5)/2,y+(k/2+.5)/4};
            result = paint->sample(paint->sample_context,&query,&first,&level);
            if (result != NT_RESULT_OK) return result;
            double threshold = .5;
            if (paint->threshold) {
                result = paint->threshold(paint->threshold_context,sample->position,k,&threshold);
                if (result != NT_RESULT_OK) return result;
            }
            if (level > threshold) mask |= bits[k];
        }
        query.position = (NtPoint){x+.5,y+.5};
        result = paint->sample(paint->sample_context,&query,&first,&level);
        if (result == NT_RESULT_OK) *out = (NtShadeCell){.glyph={braille[mask],3},.columns=1,.style={.foreground=first,.background=paint->paper}};
        return result;
    }
    }
}
