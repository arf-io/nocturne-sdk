#ifndef NOCTURNE_SCENE_H
#define NOCTURNE_SCENE_H

#include <nocturne/component.h>
#include <nocturne/expression.h>
#include <nocturne/plot.h>
#include <nocturne/property.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A retained scene driven by JSON commands. It owns an NtTree, a value
 * store, triggers, scheduled commands, delivered events and a table of
 * elements, each created by an element op and realized as tree nodes.
 *
 * Every nt_scene_command is one transaction: the commands run against a
 * trial copy of the scene model, every element they touch is realized, and
 * only then is the trial committed. On any failure nothing observable
 * changes (model, info, snapshot or frame) and nt_scene_error explains it.
 * See docs/SCENE.md for the vocabulary, clock and rollback contracts. */
typedef struct NtScene NtScene;

/* Zero members select stock behavior: 120 value steps per second, at most
 * 64 values, 32 triggers, 32 scheduled commands, 64 undelivered events,
 * 4096 elements and 32 style rules, and the stock JSON limits. */
/* advance_chunk_steps: zero makes every nt_scene_advance one transaction.
 * N commits the advance every N value steps (240 is a common choice): a failure in a later chunk keeps the chunks before it, and the
 * scene stands at the end of the last committed chunk. resources caps the
 * resource table (stock 256). */
typedef struct NtSceneOptions {
    uint32_t steps_per_second;
    uint32_t values, triggers, schedules, intents, elements;
    NtJsonLimits json;
    uint32_t style_rules;
    uint32_t advance_chunk_steps;
    uint32_t resources;
} NtSceneOptions;

NtResult nt_scene_create(const NtAllocator *allocator, const NtSceneOptions *options, NtScene **out);
void nt_scene_destroy(NtScene *scene);
/* The tree, for C code. Nodes the scene did not create are left alone;
 * nodes it did create are reconciled to the scene model after commands. */
NtTree *nt_scene_tree(NtScene *scene);

/* One command object, or an array of them, as one transaction. */
NtResult nt_scene_command(NtScene *scene, NtByteView json);
/* "where: why" for the last failure, or "" after a success. where is a
 * path into the command, such as "$[2].fill". After an advance that dropped
 * a scheduled command it says which and why, although the advance succeeded. */
const char *nt_scene_error(const NtScene *scene);

/* Run value steps up to now (scheduled commands, then triggers, in steps
 * of 1/steps_per_second), then tick the tree. Time is monotonic. A failing
 * trigger rolls the whole advance back. A scheduled command that is refused
 * when it falls due is dropped and the time goes on: the advance succeeds,
 * and nt_scene_error says "schedule <id>: why" until the next call. */
NtResult nt_scene_advance(NtScene *scene, NtTimeUs now, NtMotionPolicy motion);
NtTimeUs nt_scene_time(const NtScene *scene);
/* Publish the tree at size. The frame borrows from the tree. When nothing was
 * invalidated since the last render, at the same size and motion, the last
 * frame is returned as it is, without painting it again, unless the scene's
 * time has moved and that paint read the time (nt_paint_time, a shade or a
 * paint hook). A scene that has used an operation or callback from outside
 * nt_scene_register_stock is painted at every render: what those draw may
 * change for reasons the scene cannot see. */
NtResult nt_scene_render(NtScene *scene, NtCellSize size, const NtFrame **out);
/* Route one input event through the tree, then turn the intents it raised
 * into scene events ("/element/<id>/<what>") and run one value tick. */
NtResult nt_scene_dispatch(NtScene *scene, const NtEvent *event, NtByteView key_text,
                           const NtDispatchPolicy *policy, NtDispatchResult *out);

/* JSON descriptions. info: elements, values, valueDescriptors, triggers,
 * intents and pending schedules. A text-effect element has endsUs, the
 * scene time its last cluster settles, which can be later than the
 * transition's durationUs: that is each cluster's own duration. help: every registered op with its
 * fields, and every registered callback. A snapshot holds the whole model
 * and runtime state, including property-backed component state that input
 * changed and the focused element; restore replaces the scene with it in a
 * new tree (so nt_scene_tree changes), or fails and leaves the scene and its
 * tree unchanged. Restoring an earlier snapshot is how time goes backward.
 * The writer is reset first. */
NtResult nt_scene_info(NtScene *scene, NtJsonWriter *out);
NtResult nt_scene_help(const NtScene *scene, NtJsonWriter *out);
NtResult nt_scene_snapshot(NtScene *scene, NtJsonWriter *out);
NtResult nt_scene_restore(NtScene *scene, NtByteView snapshot);

