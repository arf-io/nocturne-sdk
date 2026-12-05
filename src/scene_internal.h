#ifndef NOCTURNE_SCENE_INTERNAL_H
#define NOCTURNE_SCENE_INTERNAL_H

#include <nocturne/controls.h>
#include <nocturne/event_rules.h>
#include <nocturne/scene.h>

#include "heap_internal.h"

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
    uint32_t fire_count;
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

typedef struct Model {
    NtStore *store;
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

typedef struct OpEntry { NtSceneOp op; char *name; } OpEntry;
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
    Model *eval;                   /* The model expressions read while resolving. */
    NtExpressionHost host;
    int restore_slot;              /* Trigger slot a snapshot restore places, or -1. */
    char focus[SCENE_ID_BYTES + 1]; /* Element to focus once the tree is next published. */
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
NtResult scene_run(NtScene *scene, Model *model, const NtJson *json, uint32_t token, const char *at, bool nested);
NtResult scene_run_text(NtScene *scene, Model *model, NtByteView text, const char *at);
Element *scene_element(const Model *model, const char *id);
NtResult scene_model_clone(NtScene *scene, const Model *source, Model **out);
void scene_model_destroy(NtScene *scene, Model *model);
Model *scene_model_new(NtScene *scene);
NtResult scene_element_remove(NtScene *scene, Model *model, const char *id);
NtResult scene_bind_write(NtScene *scene, Model *model, uint32_t slot);
const NtExpressionHost *scene_host(NtScene *scene);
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

#endif
