#ifndef NOCTURNE_SCENE_FIELDS_H
#define NOCTURNE_SCENE_FIELDS_H

#include "scene_internal.h"

#include <nocturne/layout.h>
#include <nocturne/plot.h>
#include <nocturne/widgets.h>

/* Field-table shorthand and the records the stock ops share. */
#define FLD(n, t, fl, lo, hi, ch, fb, help_) {.name = n, .type = t, .flags = fl, .minimum = lo, .maximum = hi, .choices = ch, .fallback = fb, .help = help_, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0}
#define OBJ(n, sub, help_) {.name = n, .type = NT_SCENE_OBJECT, .flags = 0, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = help_, .fields = sub, .field_count = sizeof sub / sizeof *sub, .min_items = 0, .max_items = 0, .property = 0}
#define LST(n, sub, lo, hi, help_) {.name = n, .type = NT_SCENE_OBJECT, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = help_, .fields = sub, .field_count = sizeof sub / sizeof *sub, .min_items = lo, .max_items = hi, .property = 0}
#define TUP(n, sub, fl, lo, hi, help_) {.name = n, .type = NT_SCENE_TUPLE, .flags = fl, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = help_, .fields = sub, .field_count = sizeof sub / sizeof *sub, .min_items = lo, .max_items = hi, .property = 0}
#define PRP(n, t, prop, help_) {.name = n, .type = t, .flags = 0, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = help_, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = prop}
#define CBK(n, kind_, fl, help_) {.name = n, .type = NT_SCENE_CALLBACK, .flags = fl, .minimum = 0, .maximum = 0, .choices = kind_, .fallback = NULL, .help = help_, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0}
#define RES(n, ops, fl, help) {n, NT_SCENE_RESOURCE, fl, 0, 0, ops, NULL, help, NULL, 0, 0, 0, 0}
#define COUNT(t) (sizeof t / sizeof *t)
enum { B = NT_SCENE_BOUNDED, R = NT_SCENE_REQUIRED };

extern const NtSceneField style_fields[2], insets_fields[4], width_fields[2], pattern_fields[4], ramp_fields[2],
    border_fields[7], extent_fields[3], item_fields[4], marks_fields[13], control_style_fields[5],
    label_style_fields[8], title_fields[2], size_fields[2], panel_fields[7], rect_fields[4];

NtCellStyle style_of(NtSceneArg o);
NtBoxInsets insets_of(NtSceneArg o);
NtWidthPolicy width_of(NtSceneArg o);
NtGlyphPattern pattern_of(NtSceneArg o);
NtGlyphRamp ramp_of(NtSceneArg o);
NtBorderGlyphs border_of(NtSceneArg o);
NtExtentRange extent_of(NtSceneArg o);
NtBoxItem box_item_of(NtSceneArg o);
NtMark mark_of(NtSceneArg o);
NtControlStyle control_style_of(NtSceneArg o);
NtLabelStyle label_style_of(NtSceneArg o, bool top);
NtResult place(NtSceneContext *c, NtResult mounted, const NtNodeId *node);
NtMountOptions mount_of(NtSceneContext *c, const NtSceneArgs *a, bool interactive);

/* scene_views.c */
NtResult scene_register_views(NtScene *scene);
/* scene_assets.c */
NtResult scene_register_assets(NtScene *scene);
NtResult scene_material_hook(NtSceneContext *c, NtSceneArg arg, NtPaintHook *out);
extern const NtSceneField scene_ground_fields[3], scene_sample_paint_fields[5];
/* Editor key bindings: the list field's members, and the map of a list.
 * An absent list selects nt_editor_stock_keys; an empty one is no keys
 * (NULL). A given list is kept for the transaction. */
/* The paint of a paint resource field, or NULL when the field is absent. */
NtResult scene_paint_of(NtSceneContext *c, NtSceneArg arg, const NtPaint **out);
extern const NtSceneField scene_binding_fields[7];
NtResult scene_keys_of(NtSceneContext *c, NtSceneArg list, const NtEditorKeyMap **out);
NtPlotGround scene_ground_of(NtSceneArg o);
NtResult scene_sample_paint_of(NtSceneContext *c, NtSceneArg o, NtPlotPaint *out);

#endif