/* ---- vocabulary ---- */

typedef enum NtSceneType {
    NT_SCENE_NUMBER,      /* JSON number */
    NT_SCENE_INTEGER,     /* integral JSON number */
    NT_SCENE_BOOLEAN,
    NT_SCENE_STRING,      /* UTF-8 without NUL; BOUNDED limits its byte length */
    NT_SCENE_CHOICE,      /* one of the space-separated names in choices */
    NT_SCENE_COLOR,       /* "#rrggbb", "#rrggbbaa", 0xRRGGBB, or {"space","channels","alpha"} */
    NT_SCENE_GLYPH,       /* one single-column cluster, or "" for the stock glyph */
    NT_SCENE_ELEMENT,     /* the id of an existing element */
    NT_SCENE_PATH,        /* a value path, "/..." */
    NT_SCENE_JSON,        /* any JSON */
    NT_SCENE_OBJECT,      /* members described by fields */
    NT_SCENE_EXPRESSION,  /* a data expression over the scene's values */
    NT_SCENE_CONDITION,   /* a condition tree over the scene's values */
    NT_SCENE_COMMAND,     /* a command object for a registered op */
    NT_SCENE_CALLBACK,    /* the name of a registered callback of kind `choices` */
    NT_SCENE_MAP,         /* an object with any keys, each value described by fields[0] */
    NT_SCENE_TUPLE,       /* an array of exactly field_count items, item k described by fields[k] */
    NT_SCENE_RESOURCE     /* the id of an existing resource made by one of the space-separated ops in choices */
} NtSceneType;

enum {
    NT_SCENE_REQUIRED = 1u << 0,
    NT_SCENE_LIST = 1u << 1,      /* An array of items of the type, min_items..max_items long. */
    NT_SCENE_DYNAMIC = 1u << 2,   /* Command ops: also {"expression": E}, evaluated once. Element fields always are. */
    NT_SCENE_NULLABLE = 1u << 3,  /* null is accepted and reads as absent. */
    NT_SCENE_BOUNDED = 1u << 4    /* minimum and maximum apply. */
};

typedef struct NtSceneField {
    const char *name;
    NtSceneType type;
    uint32_t flags;
    double minimum, maximum;
    const char *choices;
    const char *fallback;         /* JSON text used when the field is absent. */
    const char *help;
    const struct NtSceneField *fields;
    size_t field_count;
    size_t min_items, max_items;  /* Zero max selects 4096. */
    NtPropertyId property;        /* Element fields: a change writes this node property instead of realizing. */
} NtSceneField;

/* Validated arguments. A view reads one value; absent values read as zero,
 * false, empty or the stock glyph, after the field's fallback. Text is
 * decoded and stays valid for the callback. */
typedef struct NtSceneArgs NtSceneArgs;
/* item marks one item of a LIST field, so a list of tuples indexes twice. */
typedef struct NtSceneArg { const NtSceneArgs *args; const NtSceneField *field; uint32_t token; bool item; } NtSceneArg;
NtSceneArg nt_scene_get(const NtSceneArgs *args, const char *name);
bool nt_scene_present(NtSceneArg arg);
NtSceneArg nt_scene_member(NtSceneArg object, const char *name);
/* Items of a LIST field, or the positions of a TUPLE. */
size_t nt_scene_items(NtSceneArg list);
NtSceneArg nt_scene_item(NtSceneArg list, size_t index);
double nt_scene_number(NtSceneArg arg);
int64_t nt_scene_integer(NtSceneArg arg);
bool nt_scene_bool(NtSceneArg arg);
NtByteView nt_scene_text(NtSceneArg arg);
/* The index of a CHOICE value in its choices. */
size_t nt_scene_choice(NtSceneArg arg);
NtRgba nt_scene_color(NtSceneArg arg);
NtGlyph nt_scene_glyph(NtSceneArg arg);
/* The value's own document and token, or NULL when absent. */
const NtJson *nt_scene_json(NtSceneArg arg, uint32_t *token);

typedef struct NtSceneContext NtSceneContext;
/* COMMAND ops run inside the transaction against the trial model. ELEMENT
 * ops create or update one element: the scene merges the command's fields
 * into the element's authored fields, resolves expressions and fallbacks,
 * and calls apply to realize the node (mount it, or update the node it
 * mounted before). A failing apply fails the command. Any element field,
 * at any depth, may be {"expression": E}: E is re-evaluated whenever the
 * scene settles (after each command, advance and dispatch) and the element
 * is realized again when a resolved value changed. */
