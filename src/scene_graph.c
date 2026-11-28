#include <nocturne/scene_graph.h>

#include <stdlib.h>

#define FLD(n, t, fl, lo, hi, ch, fb, help_) {.name = n, .type = t, .flags = fl, .minimum = lo, .maximum = hi, .choices = ch, .fallback = fb, .help = help_, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0}
#define OBJ(n, sub, help_) {.name = n, .type = NT_SCENE_OBJECT, .flags = 0, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = help_, .fields = sub, .field_count = sizeof sub / sizeof *sub, .min_items = 0, .max_items = 0, .property = 0}
enum { R = NT_SCENE_REQUIRED, B = NT_SCENE_BOUNDED };

static const NtSceneField node_fields[] = {
    FLD("id", NT_SCENE_INTEGER, R | B, 1, 9007199254740991.0, NULL, NULL, NULL),
    FLD("pinned", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "Keep x and y."),
    FLD("x", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, NULL),
    FLD("y", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, "Increasing down."),
};
static const NtSceneField edge_fields[] = {
    FLD("id", NT_SCENE_INTEGER, R | B, 1, 9007199254740991.0, NULL, NULL, NULL),
    FLD("source", NT_SCENE_INTEGER, R | B, 1, 9007199254740991.0, NULL, NULL, NULL),
    FLD("target", NT_SCENE_INTEGER, R | B, 1, 9007199254740991.0, NULL, NULL, NULL),
    FLD("directed", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
};
static const NtSceneField layout_fields[] = {
    FLD("kind", NT_SCENE_CHOICE, 0, 0, 0, "layered radial force", NULL, NULL),
    FLD("forceIterations", NT_SCENE_INTEGER, B, 0, NT_GRAPH_MAX_ITERATIONS, NULL, NULL, "Zero selects 24."),
};
static const NtSceneField label_fields[] = {
    FLD("node", NT_SCENE_INTEGER, R | B, 1, 9007199254740991.0, NULL, NULL, NULL),
    FLD("text", NT_SCENE_STRING, B, 0, NT_GRAPH_MAX_LABEL_BYTES, NULL, NULL, NULL),
};
static const NtSceneField width_fields[] = {
    FLD("ambiguous", NT_SCENE_INTEGER, B, 1, 2, NULL, "1", NULL), FLD("emoji", NT_SCENE_INTEGER, B, 1, 2, NULL, "2", NULL),
};
static const NtSceneField size_fields[] = {
    FLD("columns", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL), FLD("rows", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL),
};
static const NtSceneField graph_fields[] = {
    {.name = "nodes", .type = NT_SCENE_OBJECT, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = NULL, .fields = node_fields, .field_count = 4, .min_items = 0, .max_items = NT_GRAPH_MAX_NODES, .property = 0},
    {.name = "edges", .type = NT_SCENE_OBJECT, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = NULL, .fields = edge_fields, .field_count = 4, .min_items = 0, .max_items = NT_GRAPH_MAX_EDGES, .property = 0},
    OBJ("layout", layout_fields, NULL),
    {.name = "labels", .type = NT_SCENE_OBJECT, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = NULL, .fields = label_fields, .field_count = 2, .min_items = 0, .max_items = NT_GRAPH_MAX_NODES, .property = 0},
    OBJ("width", width_fields, NULL),
    OBJ("preferred", size_fields, NULL),
    FLD("node", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL), FLD("pinned", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
    FLD("edge", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL), FLD("selected", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
    FLD("background", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
};

static NtResult apply_graph(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtSceneArg nodes = nt_scene_get(a, "nodes"), edges = nt_scene_get(a, "edges"), labels = nt_scene_get(a, "labels");
    const size_t n = nt_scene_items(nodes), m = nt_scene_items(edges), l = nt_scene_items(labels);
    NtGraphNode *node = calloc(n ? n : 1, sizeof *node);
    NtGraphEdge *edge = calloc(m ? m : 1, sizeof *edge);
    NtGraphLabel *label = calloc(l ? l : 1, sizeof *label);
    NtResult r = node && edge && label ? NT_RESULT_OK : NT_RESULT_ALLOCATION_FAILED;
    for (size_t i = 0; !r && i < n; i++) {
        const NtSceneArg d = nt_scene_item(nodes, i);
        node[i] = (NtGraphNode){.id = (NtGraphId)nt_scene_integer(nt_scene_member(d, "id")), .pinned = nt_scene_bool(nt_scene_member(d, "pinned")),
                                .position = {nt_scene_number(nt_scene_member(d, "x")), nt_scene_number(nt_scene_member(d, "y"))}};
    }
    for (size_t i = 0; !r && i < m; i++) {
        const NtSceneArg d = nt_scene_item(edges, i);
        edge[i] = (NtGraphEdge){.id = (NtGraphId)nt_scene_integer(nt_scene_member(d, "id")),
                                .source = (NtGraphId)nt_scene_integer(nt_scene_member(d, "source")),
                                .target = (NtGraphId)nt_scene_integer(nt_scene_member(d, "target")), .directed = nt_scene_bool(nt_scene_member(d, "directed"))};
    }
    for (size_t i = 0; !r && i < l; i++) {
        const NtSceneArg d = nt_scene_item(labels, i);
        label[i] = (NtGraphLabel){.node = (NtGraphId)nt_scene_integer(nt_scene_member(d, "node")), .text = nt_scene_text(nt_scene_member(d, "text"))};
    }
    const NtSceneArg layout = nt_scene_get(a, "layout"), width = nt_scene_get(a, "width"), preferred = nt_scene_get(a, "preferred");
    const NtGraphViewOptions o = {
        .data = {.nodes = n ? node : NULL, .node_count = n, .edges = m ? edge : NULL, .edge_count = m},
        .layout = {.kind = (NtGraphLayoutKind)nt_scene_choice(nt_scene_member(layout, "kind")), .force_iterations = (uint32_t)nt_scene_integer(nt_scene_member(layout, "forceIterations"))},
        .labels = l ? label : NULL, .label_count = l,
        .width = {.ambiguous = (NtWidthChoice)nt_scene_integer(nt_scene_member(width, "ambiguous")), .emoji = (NtWidthChoice)nt_scene_integer(nt_scene_member(width, "emoji"))},
        .preferred = {(uint32_t)nt_scene_integer(nt_scene_member(preferred, "columns")), (uint32_t)nt_scene_integer(nt_scene_member(preferred, "rows"))},
        .node = nt_scene_color(nt_scene_get(a, "node")), .pinned = nt_scene_color(nt_scene_get(a, "pinned")), .edge = nt_scene_color(nt_scene_get(a, "edge")),
        .selected = nt_scene_color(nt_scene_get(a, "selected")), .background = nt_scene_color(nt_scene_get(a, "background"))};
    NtGraphViewOptions fixed = o;
    if (!nt_scene_present(width)) fixed.width = (NtWidthPolicy){.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO};
    const NtNodeId existing = nt_scene_context_node(c);
    if (!r) {
        if (existing.tree) r = nt_graph_view_set(nt_scene_context_tree(c), existing, &fixed);
        else {
            NtMountOptions mount = nt_scene_context_mount(c);
            mount.focusable = mount.hit_testable = true;
            NtNodeId out;
            r = nt_graph_view_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount, &fixed, &out);
            if (!r) r = nt_scene_context_bind(c, out);
        }
    }
    free(node);
    free(edge);
    free(label);
    return r;
}

NtResult nt_scene_register_graph(NtScene *scene)
{
    const NtSceneOp op = {.name = "graph", .help = "A laid-out node and edge graph view.", .kind = NT_SCENE_OP_ELEMENT, .fields = graph_fields,
                          .field_count = sizeof graph_fields / sizeof *graph_fields, .check = NULL, .apply = apply_graph, .user = NULL, .flags = 0,
                          .realizes = "nt_graph_view_mount nt_graph_view_set", .save = NULL, .load = NULL, .collect = NULL};
    return nt_scene_register(scene, &op);
}
