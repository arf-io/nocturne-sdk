#ifndef NOCTURNE_SCENE_INTERNAL_H
#define NOCTURNE_SCENE_INTERNAL_H

#include <nocturne/controls.h>
#include <nocturne/event_rules.h>
#include <nocturne/scene.h>

#include "expression_internal.h"
#include "heap_internal.h"

/* The latest scene time: 2^53 - 1 us, 285 years, the last one a double and a
 * JSON number hold exactly. Absolute times are refused beyond it. */
#define SCENE_LAST_US UINT64_C(9007199254740991)

enum { SCENE_ID_BYTES = 64, SCENE_ERROR_BYTES = 384, SCENE_EVENT_BYTES = 128 };

typedef struct ValueMeta {
    bool readonly;
    char *bind_element, *bind_field;
} ValueMeta;

typedef struct Trigger {
    bool used;
    int id;
    NtJson *command;               /* Authored command, for snapshots. */
    int target, source;            /* Value slots; source is the scalar form's slot or -1. */
    NtCondition *condition;        /* Scalar leaf or tree; NULL with a guard expression. */
    NtExpression *guard, *formula, *data;
    int action, edge;
    double value;
    bool from_intent;
    uint64_t debounce_us, cooldown_us;
    char event[SCENE_EVENT_BYTES];
    bool last_truth, pending, pending_truth, has_fired;
    uint64_t pending_us, last_fire_us, pending_intent, last_intent;
    uint64_t fire_count;
    NtJson *commands;              /* Extension: commands run when it fires. */
} Trigger;

typedef struct Pending {
    bool used;
    int id;
    uint64_t at_us, sequence;
    char *command;
    size_t length;
} Pending;

typedef struct Intent {
    bool used;
    uint64_t id, at_us, message_sequence;
    double value, message_id, action_id;
    char event[SCENE_EVENT_BYTES];
    NtJson *payload;
} Intent;

typedef struct StyleRule {
    bool used, enabled, truth;
    int id, priority;
    NtJson *command;               /* Normalized arguments with op, for snapshots. */
    NtCondition *when;
    NtExpression *guard;
    char op[96], element[SCENE_ID_BYTES + 1], role[64];
    int selected, checked, focused, hovered, pressed; /* -1 matches either state. */
    NtJson *style;                 /* Field name: literal, or a mapped number. */
} StyleRule;

typedef struct Memory { void *data; size_t size; int refs; void (*release)(void *data); } Memory;
/* A shared object with a reference per model holding it: resource objects
 * and callback instances. */
typedef struct Shared {
    void *data;
    int refs;
    void (*destroy)(void *data);
    void (*release)(void *user, void *data);
    void *user;
} Shared;
typedef struct Instances { Shared **items; size_t count; } Instances;

typedef struct Resource {
    char *id, *op;
    NtJson *args;                  /* Normalized arguments. */
    Shared *object;
    uint64_t order;
    Instances instances;           /* Callback instances and kept memory the object uses. */
} Resource;

typedef struct Element {
    char *id, *op, *parent, *role, *hook;
    NtJson *args;                  /* Authored fields, merged over updates. */
    char *realized;                /* Resolved fields of the last realization. */
    NtNodeId node;
    uint64_t order;
    bool dynamic, dirty, fresh;    /* fresh: its node must be mounted anew. */
    bool bound_before;             /* Survives a remount, which clears node before the op runs. */
    bool attempted;                /* Trial only: realization was attempted. */
    Memory *memory;
    Instances instances;           /* Callback instances the node uses. */
    char *live_before;             /* Trial only: property values before this transaction touched the node. */
    NtTimeUs authored_us;          /* Scene time of the last command that changed args. */
} Element;

/* What rules say of an element the scene does not have, the last value of
 * each field as one command: values set on it, which it gets when it is
 * made, or, with a parent, the command that makes it once the parent is
 * there. An element can have one of each. */
typedef struct Kept {
    char *id, *parent, *command;
    bool refused;                  /* The element did not take it: the next time it is left out. */
} Kept;

typedef struct Model {
    NtStore *store;
    Kept *kept;
    size_t kept_count;
    ValueMeta *meta;
    uint32_t meta_count;
    Trigger *triggers;
    Pending *pending;
    Intent *intents;
    StyleRule *styles;
    Element **elements;
    size_t element_count, element_capacity;
    Resource *resources;
    size_t resource_count;
    NtTimeUs time;
    uint64_t step, next_intent, next_sequence, next_order;
    bool started;
    bool fresh_tree;               /* reset: realize into a new tree at commit. */
    char focus[SCENE_ID_BYTES + 1]; /* A focus request, handed to the scene at commit. */
} Model;