typedef NtResult (*NtSceneApply)(NtSceneContext *context, const NtSceneArgs *args, void *user);
/* RESOURCE ops create a shared, immutable object with an id (common field
 * "id"), such as a mesh, a font or a palette: apply builds it and hands it
 * over with nt_scene_context_provide. Elements and other resources name it
 * in RESOURCE fields. Create dependencies before consumers; remove
 * consumers before resources: remove-resource fails while any element or
 * resource names it. Issuing the op again with the same id replaces the
 * object and realizes its consuming elements again; a resource other
 * resources depend on cannot be replaced. */
typedef enum NtSceneOpKind { NT_SCENE_OP_COMMAND, NT_SCENE_OP_ELEMENT, NT_SCENE_OP_RESOURCE } NtSceneOpKind;
enum {
    NT_SCENE_OP_TOP_LEVEL = 1u << 0  /* Not allowed inside batch, trigger commands or schedule. */
};
/* Element ops may keep live state that input or time changed and the
 * fields do not hold (an edited document, a caret). save writes it as one
 * JSON value into snapshots; load puts it back after a restore realized
 * the element. Both are optional. */
typedef NtResult (*NtSceneSave)(NtSceneContext *context, NtJsonWriter *out, void *user);
typedef NtResult (*NtSceneLoad)(NtSceneContext *context, const NtJson *json, uint32_t token, void *user);
typedef struct NtSceneOp {
    const char *name, *help;
    NtSceneOpKind kind;
    const NtSceneField *fields;
    size_t field_count;
    NtSceneApply check;           /* Optional cross-field validation after the table. */
    NtSceneApply apply;
    void *user;
    uint32_t flags;
    /* Space-separated public C functions the op drives, such as
     * "nt_label_mount nt_label_set". Listed in help; the vocabulary test
     * checks every public mount function has an op. */
    const char *realizes;
    NtSceneSave save;
    NtSceneLoad load;
    /* Optional: after each dispatch and advance, turn component output
     * (input-effect records, deposits) into scene events with
     * nt_scene_context_emit. */
    NtSceneApply collect;
} NtSceneOp;

/* The op record is copied; field tables and strings are borrowed and must
 * outlive the registration. Registering an existing name replaces it.
 * Element ops get the common fields id, parent, role, enabled, focusable,
 * hitTestable and paintHook, which their tables must not redefine. */
NtResult nt_scene_register(NtScene *scene, const NtSceneOp *op);
NtResult nt_scene_unregister(NtScene *scene, const char *name);
const NtSceneOp *nt_scene_find_op(const NtScene *scene, const char *name);
/* Values, bindings, triggers, schedules, events, style rules, batch, remove,
 * remove-resource and reset, an element op for each stock component of the
 * core library, and resource ops for what they consume. The spatial and
 * simulation libraries register theirs with nt_scene_register_spatial
 * (<nocturne/scene_spatial.h>) and nt_scene_register_simulation. */
NtResult nt_scene_register_stock(NtScene *scene);

/* Named callbacks let documents stay pure data while applications supply
 * formulas. PAINT_HOOK carries a whole hook record (elements name it in
 * paintHook), DIGITS_INK a segment ink, and FUNCTION an opaque function
 * an op interprets after checking its signature string. The record and
 * name are copied; user pointers are borrowed.
 *
 * A CALLBACK field is the callback's name, or {"callback": name, "params":
 * JSON} to give the formula its parameters as data. With make, each
 * realization of the element instantiates the callback: make receives the
 * parameters (NULL when absent) and the element's arguments and returns an
 * instance that replaces user for that element (the paint hook's user, the
 * function's first argument). release frees an instance once the element's
 * node no longer uses it: after the next realization or the removal. */
typedef enum NtSceneCallbackKind {
    NT_SCENE_CALLBACK_PAINT_HOOK, NT_SCENE_CALLBACK_DIGITS_INK, NT_SCENE_CALLBACK_FUNCTION
} NtSceneCallbackKind;
typedef struct NtSceneCallback {
    const char *name;
    NtSceneCallbackKind kind;
    NtPaintHook paint;
    NtDigitsInk ink;
    void (*function)(void);
    void *user;
    const char *signature;
    const char *help;
    NtResult (*make)(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t token, void **instance);
    void (*release)(void *user, void *instance);
} NtSceneCallback;
NtResult nt_scene_register_callback(NtScene *scene, const NtSceneCallback *callback);
NtResult nt_scene_unregister_callback(NtScene *scene, const char *name);
const NtSceneCallback *nt_scene_find_callback(const NtScene *scene, const char *name);

