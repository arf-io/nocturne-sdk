#ifndef NOCTURNE_WIDGETS_H
#define NOCTURNE_WIDGETS_H

#include <nocturne/layout.h>
#include <nocturne/shade.h>
#include <nocturne/skin.h>
#include <nocturne/text_layout.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct NtLabelStyle {
    NtWidthPolicy width;    /* Set both ambiguous and emoji widths. */
    NtWrapMode wrap;
    NtTextAlign align;
    NtDirection direction;
    uint32_t tab_stop;      /* Must be positive. */
    bool ellipsis;
    NtCellStyle color;
} NtLabelStyle;

typedef struct NtLabelOptions { NtByteView text; NtLabelStyle style; } NtLabelOptions;

/* A panel background drawn over the fill and beneath the frame. The
 * shade sees every cell already drawn under the panel, so it can be
 * translucent glass over what is behind, a tint, a procedural or textured
 * paint, or scanlines. Animate it with a paint hook's repaint_us. The
 * context is borrowed for the life of the options. */
typedef struct NtPanelBackground { NtCellShade shade; void *context; } NtPanelBackground;

/* The frame strokes default to light square corners, or to ASCII when
 * ascii is set. nt_border_glyphs supplies rounded, double and heavy sets,
 * and any stroke can be given on its own. */
typedef struct NtPanelOptions {
    NtRgba fill;
    NtBoxInsets padding;
    bool framed, ascii;
    NtCellStyle border;
    NtLabelOptions title;
    const NtClipMask *body_mask;  /* Optional child-local shape. */
    NtBorderGlyphs glyphs;
    NtPanelBackground background;
    uint32_t title_inset;         /* Columns from the frame's left edge to the title; zero is one. */
} NtPanelOptions;

/* The rule glyph defaults to a light line, or to ASCII when ascii is set.
 * A pattern repeats along the rule and travels when it has a step. */
typedef struct NtRuleOptions {
    bool vertical, ascii;
    NtCellStyle color;
    NtGlyphPattern pattern;
} NtRuleOptions;

/* Stock components own copies of counted text and optional mask spans.
 * A label and a rule are leaves. A panel or fill-only box has at most one
 * direct child, which can itself be a container. Setters retain the mount
 * and either replace all options or leave the prior options intact. */
NtResult nt_label_mount(NtTree *tree, NtNodeId parent, NtMountOptions options,
                        const NtLabelOptions *label, NtNodeId *out);
NtResult nt_label_set(NtTree *tree, NtNodeId node, const NtLabelOptions *label);
NtResult nt_panel_mount(NtTree *tree, NtNodeId parent, NtMountOptions options,
                        const NtPanelOptions *panel, NtNodeId *out);
NtResult nt_panel_set(NtTree *tree, NtNodeId node, const NtPanelOptions *panel);
NtResult nt_rule_mount(NtTree *tree, NtNodeId parent, NtMountOptions options,
                       NtRuleOptions rule, NtNodeId *out);
NtResult nt_rule_set(NtTree *tree, NtNodeId node, NtRuleOptions rule);

#ifdef __cplusplus
}
#endif
#endif