typedef struct OpEntry { NtSceneOp op; char *name; bool stock; } OpEntry;  /* stock: registered by nt_scene_register_stock. */
typedef struct CallbackEntry { NtSceneCallback callback; char *name; bool stock; } CallbackEntry;
/* Register a callback of the stock vocabulary: help marks it "stock" until
 * an application registers the name again. */
NtResult scene_register_stock_callback(NtScene *scene, const NtSceneCallback *callback);
/* nocturne-weave, nocturne-sway and nocturne-tide (scene_formulas.c). */
NtResult scene_register_formulas(NtScene *scene);

/* Input and time commands wait here until their transaction commits, then
 * run in order: they route through the tree as host input does. */
enum { SCENE_INPUTS = 32, SCENE_INPUT_TEXT = 512 };
typedef struct SceneInput {
    bool time;
    NtEvent event;
    char text[SCENE_INPUT_TEXT];
    size_t text_bytes;
    NtTimeUs now;
    NtMotionPolicy motion;
} SceneInput;
uint32_t scene_key_of(NtByteView name);

struct NtScene {
    SceneInput *inputs;            /* SCENE_INPUTS entries, made on first use. */
    size_t input_count;
    NtAllocator allocator;
    NtSceneOptions options;
    NtTree *tree;
    Model *model;                  /* Committed. */
    Model *trial;                  /* During a transaction. */
    OpEntry *ops;
    size_t op_count, op_capacity;
    CallbackEntry *callbacks;
    size_t callback_count, callback_capacity;
    char error[SCENE_ERROR_BYTES];
    bool deferred, dirty_values, in_trigger;
    int depth;                     /* Nested command depth. */
    NtJsonWriter *scratch;
    NtMotionPolicy motion;
    uint64_t executing_pending;
    bool due_ran, careful;         /* This run of steps met a due command; it tries each on a copy first. */
    char refused[SCENE_ERROR_BYTES]; /* Due commands this run of steps dropped, and why. */
    const char *awaited;           /* An element a command may name although it is not there yet. */
    Model *eval;                   /* The model expressions read while resolving. */
    NtExpressionHost host;
    uint64_t next_change;          /* The earliest time another tick of the same model could do anything: not after
                                      the tick's own time when the next one may, UINT64_MAX when no rule waits. */
    unsigned reads;                /* What the host leaves compiled last read: NT_EXPRESSION_CLOCK, _MOTION. */
    int restore_slot;              /* Trigger slot a snapshot restore places, or -1. */
    char focus[SCENE_ID_BYTES + 1]; /* Element to focus once the tree is next published. */
    int own_registration;          /* Inside nt_scene_register_stock. */
    bool foreign;                  /* An operation or callback from outside the stock set has been used, or the
                                    * application put a part of its own in the tree: what those draw may change
                                    * for reasons the scene cannot see, so every render paints. */
    int own_depth;                 /* Inside the scene's own work on its tree. */
    uint64_t own_from, own_parts;  /* The tree's count of parts when that work began; the parts the scene made. */
    bool resettling;               /* Inside the second sync pass. */
    struct HostName { NtNodeId node; char name[SCENE_ID_BYTES + 1]; } *host_names;
    size_t host_name_count;
    struct ScenePack *packs;       /* Registered component packs (scene_pack.c). */
    size_t pack_count, pack_capacity;
};

struct NtSceneArgs {
    NtScene *scene;
    const NtJson *json;
    uint32_t object;
    const NtSceneField *fields;
    size_t field_count;
    void **texts;                  /* Decoded text owned for the call. */
    size_t text_count, text_capacity;
    bool text_refused;             /* A text was read as empty for want of memory: the op is refused. */
};

struct NtSceneContext {
    NtScene *scene;
    Model *model;
    const char *at;                /* Error path prefix. */
    Element *element;
    NtNodeId parent;
    const NtSceneArgs *args;
    bool failed;
    Instances *instances;          /* Realization: instances made so far. */
    Shared *provided;              /* Resource ops: the object handed over. */
    bool resource;
};