/* ---- op context ---- */

NtScene *nt_scene_context_scene(NtSceneContext *context);
NtTree *nt_scene_context_tree(NtSceneContext *context);
NtTimeUs nt_scene_context_time(const NtSceneContext *context);
/* Element ops: the scene time of the last command that changed the
 * element's fields (its creation, an update, a bound value). An advance
 * realizes elements once at its end, so a command scheduled within it is
 * realized at the advance's time; this is when it was given. */
NtTimeUs nt_scene_context_authored_time(const NtSceneContext *context);
/* Record why the op failed; returning an error without a message uses a
 * generic one. at names a field, or NULL for the op. */
NtResult nt_scene_context_fail(NtSceneContext *context, const char *at, const char *message);
/* COMMAND ops: run another command inside this transaction, so an op can
 * be defined in terms of other ops. The trial value store is readable. */
NtResult nt_scene_context_command(NtSceneContext *context, NtByteView json);
const NtStore *nt_scene_context_store(const NtSceneContext *context);
/* ELEMENT ops. */
const char *nt_scene_context_element(const NtSceneContext *context);
NtNodeId nt_scene_context_parent(const NtSceneContext *context);
/* The node realized before, or a zero id for the first realization. */
NtNodeId nt_scene_context_node(const NtSceneContext *context);
/* Report the element's node after mounting or replacing it. */
NtResult nt_scene_context_bind(NtSceneContext *context, NtNodeId node);
NtMountOptions nt_scene_context_mount(const NtSceneContext *context);
/* Per-element memory that persists across realizations (zeroed on first
 * use), for component inputs that are borrowed or objects the element owns.
 * release (optional) runs once, with the memory, when the element is gone
 * from every model; the first request fixes it. */
NtResult nt_scene_context_memory(NtSceneContext *context, size_t bytes, void (*release)(void *memory), void **out);
/* The node of any element of the trial model by id, so ops can address
 * other elements (focus, reparenting, composed components). Fails for an
 * unknown id or an element not realized yet in this transaction. */
NtResult nt_scene_context_lookup(const NtSceneContext *context, const char *id, NtNodeId *out);
/* The elements of the trial model in creation order, and each one's
 * authored fields: the members of every command for it merged in order
 * (nulls on nullable fields removed), before expressions and fallbacks
 * resolve; the root token is 0. Lets an op that translates another
 * vocabulary update an element from what earlier commands authored. The
 * document is borrowed until the next command or realization. */
size_t nt_scene_context_element_count(const NtSceneContext *context);
const char *nt_scene_context_element_at(const NtSceneContext *context, size_t index, const char **op);
NtResult nt_scene_context_authored(const NtSceneContext *context, const char *id, const NtJson **json, const char **op);
/* The callback a CALLBACK argument names, or NULL. */
const NtSceneCallback *nt_scene_context_callback(NtSceneContext *context, NtSceneArg arg);
/* The callback with its instance for this realization: make's result, or
 * the registered user without make. Fails for an absent or unknown name. */
NtResult nt_scene_context_instance(NtSceneContext *context, NtSceneArg arg, const NtSceneCallback **callback,
                                   void **instance);
/* Zeroed memory that lives as long as this realization of the element: it
 * is freed after the element's next successful realization, or when the
 * element is gone. For arrays a component borrows until its next set. */
NtResult nt_scene_context_keep(NtSceneContext *context, size_t bytes, void **out);
/* The object of the resource a RESOURCE argument names, and its op name. */
NtResult nt_scene_context_resource(NtSceneContext *context, NtSceneArg arg, void **object, const char **op);
/* RESOURCE ops: hand over the built object. destroy (optional) runs once
 * when no model holds the resource any more. */
NtResult nt_scene_context_provide(NtSceneContext *context, void *object, void (*destroy)(void *object));

/* collect: raise the event "/element/<id>/<what>" with a value and an
 * optional JSON payload (NULL or empty for none), delivered to event rules
 * in the same transaction. */
NtResult nt_scene_context_emit(NtSceneContext *context, const char *what, double value, NtByteView payload);