/* scene.c */
void scene_instances_drop(NtScene *scene, Instances *list);
NtResult scene_fail(NtScene *scene, const char *at, const char *message);
/* Add a message to a list of them, kept to SCENE_ERROR_BYTES. */
void scene_note(char list[SCENE_ERROR_BYTES], const char *message);
NtResult scene_run(NtScene *scene, Model *model, const NtJson *json, uint32_t token, const char *at, bool nested);
NtResult scene_run_text(NtScene *scene, Model *model, NtByteView text, const char *at);
Element *scene_element(const Model *model, const char *id);
/* Whether a rule showed this part inside a page that is hidden. */
bool scene_awaits(const Model *model, const char *id);
NtResult scene_model_clone(NtScene *scene, const Model *source, Model **out);
void scene_model_destroy(NtScene *scene, Model *model);
Model *scene_model_new(NtScene *scene);
NtResult scene_element_remove(NtScene *scene, Model *model, const char *id);
NtResult scene_bind_write(NtScene *scene, Model *model, uint32_t slot);
const NtExpressionHost *scene_host(NtScene *scene);
/* nt_expression_compile with the scene's leaves, marking what they read. */
NtResult scene_expression_compile(NtScene *scene, const NtStore *store, NtExpressionLanguage language, const NtJson *json,
                                  uint32_t token, NtExpression **out);
/* Help for a field whose table gives none (scene_help_text.c): by "op:path"
 * (list items have no index in path), else by "parent.name". NULL when the
 * table has none. */
enum { SCENE_HELP_PATH = 256 };
const char *scene_help_text(const char *op, const char *path, const char *parent, const char *name);
bool scene_text_valid_id(const char *id);
bool scene_event_path(const char *path);
bool scene_value_in_use(NtScene *scene, const Model *model, uint32_t slot);
NtResult scene_probe(NtScene *scene, Model *model, const NtJson *json, uint32_t token, const char *at);
NtResult scene_resource_remove(NtScene *scene, Model *model, const char *id, const char *at);
void scene_model_reset(NtScene *scene, Model *model);
NtResult scene_validate_binding(NtScene *scene, Model *model, const char *element, const char *field, uint32_t slot,
                                const char *at);

/* scene_values.c */
NtResult scene_values_tick(NtScene *scene, Model *model);
NtResult scene_evaluate_values(NtScene *scene, Model *model);
NtResult scene_run_scheduled(NtScene *scene, Model *model);
NtResult scene_register_values(NtScene *scene);
void scene_trigger_clear(Trigger *t);
NtResult scene_trigger_clone(const Trigger *source, Trigger *out);
NtResult scene_intent_raise(NtScene *scene, Model *model, const char *event, double value, const NtJson *payload,
                            uint32_t token);
NtResult scene_intent_emit(NtScene *s, Model *m, const char *event, double value, const NtJson *payload, uint32_t token);
void scene_write_triggers(NtScene *scene, const Model *model, NtJsonWriter *w);
NtResult scene_trigger_restore(NtScene *scene, Model *model, const NtJson *json, uint32_t record);
void scene_trigger_snapshot(const Trigger *t, NtJsonWriter *w);

NtResult scene_styles_tick(NtScene *scene, Model *model);
void scene_style_clear(StyleRule *rule);
NtResult scene_style_clone(const StyleRule *source, StyleRule *out);
void scene_write_styles(NtScene *scene, const Model *model, NtJsonWriter *w, bool snapshot);
bool scene_styles_any(const NtScene *scene, const Model *model);
NtResult scene_check_field(NtScene *scene, Model *model, const char *op, const char *field, const NtJson *json,
                           uint32_t token, const char *at, bool *numeric);

/* scene_stock.c */
NtResult scene_register_components(NtScene *scene);

/* scene_pack.c: component packs (docs/PACKS.md), vocabulary beside the model. */
typedef struct ScenePack { char *name; NtJson *json; } ScenePack;
NtResult scene_register_place(NtScene *scene);
void scene_packs_free(NtScene *scene);
/* The "packs" member of help, when any pack is registered. */
void scene_write_packs(const NtScene *scene, NtJsonWriter *w);

/* Editors a scene creates keep this many undo records. The journal's table is one pointer per record (2 KiB
 * on a 64-bit host) allocated when the editor is made; each record holds only the bytes that edit removed and
 * inserted, so a long session costs what was typed, not 256 copies of the document. */
#define NT_SCENE_UNDO_RECORDS 256

/* The undo journal is not part of a scene's saved state, and a document the host replaces (a draft, a loaded
 * state) is a new document: setting the limit to zero discards the records and setting it again restarts them. */
static inline NtResult nt_scene_forget_undo(NtEditor *editor)
{
    const NtResult r = nt_editor_set_undo_limit(editor, 0);
    return r ? r : nt_editor_set_undo_limit(editor, NT_SCENE_UNDO_RECORDS);
}

#endif