/* Name a node the host mounted itself, so the intents it raises through
 * nt_scene_dispatch become events "/host/<name>/<what>" (the same <what> as
 * elements). An empty or NULL name forgets the node. Intents of unnamed
 * host nodes become "/host/node/<what>" with the node's slot and generation
 * as payload. Names live with the tree: a restore or reset forgets them. */
NtResult nt_scene_name_node(NtScene *scene, NtNodeId node, const char *name);

/* ---- component packs (docs/PACKS.md) ----
 *
 * A pack is a named, versioned set of ready components in the scene
 * vocabulary ("format": "nocturne.pack.v1"): commands with $id, palette role
 * and $(parameter) tokens, interaction rules, and fields to merge into an
 * element of a given kind. Packs are vocabulary like ops and callbacks: kept
 * beside the model, never in snapshots, kept by reset and restore. The
 * "place" op makes one component in its transaction.
 *
 * register reads and checks the document (its own limits: 16 MiB, 2^21
 * tokens, depth 40) and keeps a copy; a pack of the same name is replaced.
 * An invalid document is INVALID_ARGUMENT with nt_scene_error saying where.
 * unregister forgets one; what was placed from it stays. expand writes what
 * place would run for a request (the fields of place, and targetOp, the op
 * of the element target names) without running it:
 * {"pack","component","root","size","commands","hidden","rules","fields"}.
 * All three are WRONG_PHASE inside a transaction. */
NtResult nt_scene_register_pack(NtScene *scene, NtByteView json);
NtResult nt_scene_unregister_pack(NtScene *scene, const char *name);
NtResult nt_scene_expand(NtScene *scene, NtByteView request, NtJsonWriter *out);

/* ---- reading a program (docs/SCENE.md, "Importing a program") ----
 *
 * import reads the source of a program in C, Rust, Go, Python or
 * TypeScript, chosen by the extension of name (.c .h .rs .go .py .ts .mts
 * .tsx), and writes the scene commands in its string literals, in the order
 * they are written. It never compiles, runs or evaluates the source: the
 * literals are decoded and joined as the language would join them, and a
 * part put together at run time (a format placeholder, a variable spliced
 * in, ${...}) is set aside. Where the file gives that part one literal
 * value, it is used and listed under "assumed"; otherwise a computed text
 * is shown as "…" and a computed value is left out, each listed under
 * "unread" with its line:
 *   {"language", "commands": [{"line", "command", "computed" (true when parts were set aside)}],
 *    "feeds": [{"line", "entries"}], "packs": [{"line", "pack"}],
 *    "size": [columns, rows] (from a scene document, when there is one),
 *    "project": {"line", "text"} (a Studio project carried in comments),
 *    "unread": [{"line", "what"}], "assumed": [{"line", "what"}],
 *    "calls": how many nt_ calls it makes,
 *    "typed": [{"line", "call", "op"}] (each call an op of this scene
 *    realizes, nt_label_mount: label; its arguments are not read)}
 * The commands are not run: check them with nt_scene_command on a scene.
 * INVALID_ARGUMENT, with nt_scene_error saying why ("line N: ..." where a
 * line is to blame), for another extension, a file over
 * NT_SCENE_IMPORT_BYTES, a NUL byte or invalid UTF-8, a scene command that
 * is not valid JSON, a file with no scene commands and no Nocturne calls,
 * and a file past what the reader holds: more than 1,048,576 names,
 * literals and marks, more than 524,288 parts of strings (a format
 * placeholder is one), or strings over more than 1,048,576 lines, an
 * object of more than 4,096 members, and a literal holding private-use
 * characters of U+E000, U+F0000 and U+100000 on beside a computed part.
 * Out of memory is ALLOCATION_FAILED. Measured in a Debug build, a file of
 * up to 16 MiB takes at most 0.6 s, whatever keys it chooses, and holds at
 * most about 150 MiB, whatever it holds; "unread", "assumed" and
 * "typed" list at most 1,000 entries each ("calls" counts them all), the
 * last note saying how many more there were. Strings and templates nested
 * more than 256 deep make the rest of the file one computed part, with a
 * note. The text may be any bytes: nothing past source.count is read.
 * WRONG_PHASE inside a transaction. */
enum { NT_SCENE_IMPORT_BYTES = 16 * 1024 * 1024 };
NtResult nt_scene_import(NtScene *scene, const char *name, NtByteView source, NtJsonWriter *out);

#ifdef __cplusplus
}
#endif
#endif
