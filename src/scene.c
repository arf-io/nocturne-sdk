#include "scene_fields.h"

#include <nocturne/animation.h>

#include <stdio.h>
#include <stdlib.h>
#include "nt_math.h"
#include "component_internal.h"
#include "text_effect_internal.h"

enum { STOCK_STEPS = 120, STOCK_VALUES = 64, STOCK_TRIGGERS = 32, STOCK_SCHEDULES = 32, STOCK_INTENTS = 64,
       STOCK_ELEMENTS = 4096, STOCK_ITEMS = 4096 };

static const NtSceneField common_fields[] = {
    {.name = "id", .type = NT_SCENE_STRING, .flags = NT_SCENE_REQUIRED, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL,
     .help = "Element identity: 1 to 63 of A-Z a-z 0-9 _ - . . Later commands with the same id update it.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    {.name = "parent", .type = NT_SCENE_ELEMENT, .flags = 0, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL,
     .help = "The element to mount inside. Absent mounts at the tree root, which holds one element.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    {.name = "role", .type = NT_SCENE_STRING, .flags = NT_SCENE_BOUNDED, .minimum = 0, .maximum = 63, .choices = NULL, .fallback = NULL, .help = "A free name style rules and hosts can select by.",
     .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    {.name = "enabled", .type = NT_SCENE_BOOLEAN, .flags = 0, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = "true", .help = "Mount option: the node takes part in input.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    {.name = "focusable", .type = NT_SCENE_BOOLEAN, .flags = 0, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "Mount option. Absent selects the op's own default.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    {.name = "hitTestable", .type = NT_SCENE_BOOLEAN, .flags = 0, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "Mount option. Absent selects the op's own default.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    {.name = "paintHook", .type = NT_SCENE_CALLBACK, .flags = NT_SCENE_NULLABLE, .minimum = 0, .maximum = 0, .choices = "paint-hook", .fallback = NULL,
     .help = "A registered paint hook installed on the element's node.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    {.name = "material", .type = NT_SCENE_RESOURCE, .flags = NT_SCENE_NULLABLE, .minimum = 0, .maximum = 0, .choices = "material", .fallback = NULL,
     .help = "A material resource coloring the node (its paint hook); not with paintHook.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
};
enum { COMMON_COUNT = sizeof common_fields / sizeof *common_fields };
static const NtSceneField resource_fields[] = {
    {.name = "id", .type = NT_SCENE_STRING, .flags = NT_SCENE_REQUIRED, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL,
     .help = "Resource identity: 1 to 63 of A-Z a-z 0-9 _ - . . The same id again replaces the object.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
};
enum { RESOURCE_COUNT = 1, STOCK_RESOURCES = 256 };

/* ---- errors and small helpers ---- */

NtResult scene_fail(NtScene *scene, const char *at, const char *message)
{
    if (!scene->error[0]) snprintf(scene->error, sizeof scene->error, "%s: %s", at && at[0] ? at : "$", message);
    return NT_RESULT_INVALID_ARGUMENT;
}

void scene_note(char list[SCENE_ERROR_BYTES], const char *message)
{
    const size_t used = strlen(list);
    if (message[0]) snprintf(list + used, SCENE_ERROR_BYTES - used, "%s%s", used ? "; " : "", message);
}

const char *nt_scene_error(const NtScene *scene) { return scene ? scene->error : ""; }

bool scene_text_valid_id(const char *id)
{
    const size_t n = strlen(id);
    if (!n || n >= SCENE_ID_BYTES) return false;
    for (size_t i = 0; i < n; i++) {
        const char c = id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
            return false;
    }
    return strcmp(id, ".") && strcmp(id, "..");
}

bool scene_event_path(const char *path)
{
    if (!path || path[0] != '/' || !path[1]) return false;
    size_t start = 1;
    for (size_t i = 1;; i++) {
        const char ch = path[i];
        if (!ch || ch == '/') {
            if (i == start || (i - start == 1 && path[start] == '.') ||
                (i - start == 2 && path[start] == '.' && path[start + 1] == '.')) return false;
            if (!ch) return true;
            start = i + 1;
        } else if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' ||
                     ch == '-' || ch == '.')) return false;
    }
}

static char *dup(NtScene *s, const char *text) { return text ? nt_heap_strndup(&s->allocator, text, strlen(text)) : NULL; }

static NtResult parse(NtScene *s, NtByteView text, NtJson **out)
{
    return nt_json_parse(nt_allocator_arg(&s->allocator), text, &s->options.json, out, NULL);
}

static NtResult reparse(NtScene *s, const NtJson *json, uint32_t token, NtJson **out)
{
    return parse(s, nt_json_span(json, token), out);
}

static bool node_alive(NtScene *s, NtNodeId node)
{
    size_t count;
    return node.tree && nt_tree_property_count(s->tree, node, &count) == NT_RESULT_OK;
}

static bool same_node(NtNodeId a, NtNodeId b) { return a.tree == b.tree && a.slot == b.slot && a.generation == b.generation; }

/* ---- shared objects ---- */

static Shared *shared_new(NtScene *s, void *data, void (*destroy)(void *), void (*release)(void *, void *), void *user)
{
    Shared *o = (Shared *)nt_heap_zalloc(&s->allocator, sizeof *o);
    if (o) *o = (Shared){data, 1, destroy, release, user};
    return o;
}

static void shared_drop(NtScene *s, Shared *o)
{
    if (!o || --o->refs) return;
    if (o->destroy) o->destroy(o->data);
    if (o->release) o->release(o->user, o->data);
    nt_heap_free(&s->allocator, o);
}

void scene_instances_drop(NtScene *s, Instances *list)
{
    for (size_t i = 0; i < list->count; i++) shared_drop(s, list->items[i]);
    nt_heap_free(&s->allocator, list->items);
    *list = (Instances){NULL, 0};
}

static NtResult instances_share(NtScene *s, const Instances *from, Instances *to)
{
    *to = (Instances){NULL, 0};
    if (!from->count) return NT_RESULT_OK;
    to->items = (Shared **)nt_heap_alloc(&s->allocator, from->count * sizeof *to->items);
    if (!to->items) return NT_RESULT_ALLOCATION_FAILED;
    for (size_t i = 0; i < from->count; i++) (to->items[i] = from->items[i])->refs++;
    to->count = from->count;
    return NT_RESULT_OK;
}

static void resource_clear(NtScene *s, Resource *r)
{
    nt_heap_free(&s->allocator, r->id);
    nt_heap_free(&s->allocator, r->op);
    nt_json_destroy(r->args);
    shared_drop(s, r->object);
    scene_instances_drop(s, &r->instances);
    memset(r, 0, sizeof *r);
}

/* ---- model ---- */

Model *scene_model_new(NtScene *s)
{
    Model *m = (Model *)nt_heap_zalloc(&s->allocator, sizeof *m);
    if (!m) return NULL;
    m->triggers = (Trigger *)nt_heap_zalloc(&s->allocator, s->options.triggers * sizeof *m->triggers);
    m->pending = (Pending *)nt_heap_zalloc(&s->allocator, s->options.schedules * sizeof *m->pending);
    m->intents = (Intent *)nt_heap_zalloc(&s->allocator, s->options.intents * sizeof *m->intents);
    m->styles = (StyleRule *)nt_heap_zalloc(&s->allocator, s->options.style_rules * sizeof *m->styles);
    if (!m->triggers || !m->pending || !m->intents || !m->styles || nt_store_create(nt_allocator_arg(&s->allocator), &m->store)) {
        scene_model_destroy(s, m);
        return NULL;
    }
    m->next_intent = 1;
    return m;
}

static void element_destroy(NtScene *s, Element *e)
{
    if (!e) return;
    nt_heap_free(&s->allocator, e->id);
    nt_heap_free(&s->allocator, e->op);
    nt_heap_free(&s->allocator, e->parent);
    nt_heap_free(&s->allocator, e->role);
    nt_heap_free(&s->allocator, e->hook);
    nt_heap_free(&s->allocator, e->realized);
    nt_heap_free(&s->allocator, e->live_before);
    nt_json_destroy(e->args);
    scene_instances_drop(s, &e->instances);
    if (e->memory && --e->memory->refs == 0) {
        if (e->memory->release) e->memory->release(e->memory->data);
        nt_heap_free(&s->allocator, e->memory->data);
        nt_heap_free(&s->allocator, e->memory);
    }
    nt_heap_free(&s->allocator, e);
}

static void kept_clear(NtScene *s, Kept *k)
{
    nt_heap_free(&s->allocator, k->id);
    nt_heap_free(&s->allocator, k->parent);
    nt_heap_free(&s->allocator, k->command);
    *k = (Kept){NULL, NULL, NULL, false};
}

/* What is kept for an element: the values set on it or, shown, the command
 * that makes it. */
static Kept *kept_find(const Model *m, const char *id, bool shown)
{
    for (size_t i = 0; i < m->kept_count; i++) if (!m->kept[i].parent == !shown && !strcmp(m->kept[i].id, id)) return &m->kept[i];
    return NULL;
}

bool scene_awaits(const Model *m, const char *id) { return kept_find(m, id, true) != NULL; }

/* Put a record in the place of the one it follows, or at the end. Takes the
 * command, which it frees when it fails. */
static NtResult kept_put(NtScene *s, Model *m, const char *id, const char *parent, char *command)
{
    Kept next = {dup(s, id), dup(s, parent), command, false}, *at = kept_find(m, id, parent != NULL);
    if (next.id && next.command && (!parent || next.parent)) {
        if (at) kept_clear(s, at);
        else {
            Kept *grown = (Kept *)nt_heap_resize(&s->allocator, m->kept, (m->kept_count + 1) * sizeof *grown);
            if (grown) {
                m->kept = grown;
                at = &m->kept[m->kept_count++];
            }
        }
        if (at) {
            *at = next;
            return NT_RESULT_OK;
        }
    }
    kept_clear(s, &next);
    return NT_RESULT_ALLOCATION_FAILED;
}

/* Take a record out of the model; the caller clears it. */
static Kept kept_take(Model *m, Kept *k)
{
    const Kept taken = *k;
    const size_t at = (size_t)(k - m->kept);
    memmove(k, k + 1, (m->kept_count - at - 1) * sizeof *k);
    m->kept_count--;
    return taken;
}

/* A rule hides a part that waits for its page: it waits no longer, and
 * neither do the parts inside it. */
static void kept_hide(NtScene *s, Model *m, const char *id)
{
    Kept *k = kept_find(m, id, true);
    if (!k) return;
    Kept gone = kept_take(m, k);
    for (size_t i = 0; i < m->kept_count;) {
        if (!m->kept[i].parent || strcmp(m->kept[i].parent, gone.id)) { i++; continue; }
        kept_hide(s, m, m->kept[i].id);
        i = 0;
    }
    kept_clear(s, &gone);
}

void scene_model_destroy(NtScene *s, Model *m)
{
    if (!m) return;
    nt_store_destroy(m->store);
    for (uint32_t i = 0; i < m->meta_count; i++) {
        nt_heap_free(&s->allocator, m->meta[i].bind_element);
        nt_heap_free(&s->allocator, m->meta[i].bind_field);
    }
    nt_heap_free(&s->allocator, m->meta);
    if (m->triggers) for (uint32_t i = 0; i < s->options.triggers; i++) scene_trigger_clear(&m->triggers[i]);
    if (m->pending) for (uint32_t i = 0; i < s->options.schedules; i++) nt_heap_free(&s->allocator, m->pending[i].command);
    if (m->intents) for (uint32_t i = 0; i < s->options.intents; i++) nt_json_destroy(m->intents[i].payload);
    if (m->styles) for (uint32_t i = 0; i < s->options.style_rules; i++) scene_style_clear(&m->styles[i]);
    for (size_t i = 0; i < m->kept_count; i++) kept_clear(s, &m->kept[i]);
    nt_heap_free(&s->allocator, m->kept);
    nt_heap_free(&s->allocator, m->styles);
    nt_heap_free(&s->allocator, m->triggers);
    nt_heap_free(&s->allocator, m->pending);
    nt_heap_free(&s->allocator, m->intents);
    for (size_t i = 0; i < m->element_count; i++) element_destroy(s, m->elements[i]);
    nt_heap_free(&s->allocator, m->elements);
    for (size_t i = 0; i < m->resource_count; i++) resource_clear(s, &m->resources[i]);
    nt_heap_free(&s->allocator, m->resources);
    nt_heap_free(&s->allocator, m);
}

void scene_model_reset(NtScene *s, Model *m)
{
    Model *fresh = scene_model_new(s);
    if (!fresh) return;
    const Model old = *m;
    *m = *fresh;
    *fresh = old;
    scene_model_destroy(s, fresh);
    m->fresh_tree = true;
}

static NtResult element_clone(NtScene *s, const Element *e, Element **out)
{
    Element *c = (Element *)nt_heap_zalloc(&s->allocator, sizeof *c);
    if (!c) return NT_RESULT_ALLOCATION_FAILED;
    *c = *e;
    c->id = dup(s, e->id);
    c->op = dup(s, e->op);
    c->parent = dup(s, e->parent);
    c->role = dup(s, e->role);
    c->hook = dup(s, e->hook);
    c->realized = dup(s, e->realized);
    c->args = NULL;
    c->live_before = NULL;
    c->attempted = false;
    if (c->memory) c->memory->refs++;
    if (instances_share(s, &e->instances, &c->instances)) c->instances = (Instances){NULL, 0};
    if ((e->instances.count && !c->instances.count) || !c->id || !c->op || (e->parent && !c->parent) || (e->role && !c->role) || (e->hook && !c->hook) ||
        (e->realized && !c->realized) || reparse(s, e->args, 0, &c->args)) {
        element_destroy(s, c);
        return NT_RESULT_ALLOCATION_FAILED;
    }
    *out = c;
    return NT_RESULT_OK;
}

NtResult scene_model_clone(NtScene *s, const Model *src, Model **out)
{
    Model *m = (Model *)nt_heap_zalloc(&s->allocator, sizeof *m);
    if (!m) return NT_RESULT_ALLOCATION_FAILED;
    *m = *src;
    m->store = NULL;
    m->kept = NULL;
    m->kept_count = 0;
    m->meta = NULL;
    m->meta_count = 0;
    m->triggers = (Trigger *)nt_heap_zalloc(&s->allocator, s->options.triggers * sizeof *m->triggers);
    m->pending = (Pending *)nt_heap_zalloc(&s->allocator, s->options.schedules * sizeof *m->pending);
    m->intents = (Intent *)nt_heap_zalloc(&s->allocator, s->options.intents * sizeof *m->intents);
    m->styles = (StyleRule *)nt_heap_zalloc(&s->allocator, s->options.style_rules * sizeof *m->styles);
    m->elements = NULL;
    m->element_count = m->element_capacity = 0;
    m->resources = NULL;
    m->resource_count = 0;
    NtResult r = !m->triggers || !m->pending || !m->intents || !m->styles ? NT_RESULT_ALLOCATION_FAILED :
                 nt_store_clone(src->store, &m->store);
    for (uint32_t i = 0; i < s->options.style_rules && !r; i++)
        if (src->styles[i].used) r = scene_style_clone(&src->styles[i], &m->styles[i]);
    if (!r && src->meta_count) {
        m->meta = (ValueMeta *)nt_heap_zalloc(&s->allocator, src->meta_count * sizeof *m->meta);
        if (!m->meta) r = NT_RESULT_ALLOCATION_FAILED;
        else {
            m->meta_count = src->meta_count;
            for (uint32_t i = 0; i < src->meta_count && !r; i++) {
                m->meta[i].readonly = src->meta[i].readonly;
                m->meta[i].bind_element = dup(s, src->meta[i].bind_element);
                m->meta[i].bind_field = dup(s, src->meta[i].bind_field);
                if ((src->meta[i].bind_element && !m->meta[i].bind_element) || (src->meta[i].bind_field && !m->meta[i].bind_field))
                    r = NT_RESULT_ALLOCATION_FAILED;
            }
        }
    }
    for (uint32_t i = 0; i < s->options.triggers && !r; i++)
        if (src->triggers[i].used) r = scene_trigger_clone(&src->triggers[i], &m->triggers[i]);
    for (uint32_t i = 0; i < s->options.schedules && !r; i++)
        if (src->pending[i].used) {
            m->pending[i] = src->pending[i];
            m->pending[i].command = nt_heap_strndup(&s->allocator, src->pending[i].command, src->pending[i].length);
            if (!m->pending[i].command) { m->pending[i].used = false; r = NT_RESULT_ALLOCATION_FAILED; }
        }
    for (uint32_t i = 0; i < s->options.intents && !r; i++)
        if (src->intents[i].used) {
            m->intents[i] = src->intents[i];
            m->intents[i].payload = NULL;
            if (src->intents[i].payload) r = reparse(s, src->intents[i].payload, 0, &m->intents[i].payload);
        }
    if (!r && src->element_count) {
        m->elements = (Element **)nt_heap_zalloc(&s->allocator, src->element_count * sizeof *m->elements);
        if (!m->elements) r = NT_RESULT_ALLOCATION_FAILED;
        else m->element_capacity = src->element_count;
        for (size_t i = 0; i < src->element_count && !r; i++) {
            r = element_clone(s, src->elements[i], &m->elements[i]);
            if (!r) m->element_count = i + 1;
        }
    }
    if (!r && src->resource_count) {
        m->resources = (Resource *)nt_heap_zalloc(&s->allocator, s->options.resources * sizeof *m->resources);
        if (!m->resources) r = NT_RESULT_ALLOCATION_FAILED;
        for (size_t i = 0; i < src->resource_count && !r; i++) {
            const Resource *from = &src->resources[i];
            Resource *to = &m->resources[i];
            to->id = dup(s, from->id);
            to->op = dup(s, from->op);
            to->order = from->order;
            if (!to->id || !to->op || reparse(s, from->args, 0, &to->args)) r = NT_RESULT_ALLOCATION_FAILED;
            (to->object = from->object)->refs++;
            if (instances_share(s, &from->instances, &to->instances)) r = NT_RESULT_ALLOCATION_FAILED;
            m->resource_count = i + 1;
        }
    }
    for (size_t i = 0; i < src->kept_count && !r; i++) {
        const Kept *k = &src->kept[i];
        if (!(r = kept_put(s, m, k->id, k->parent, dup(s, k->command)))) m->kept[i].refused = k->refused;
    }
    if (r) { scene_model_destroy(s, m); return r; }
    *out = m;
    return NT_RESULT_OK;
}

static Resource *find_resource(const Model *m, const char *id)
{
    for (size_t i = 0; id && i < m->resource_count; i++) if (!strcmp(m->resources[i].id, id)) return &m->resources[i];
    return NULL;
}

Element *scene_element(const Model *m, const char *id)
{
    if (!id) return NULL;
    for (size_t i = 0; i < m->element_count; i++) if (!strcmp(m->elements[i]->id, id)) return m->elements[i];
    return NULL;
}

/* Remove an element and its descendants from a model. */
NtResult scene_element_remove(NtScene *s, Model *m, const char *id)
{
    Element *e = scene_element(m, id);
    if (!e) return NT_RESULT_INVALID_ARGUMENT;
    char *name = dup(s, id);
    if (!name) return NT_RESULT_ALLOCATION_FAILED;
    for (size_t i = 0; i < m->element_count;) {
        if (m->elements[i]->parent && !strcmp(m->elements[i]->parent, name)) {
            const NtResult r = scene_element_remove(s, m, m->elements[i]->id);
            if (r) { nt_heap_free(&s->allocator, name); return r; }
            i = 0;
            continue;
        }
        i++;
    }
    for (size_t i = 0; i < m->element_count; i++)
        if (!strcmp(m->elements[i]->id, name)) {
            element_destroy(s, m->elements[i]);
            memmove(&m->elements[i], &m->elements[i + 1], (m->element_count - i - 1) * sizeof *m->elements);
            m->element_count--;
            break;
        }
    for (uint32_t i = 0; i < m->meta_count; i++)
        if (m->meta[i].bind_element && !strcmp(m->meta[i].bind_element, name)) {
            nt_heap_free(&s->allocator, m->meta[i].bind_element);
            nt_heap_free(&s->allocator, m->meta[i].bind_field);
            m->meta[i].bind_element = m->meta[i].bind_field = NULL;
        }
    nt_heap_free(&s->allocator, name);
    return NT_RESULT_OK;
}

/* ---- registry ---- */

static OpEntry *find_op(const NtScene *s, const char *name)
{
    for (size_t i = 0; i < s->op_count; i++) if (!strcmp(s->ops[i].name, name)) return &s->ops[i];
    return NULL;
}

const NtSceneOp *nt_scene_find_op(const NtScene *scene, const char *name)
{
    const OpEntry *e = scene && name ? find_op(scene, name) : NULL;
    return e ? &e->op : NULL;
}

static bool table_valid(const NtSceneField *fields, size_t count, int depth)
{
    if ((count && !fields) || depth > 8) return false;
    for (size_t i = 0; i < count; i++) {
        const NtSceneField *f = &fields[i];
        if (!f->name || !f->name[0] || f->type > NT_SCENE_RESOURCE) return false;
        if (f->type == NT_SCENE_MAP && (f->field_count != 1 || !table_valid(f->fields, 1, depth + 1))) return false;
        if (f->type == NT_SCENE_TUPLE && (!f->field_count || !table_valid(f->fields, f->field_count, depth + 1))) return false;
        for (size_t k = 0; k < i; k++) if (!strcmp(fields[k].name, f->name)) return false;
        if ((f->type == NT_SCENE_CHOICE || f->type == NT_SCENE_CALLBACK || f->type == NT_SCENE_RESOURCE) && (!f->choices || !f->choices[0]))
            return false;
        if (f->type == NT_SCENE_OBJECT && !table_valid(f->fields, f->field_count, depth + 1)) return false;
        if ((f->flags & NT_SCENE_BOUNDED) && !(f->minimum <= f->maximum)) return false;
        if (f->max_items && f->min_items > f->max_items) return false;
    }
    return true;
}

NtResult nt_scene_register(NtScene *scene, const NtSceneOp *op)
{
    if (!scene || !op || !op->name || !op->name[0] || !op->apply || op->kind > NT_SCENE_OP_RESOURCE ||
        !table_valid(op->fields, op->field_count, 0)) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < op->field_count; i++) {
        if (!strcmp(op->fields[i].name, "op")) return NT_RESULT_INVALID_ARGUMENT;
        if (op->kind == NT_SCENE_OP_ELEMENT)
            for (size_t k = 0; k < COMMON_COUNT; k++)
                if (!strcmp(op->fields[i].name, common_fields[k].name)) return NT_RESULT_INVALID_ARGUMENT;
        if (op->kind == NT_SCENE_OP_RESOURCE && !strcmp(op->fields[i].name, "id")) return NT_RESULT_INVALID_ARGUMENT;
    }
    OpEntry *existing = find_op(scene, op->name);
    if (existing) {
        existing->op = *op;
        existing->op.name = existing->name;
        return NT_RESULT_OK;
    }
    if (scene->op_count == scene->op_capacity) {
        const size_t next = scene->op_capacity ? scene->op_capacity * 2 : 32;
        OpEntry *grown = (OpEntry *)nt_heap_resize(&scene->allocator, scene->ops, next * sizeof *grown);
        if (!grown) return NT_RESULT_ALLOCATION_FAILED;
        scene->ops = grown;
        scene->op_capacity = next;
    }
    OpEntry *e = &scene->ops[scene->op_count];
    e->name = dup(scene, op->name);
    if (!e->name) return NT_RESULT_ALLOCATION_FAILED;
    e->op = *op;
    e->op.name = e->name;
    e->stock = scene->own_registration > 0;
    scene->op_count++;
    return NT_RESULT_OK;
}

static bool find_op_resource_in_use(const NtScene *s, const char *op)
{
    for (size_t i = 0; i < s->model->resource_count; i++) if (!strcmp(s->model->resources[i].op, op)) return true;
    return false;
}

NtResult nt_scene_unregister(NtScene *scene, const char *name)
{
    if (!scene || !name) return NT_RESULT_INVALID_ARGUMENT;
    OpEntry *e = find_op(scene, name);
    if (!e) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < scene->model->element_count; i++)
        if (!strcmp(scene->model->elements[i]->op, name)) return NT_RESULT_WRONG_PHASE;
    if (find_op_resource_in_use(scene, name)) return NT_RESULT_WRONG_PHASE;
    nt_heap_free(&scene->allocator, e->name);
    const size_t index = (size_t)(e - scene->ops);
    memmove(e, e + 1, (scene->op_count - index - 1) * sizeof *e);
    scene->op_count--;
    return NT_RESULT_OK;
}

static CallbackEntry *find_callback(const NtScene *s, const char *name)
{
    for (size_t i = 0; i < s->callback_count; i++) if (!strcmp(s->callbacks[i].name, name)) return &s->callbacks[i];
    return NULL;
}

const NtSceneCallback *nt_scene_find_callback(const NtScene *scene, const char *name)
{
    const CallbackEntry *e = scene && name ? find_callback(scene, name) : NULL;
    return e ? &e->callback : NULL;
}

/* A callback an element is about to use. One outside the stock set may draw from what the scene cannot see, so from
 * then on every render paints, as every render did before a scene kept its unchanged frame. */
static const NtSceneCallback *use_callback(NtScene *s, const char *name)
{
    const CallbackEntry *e = find_callback(s, name);
    if (e && !e->stock) s->foreign = true;
    return e ? &e->callback : NULL;
}

/* The same for an operation about to run: the stock set's own is known to invalidate what it changes. */
static void use_op(NtScene *s, const OpEntry *op)
{
    if (!op->stock) s->foreign = true;
}

/* Around the scene's own work on its tree: the nodes mounted and paint hooks set inside are the scene's. Any other
 * (an application working on nt_scene_tree itself) shows as a difference at the next render. */
static void own_begin(NtScene *s)
{
    if (!s->own_depth++) s->own_from = s->tree->parts;
}

static void own_end(NtScene *s)
{
    if (!--s->own_depth) s->own_parts += s->tree->parts - s->own_from;
}

/* A callback field: a name, or {"callback": name, "params": JSON}. */
static bool callback_name(const NtJson *j, uint32_t token, char *name, size_t size, uint32_t *params)
{
    const NtJsonToken *t = nt_json_token(j, token);
    if (params) *params = NT_JSON_NONE;
    if (t && t->type == NT_JSON_OBJECT) {
        const uint32_t at = nt_json_field(j, token, "callback"), p = nt_json_field(j, token, "params");
        if (at == NT_JSON_NONE || t->count != 1u + (p != NT_JSON_NONE)) return false;
        if (params) *params = p;
        token = at;
    }
    return nt_json_string(j, token, name, size, NULL) == NT_RESULT_OK;
}

static const char *callback_kind_name(NtSceneCallbackKind kind, const char *signature)
{
    return kind == NT_SCENE_CALLBACK_PAINT_HOOK ? "paint-hook" : kind == NT_SCENE_CALLBACK_DIGITS_INK ? "digits-ink" :
           signature;
}

NtResult nt_scene_register_callback(NtScene *scene, const NtSceneCallback *callback)
{
    if (!scene || !callback || !callback->name || !callback->name[0] || callback->kind > NT_SCENE_CALLBACK_FUNCTION ||
        (callback->kind == NT_SCENE_CALLBACK_DIGITS_INK && !callback->ink.color) ||
        (callback->kind == NT_SCENE_CALLBACK_FUNCTION && (!callback->function || !callback->signature || !callback->signature[0])))
        return NT_RESULT_INVALID_ARGUMENT;
    CallbackEntry *e = find_callback(scene, callback->name);
    if (!e) {
        if (scene->callback_count == scene->callback_capacity) {
            const size_t next = scene->callback_capacity ? scene->callback_capacity * 2 : 16;
            CallbackEntry *grown = (CallbackEntry *)nt_heap_resize(&scene->allocator, scene->callbacks, next * sizeof *grown);
            if (!grown) return NT_RESULT_ALLOCATION_FAILED;
            scene->callbacks = grown;
            scene->callback_capacity = next;
        }
        e = &scene->callbacks[scene->callback_count];
        e->name = dup(scene, callback->name);
        if (!e->name) return NT_RESULT_ALLOCATION_FAILED;
        scene->callback_count++;
    }
    e->callback = *callback;
    e->callback.name = e->name;
    e->stock = false;
    return NT_RESULT_OK;
}

NtResult scene_register_stock_callback(NtScene *scene, const NtSceneCallback *callback)
{
    const NtResult r = nt_scene_register_callback(scene, callback);
    if (!r) find_callback(scene, callback->name)->stock = true;
    return r;
}

NtResult nt_scene_unregister_callback(NtScene *scene, const char *name)
{
    if (!scene || !name) return NT_RESULT_INVALID_ARGUMENT;
    CallbackEntry *e = find_callback(scene, name);
    if (!e) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < scene->model->element_count; i++)
        if (scene->model->elements[i]->hook && !strcmp(scene->model->elements[i]->hook, name)) return NT_RESULT_WRONG_PHASE;
    nt_heap_free(&scene->allocator, e->name);
    const size_t index = (size_t)(e - scene->callbacks);
    memmove(e, e + 1, (scene->callback_count - index - 1) * sizeof *e);
    scene->callback_count--;
    return NT_RESULT_OK;
}

/* ---- values of fields ---- */

static bool choice_index(const char *choices, const NtJson *j, uint32_t token, size_t *out)
{
    char name[96];
    if (nt_json_string(j, token, name, sizeof name, NULL)) return false;
    const size_t n = strlen(name);
    size_t index = 0;
    for (const char *p = choices; *p; index++) {
        const char *q = p;
        while (*q && *q != ' ') q++;
        if ((size_t)(q - p) == n && !memcmp(p, name, n)) { *out = index; return true; }
        p = *q ? q + 1 : q;
    }
    return false;
}

static int hexval(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static bool color_of(const NtJson *j, uint32_t token, NtRgba *out)
{
    const NtJsonToken *t = nt_json_token(j, token);
    if (!t) return false;
    if (t->type == NT_JSON_NUMBER) {
        if (!(t->number >= 0 && t->number <= 0xffffff) || t->number != (double)(uint32_t)t->number) return false;
        const uint32_t v = (uint32_t)t->number;
        *out = (NtRgba){(uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v, 255};
        return true;
    }
    if (t->type == NT_JSON_STRING) {
        char text[16];
        size_t n;
        if (nt_json_string(j, token, text, sizeof text, &n) || (n != 7 && n != 9) || text[0] != '#') return false;
        uint8_t c[4] = {0, 0, 0, 255};
        for (size_t k = 0; k < (n - 1) / 2; k++) {
            const int hi = hexval(text[1 + 2 * k]), lo = hexval(text[2 + 2 * k]);
            if (hi < 0 || lo < 0) return false;
            c[k] = (uint8_t)(hi * 16 + lo);
        }
        *out = (NtRgba){c[0], c[1], c[2], c[3]};
        return true;
    }
    if (t->type != NT_JSON_OBJECT) return false;
    const uint32_t space = nt_json_field(j, token, "space"), channels = nt_json_field(j, token, "channels"),
                   alpha = nt_json_field(j, token, "alpha"), gamut = nt_json_field(j, token, "gamut");
    if (space == NT_JSON_NONE || channels == NT_JSON_NONE || t->count != 2u + (alpha != NT_JSON_NONE) + (gamut != NT_JSON_NONE))
        return false;
    size_t which, policy = 0;
    if (!choice_index("srgb linear-srgb hsl hsv oklab oklch cmyk", j, space, &which)) return false;
    if (gamut != NT_JSON_NONE && !choice_index("clip reduce-chroma reject", j, gamut, &policy)) return false;
    const NtJsonToken *list = nt_json_token(j, channels);
    const uint32_t need = which == NT_COLOR_CMYK ? 4 : 3;
    if (list->type != NT_JSON_ARRAY || list->count != need) return false;
    NtColor color = {.space = (NtColorSpace)which, .channel = {0}, .alpha = 1};
    uint32_t item = channels + 1;
    for (uint32_t k = 0; k < need; k++, item = nt_json_token(j, item)->next) {
        if (nt_json_token(j, item)->type != NT_JSON_NUMBER) return false;
        color.channel[k] = nt_json_token(j, item)->number;
    }
    if (alpha != NT_JSON_NONE) {
        if (nt_json_token(j, alpha)->type != NT_JSON_NUMBER) return false;
        color.alpha = nt_json_token(j, alpha)->number;
    }
    return nt_color_to_rgba(color, (NtGamutPolicy)policy, out) == NT_RESULT_OK;
}

static bool glyph_of(const NtJson *j, uint32_t token, NtGlyph *out)
{
    char text[64];
    size_t n;
    if (nt_json_string(j, token, text, sizeof text, &n)) return false;
    *out = n ? nt_glyph_utf8((NtByteView){text, n}) : (NtGlyph){.utf8 = {0}, .length = 0};
    return !n || out->length;
}

/* ---- validation ---- */

typedef struct Validate {
    NtScene *scene;
    Model *model;
    bool dynamic;   /* The value may be an expression; set when one was found. */
    bool found;
} Validate;

static bool word_in(const char *words, const char *word)
{
    const size_t n = strlen(word);
    for (const char *p = words; p && *p;) {
        const char *q = p;
        while (*q && *q != ' ') q++;
        if ((size_t)(q - p) == n && !memcmp(p, word, n)) return true;
        p = *q ? q + 1 : q;
    }
    return false;
}

static bool is_expression(const NtJson *j, uint32_t token)
{
    const NtJsonToken *t = nt_json_token(j, token);
    return t && t->type == NT_JSON_OBJECT && t->count == 1 && nt_json_field(j, token, "expression") != NT_JSON_NONE;
}

/* A color object whose channels or alpha are expressions, such as
 * {"space":"oklch","channels":[{"expression":{"track":...}},0.12,250]}:
 * an element field's color moves channel by channel, each channel an
 * expression of its own. */
static bool color_moves(const NtJson *j, uint32_t token)
{
    const NtJsonToken *t = nt_json_token(j, token);
    if (!t || t->type != NT_JSON_OBJECT) return false;
    const uint32_t channels = nt_json_field(j, token, "channels"), alpha = nt_json_field(j, token, "alpha");
    if (alpha != NT_JSON_NONE && is_expression(j, alpha)) return true;
    if (channels == NT_JSON_NONE || nt_json_token(j, channels)->type != NT_JSON_ARRAY) return false;
    for (uint32_t at = nt_json_first(j, channels); at != NT_JSON_NONE; at = nt_json_after(j, channels, at))
        if (is_expression(j, at)) return true;
    return false;
}

static NtResult validate_object(Validate *v, const NtSceneField *fields, size_t count, const NtSceneField *extra,
                                size_t extra_count, const NtJson *j, uint32_t token, const char *at, bool skip_op,
                                bool check_required);

static NtResult validate_field(Validate *v, const NtSceneField *f, const NtJson *j, uint32_t token, const char *at);

/* An element field's moving color: the shape of a color object, each
 * channel and the alpha a number or an expression that compiles. */
static NtResult validate_moving_color(Validate *v, const NtJson *j, uint32_t token, const char *at)
{
    NtScene *s = v->scene;
    const uint32_t space = nt_json_field(j, token, "space"), channels = nt_json_field(j, token, "channels"),
                   alpha = nt_json_field(j, token, "alpha"), gamut = nt_json_field(j, token, "gamut");
    size_t which, policy;
    if (space == NT_JSON_NONE || channels == NT_JSON_NONE ||
        nt_json_token(j, token)->count != 2u + (alpha != NT_JSON_NONE) + (gamut != NT_JSON_NONE) ||
        !choice_index("srgb linear-srgb hsl hsv oklab oklch cmyk", j, space, &which) ||
        (gamut != NT_JSON_NONE && !choice_index("clip reduce-chroma reject", j, gamut, &policy)))
        return scene_fail(s, at, "Invalid color");
    const NtJsonToken *list = nt_json_token(j, channels);
    if (list->type != NT_JSON_ARRAY || list->count != (which == NT_COLOR_CMYK ? 4u : 3u)) return scene_fail(s, at, "Invalid color");
    for (uint32_t item = nt_json_first(j, channels); ; item = nt_json_after(j, channels, item)) {
        const uint32_t value = item != NT_JSON_NONE ? item : alpha;
        if (value != NT_JSON_NONE && is_expression(j, value)) {
            NtExpression *e;
            if (scene_expression_compile(s, v->model->store, NT_EXPRESSION_DATA, j,
                                      nt_json_field(j, value, "expression"), &e))
                return scene_fail(s, at, "Invalid expression");
            nt_expression_destroy(e);
        } else if (value != NT_JSON_NONE && nt_json_token(j, value)->type != NT_JSON_NUMBER)
            return scene_fail(s, at, "Invalid color");
        if (item == NT_JSON_NONE) break;
    }
    v->found = true;
    return NT_RESULT_OK;
}

static NtResult validate_scalar(Validate *v, const NtSceneField *f, const NtJson *j, uint32_t token, const char *at)
{
    NtScene *s = v->scene;
    const NtJsonToken *t = nt_json_token(j, token);
    char text[NT_DATA_PATH_BYTES];
    switch (f->type) {
    case NT_SCENE_NUMBER:
    case NT_SCENE_INTEGER:
        if (t->type != NT_JSON_NUMBER) return scene_fail(s, at, "Number required");
        if (f->type == NT_SCENE_INTEGER && (t->number != (double)(int64_t)t->number || !(t->number > -9.2e18 && t->number < 9.2e18)))
            return scene_fail(s, at, "Integer required");
        if ((f->flags & NT_SCENE_BOUNDED) && !(t->number >= f->minimum && t->number <= f->maximum))
            return scene_fail(s, at, "Number out of range");
        return NT_RESULT_OK;
    case NT_SCENE_BOOLEAN:
        return t->type == NT_JSON_TRUE || t->type == NT_JSON_FALSE ? NT_RESULT_OK : scene_fail(s, at, "Boolean required");
    case NT_SCENE_STRING: {
        if (t->type != NT_JSON_STRING) return scene_fail(s, at, "String required");
        const size_t cap = t->end - t->start + 1;
        char *buffer = (char *)nt_heap_alloc(&s->allocator, cap);
        size_t n = 0;
        const NtResult r = buffer ? nt_json_string(j, token, buffer, cap, &n) : NT_RESULT_ALLOCATION_FAILED;
        nt_heap_free(&s->allocator, buffer);
        if (r) return scene_fail(s, at, "Invalid string");
        if ((f->flags & NT_SCENE_BOUNDED) && !((double)n >= f->minimum && (double)n <= f->maximum))
            return scene_fail(s, at, "String length out of range");
        return NT_RESULT_OK;
    }
    case NT_SCENE_CHOICE: {
        size_t index;
        if (t->type != NT_JSON_STRING || !choice_index(f->choices, j, token, &index))
            return scene_fail(s, at, "Unknown choice");
        return NT_RESULT_OK;
    }
    case NT_SCENE_COLOR: {
        NtRgba c;
        if (v->dynamic && color_moves(j, token)) return validate_moving_color(v, j, token, at);
        return color_of(j, token, &c) ? NT_RESULT_OK : scene_fail(s, at, "Invalid color");
    }
    case NT_SCENE_GLYPH: {
        NtGlyph g;
        return t->type == NT_JSON_STRING && glyph_of(j, token, &g) ? NT_RESULT_OK : scene_fail(s, at, "Invalid glyph");
    }
    case NT_SCENE_ELEMENT:
        if (nt_json_string(j, token, text, sizeof text, NULL) ||
            (!scene_element(v->model, text) && !(s->awaited && !strcmp(s->awaited, text)))) return scene_fail(s, at, "Unknown element");
        return NT_RESULT_OK;
    case NT_SCENE_PATH:
        if (nt_json_string(j, token, text, sizeof text, NULL) || text[0] != '/') return scene_fail(s, at, "Absolute value path required");
        return NT_RESULT_OK;
    case NT_SCENE_JSON:
        return NT_RESULT_OK;
    case NT_SCENE_OBJECT:
        return validate_object(v, f->fields, f->field_count, NULL, 0, j, token, at, false, true);
    case NT_SCENE_EXPRESSION: {
        NtExpression *e;
        if (scene_expression_compile(s, v->model->store, NT_EXPRESSION_DATA, j, token, &e)) return scene_fail(s, at, "Invalid expression");
        nt_expression_destroy(e);
        return NT_RESULT_OK;
    }
    case NT_SCENE_CONDITION: {
        NtCondition *c;
        if (nt_condition_compile(nt_allocator_arg(&s->allocator), v->model->store, j, token, &c))
            return scene_fail(s, at, "Invalid condition");
        nt_condition_destroy(c);
        return NT_RESULT_OK;
    }
    case NT_SCENE_COMMAND: {
        const uint32_t op = nt_json_field(j, token, "op");
        if (t->type != NT_JSON_OBJECT || op == NT_JSON_NONE || nt_json_string(j, op, text, sizeof text, NULL) || !find_op(s, text))
            return scene_fail(s, at, "Command object with a registered op required");
        if (find_op(s, text)->op.flags & NT_SCENE_OP_TOP_LEVEL) return scene_fail(s, at, "Operation cannot be nested");
        return NT_RESULT_OK;
    }
    case NT_SCENE_MAP: {
        if (t->type != NT_JSON_OBJECT) return scene_fail(s, at, "Object required");
        const size_t max = f->max_items ? f->max_items : STOCK_ITEMS;
        if (t->count < f->min_items || t->count > max) return scene_fail(s, at, "Member count out of range");
        for (uint32_t key = token + 1; key < t->next; key = nt_json_token(j, key + 1)->next) {
            char name[96], where[SCENE_ERROR_BYTES];
            if (nt_json_string(j, key, name, sizeof name, NULL)) return scene_fail(s, at, "Invalid key");
            snprintf(where, sizeof where, "%s.%s", at, name);
            const NtResult r = validate_field(v, &f->fields[0], j, key + 1, where);
            if (r) return r;
        }
        return NT_RESULT_OK;
    }
    case NT_SCENE_CALLBACK: {
        char name[96];
        uint32_t params;
        if (!callback_name(j, token, name, sizeof name, &params)) return scene_fail(s, at, "Callback name or {callback, params} required");
        const CallbackEntry *c = find_callback(s, name);
        if (!c || strcmp(callback_kind_name(c->callback.kind, c->callback.signature), f->choices))
            return scene_fail(s, at, "No registered callback of this kind");
        if (params != NT_JSON_NONE && !c->callback.make) return scene_fail(s, at, "Callback takes no parameters");
        return NT_RESULT_OK;
    }
    case NT_SCENE_TUPLE: {
        if (t->type != NT_JSON_ARRAY || t->count != f->field_count) return scene_fail(s, at, "Tuple of the declared length required");
        uint32_t item = token + 1;
        for (uint32_t k = 0; k < t->count; k++, item = nt_json_token(j, item)->next) {
            char where[SCENE_ERROR_BYTES];
            snprintf(where, sizeof where, "%s[%u]", at, k);
            const NtResult r = validate_field(v, &f->fields[k], j, item, where);
            if (r) return r;
        }
        return NT_RESULT_OK;
    }
    case NT_SCENE_RESOURCE: {
        const Resource *res = nt_json_string(j, token, text, sizeof text, NULL) ? NULL : find_resource(v->model, text);
        if (!res) return scene_fail(s, at, "Unknown resource: create dependencies before consumers");
        if (!word_in(f->choices, res->op)) return scene_fail(s, at, "Resource of another kind");
        return NT_RESULT_OK;
    }
    }
    return scene_fail(s, at, "Unsupported field type");
}

static NtResult validate_field(Validate *v, const NtSceneField *f, const NtJson *j, uint32_t token, const char *at)
{
    NtScene *s = v->scene;
    const NtJsonToken *t = nt_json_token(j, token);
    if (t->type == NT_JSON_NULL && (f->flags & NT_SCENE_NULLABLE)) return NT_RESULT_OK;
    if (is_expression(j, token) && (v->dynamic || (f->flags & NT_SCENE_DYNAMIC))) {
        NtExpression *e;
        if (scene_expression_compile(s, v->model->store, NT_EXPRESSION_DATA, j,
                                  nt_json_field(j, token, "expression"), &e))
            return scene_fail(s, at, "Invalid expression");
        nt_expression_destroy(e);
        v->found = true;
        return NT_RESULT_OK;
    }
    if (f->flags & NT_SCENE_LIST) {
        if (t->type != NT_JSON_ARRAY) return scene_fail(s, at, "Array required");
        const size_t max = f->max_items ? f->max_items : STOCK_ITEMS;
        if (t->count < f->min_items || t->count > max) return scene_fail(s, at, "Array length out of range");
        uint32_t item = token + 1;
        for (uint32_t k = 0; k < t->count; k++, item = nt_json_token(j, item)->next) {
            char where[SCENE_ERROR_BYTES];
            snprintf(where, sizeof where, "%s[%u]", at, k);
            const NtResult r = validate_scalar(v, f, j, item, where);
            if (r) return r;
        }
        return NT_RESULT_OK;
    }
    return validate_scalar(v, f, j, token, at);
}

static const NtSceneField *table_find(const NtSceneField *fields, size_t count, const char *name)
{
    for (size_t i = 0; i < count; i++) if (!strcmp(fields[i].name, name)) return &fields[i];
    return NULL;
}

static void field_location(char where[SCENE_ERROR_BYTES], const char *at, const char *field)
{
    const size_t capacity = SCENE_ERROR_BYTES - 1;
    size_t length = 0;
    while (length < capacity && *at) where[length++] = *at++;
    if (length < capacity) where[length++] = '.';
    while (length < capacity && *field) where[length++] = *field++;
    where[length] = '\0';
}

static NtResult validate_object(Validate *v, const NtSceneField *fields, size_t count, const NtSceneField *extra,
                                size_t extra_count, const NtJson *j, uint32_t token, const char *at, bool skip_op,
                                bool check_required)
{
    NtScene *s = v->scene;
    const NtJsonToken *t = nt_json_token(j, token);
    if (!t || t->type != NT_JSON_OBJECT) return scene_fail(s, at, "Object required");
    for (uint32_t key = token + 1; key < t->next; key = nt_json_token(j, key + 1)->next) {
        char name[96], where[SCENE_ERROR_BYTES];
        if (nt_json_string(j, key, name, sizeof name, NULL)) return scene_fail(s, at, "Unknown field");
        if (skip_op && !strcmp(name, "op")) continue;
        const NtSceneField *f = table_find(fields, count, name);
        if (!f) f = table_find(extra, extra_count, name);
        field_location(where, at, name);
        if (!f) return scene_fail(s, where, "Unknown field");
        const NtResult r = validate_field(v, f, j, key + 1, where);
        if (r) return r;
    }
    if (check_required) {
        for (int pass = 0; pass < 2; pass++) {
            const NtSceneField *table = pass ? extra : fields;
            const size_t n = pass ? extra_count : count;
            for (size_t i = 0; i < n; i++)
                if ((table[i].flags & NT_SCENE_REQUIRED) && nt_json_field(j, token, table[i].name) == NT_JSON_NONE) {
                    char where[SCENE_ERROR_BYTES];
                    field_location(where, at, table[i].name);
                    return scene_fail(s, where, "Required field missing");
                }
        }
    }
    return NT_RESULT_OK;
}

/* ---- resolution: fallbacks and expressions into a normalized object ---- */

typedef struct Resolve {
    NtScene *scene;
    Model *model;
    NtJsonWriter *out;
    const char *at;
    bool element;   /* Element fields accept expressions everywhere. */
} Resolve;

static NtResult resolve_object(Resolve *r, const NtSceneField *fields, size_t count, const NtSceneField *extra,
                               size_t extra_count, const NtJson *j, uint32_t token);

/* One channel of a moving color: its expression evaluated to a number. */
static NtResult resolve_channel(Resolve *r, const NtJson *j, uint32_t token)
{
    NtScene *s = r->scene;
    if (!is_expression(j, token)) return nt_json_write_raw(r->out, nt_json_span(j, token));
    NtExpression *e;
    if (scene_expression_compile(s, r->model->store, NT_EXPRESSION_DATA, j,
                              nt_json_field(j, token, "expression"), &e))
        return scene_fail(s, r->at, "Expression no longer compiles");
    NtJsonWriter *w;
    NtResult result = nt_json_writer_create(nt_allocator_arg(&s->allocator), 0, &w);
    Model *saved = s->eval;
    s->eval = r->model;
    if (!result) result = nt_expression_evaluate(e, r->model->store, NULL, scene_host(s), w);
    s->eval = saved;
    nt_expression_destroy(e);
    NtJson *value = NULL;
    if (!result) result = parse(s, nt_json_writer_view(w), &value);
    nt_json_writer_destroy(w);
    if (!result && nt_json_token(value, 0)->type != NT_JSON_NUMBER) result = NT_RESULT_INVALID_ARGUMENT;
    if (!result) result = nt_json_write_number(r->out, nt_json_token(value, 0)->number);
    nt_json_destroy(value);
    return result ? scene_fail(s, r->at, "Color channel evaluation failed") : NT_RESULT_OK;
}

/* A moving color as a plain one: every channel and the alpha a number. */
static NtResult resolve_color(Resolve *r, const NtJson *j, uint32_t token)
{
    if (!color_moves(j, token)) return nt_json_write_raw(r->out, nt_json_span(j, token));
    nt_json_write_begin(r->out, '{');
    for (uint32_t key = nt_json_first(j, token); key != NT_JSON_NONE; key = nt_json_after(j, token, key)) {
        char name[16];
        if (nt_json_string(j, key, name, sizeof name, NULL)) name[0] = 0;
        nt_json_write_key(r->out, name);
        NtResult result = NT_RESULT_OK;
        if (!strcmp(name, "channels")) {
            nt_json_write_begin(r->out, '[');
            for (uint32_t item = nt_json_first(j, key + 1); !result && item != NT_JSON_NONE; item = nt_json_after(j, key + 1, item))
                result = resolve_channel(r, j, item);
            if (!result) result = nt_json_write_end(r->out);
        } else result = resolve_channel(r, j, key + 1);
        if (result) return result;
    }
    return nt_json_write_end(r->out);
}

static NtResult resolve_value(Resolve *r, const NtSceneField *f, const NtJson *j, uint32_t token)
{
    NtScene *s = r->scene;
    if (is_expression(j, token) && (r->element || (f->flags & NT_SCENE_DYNAMIC))) {
        NtExpression *e;
        if (scene_expression_compile(s, r->model->store, NT_EXPRESSION_DATA, j,
                                  nt_json_field(j, token, "expression"), &e))
            return scene_fail(s, r->at, "Expression no longer compiles");
        NtJsonWriter *w;
        NtResult result = nt_json_writer_create(nt_allocator_arg(&s->allocator), 0, &w);
        Model *saved = s->eval;
        s->eval = r->model;
        if (!result) result = nt_expression_evaluate(e, r->model->store, NULL, scene_host(s), w);
        s->eval = saved;
        nt_expression_destroy(e);
        NtJson *value = NULL;
        if (!result) result = parse(s, nt_json_writer_view(w), &value);
        nt_json_writer_destroy(w);
        if (result) return scene_fail(s, r->at, "Expression evaluation failed");
        Validate v = {s, r->model, false, false};
        NtSceneField plain = *f;
        plain.flags &= ~(uint32_t)NT_SCENE_DYNAMIC;
        char where[SCENE_ERROR_BYTES];
        snprintf(where, sizeof where, "%s.%s", r->at, f->name);
        result = validate_field(&v, &plain, value, 0, where);
        const bool element = r->element;
        r->element = false;
        if (!result) result = resolve_value(r, &plain, value, 0);
        r->element = element;
        nt_json_destroy(value);
        return result;
    }
    const NtJsonToken *t = nt_json_token(j, token);
    if ((f->flags & NT_SCENE_LIST) && t->type == NT_JSON_ARRAY && (f->type == NT_SCENE_TUPLE || f->type == NT_SCENE_OBJECT)) {
        NtSceneField item = *f;
        item.flags &= ~(uint32_t)(NT_SCENE_LIST | NT_SCENE_DYNAMIC);
        nt_json_write_begin(r->out, '[');
        for (uint32_t at = nt_json_first(j, token); at != NT_JSON_NONE; at = nt_json_after(j, token, at)) {
            const NtResult result = resolve_value(r, &item, j, at);
            if (result) return result;
        }
        return nt_json_write_end(r->out);
    }
    if (f->type == NT_SCENE_TUPLE && t->type == NT_JSON_ARRAY) {
        nt_json_write_begin(r->out, '[');
        uint32_t at = nt_json_first(j, token);
        for (size_t k = 0; k < f->field_count && at != NT_JSON_NONE; k++, at = nt_json_after(j, token, at)) {
            const NtResult result = resolve_value(r, &f->fields[k], j, at);
            if (result) return result;
        }
        return nt_json_write_end(r->out);
    }
    if (f->type == NT_SCENE_OBJECT && t->type == NT_JSON_OBJECT && !(f->flags & NT_SCENE_LIST))
        return resolve_object(r, f->fields, f->field_count, NULL, 0, j, token);
    if (f->type == NT_SCENE_MAP && t->type == NT_JSON_OBJECT) {
        nt_json_write_begin(r->out, '{');
        for (uint32_t key = nt_json_first(j, token); key != NT_JSON_NONE; key = nt_json_after(j, token, key)) {
            char name[96];
            nt_json_string(j, key, name, sizeof name, NULL);
            nt_json_write_key(r->out, name);
            const NtResult result = resolve_value(r, &f->fields[0], j, key + 1);
            if (result) return result;
        }
        return nt_json_write_end(r->out);
    }
    if (f->type == NT_SCENE_OBJECT && t->type == NT_JSON_ARRAY) {
        nt_json_write_begin(r->out, '[');
        for (uint32_t item = nt_json_first(j, token); item != NT_JSON_NONE; item = nt_json_after(j, token, item)) {
            const NtResult result = resolve_object(r, f->fields, f->field_count, NULL, 0, j, item);
            if (result) return result;
        }
        return nt_json_write_end(r->out);
    }
    if (f->type == NT_SCENE_COLOR && r->element) {
        if ((f->flags & NT_SCENE_LIST) && t->type == NT_JSON_ARRAY) {
            nt_json_write_begin(r->out, '[');
            for (uint32_t item = nt_json_first(j, token); item != NT_JSON_NONE; item = nt_json_after(j, token, item)) {
                const NtResult result = resolve_color(r, j, item);
                if (result) return result;
            }
            return nt_json_write_end(r->out);
        }
        return resolve_color(r, j, token);
    }
    return nt_json_write_raw(r->out, nt_json_span(j, token));
}

static NtResult resolve_object(Resolve *r, const NtSceneField *fields, size_t count, const NtSceneField *extra,
                               size_t extra_count, const NtJson *j, uint32_t token)
{
    nt_json_write_begin(r->out, '{');
    for (int pass = 0; pass < 2; pass++) {
        const NtSceneField *table = pass ? extra : fields;
        const size_t n = pass ? extra_count : count;
        for (size_t i = 0; i < n; i++) {
            const NtSceneField *f = &table[i];
            const uint32_t at = nt_json_field(j, token, f->name);
            if (at != NT_JSON_NONE && nt_json_token(j, at)->type == NT_JSON_NULL && (f->flags & NT_SCENE_NULLABLE)) continue;
            if (at != NT_JSON_NONE) {
                nt_json_write_key(r->out, f->name);
                const NtResult result = resolve_value(r, f, j, at);
                if (result) return result;
            } else if (f->fallback) {
                NtJson *fallback;
                if (parse(r->scene, (NtByteView){f->fallback, strlen(f->fallback)}, &fallback))
                    return scene_fail(r->scene, r->at, "Invalid field fallback");
                nt_json_write_key(r->out, f->name);
                const NtResult result = resolve_value(r, f, fallback, 0);
                nt_json_destroy(fallback);
                if (result) return result;
            }
        }
    }
    nt_json_write_end(r->out);
    return nt_json_writer_status(r->out);
}

/* ---- argument views ---- */

/* An op reads its texts without a result to look at, so one that could not be read is asked about afterwards. */
static NtResult args_read(NtScene *s, const NtSceneArgs *a, const char *at)
{
    return a->text_refused ? scene_fail(s, at, "Out of memory for a text") : NT_RESULT_OK;
}

static void args_release(NtSceneArgs *a)
{
    for (size_t i = 0; i < a->text_count; i++) nt_heap_free(&a->scene->allocator, a->texts[i]);
    nt_heap_free(&a->scene->allocator, a->texts);
    a->texts = NULL;
    a->text_count = a->text_capacity = 0;
}

static const NtSceneField *arg_field(const NtSceneArgs *a, const NtSceneField *fields, size_t count, const char *name)
{
    const NtSceneField *f = table_find(fields, count, name);
    return f ? f : (fields == a->fields ? table_find(common_fields, COMMON_COUNT, name) : NULL);
}

NtSceneArg nt_scene_get(const NtSceneArgs *args, const char *name)
{
    NtSceneArg arg = {.args = args, .field = NULL, .token = NT_JSON_NONE, .item = false};
    if (!args || !name) return arg;
    arg.field = arg_field(args, args->fields, args->field_count, name);
    if (arg.field) arg.token = nt_json_field(args->json, args->object, name);
    return arg;
}

bool nt_scene_present(NtSceneArg arg) { return arg.args && arg.token != NT_JSON_NONE; }

static const NtJsonToken *arg_token(NtSceneArg arg)
{
    return nt_scene_present(arg) ? nt_json_token(arg.args->json, arg.token) : NULL;
}

NtSceneArg nt_scene_member(NtSceneArg object, const char *name)
{
    NtSceneArg arg = {.args = object.args, .field = NULL, .token = NT_JSON_NONE, .item = false};
    const NtJsonToken *t = arg_token(object);
    if (!t || t->type != NT_JSON_OBJECT || !object.field || object.field->type != NT_SCENE_OBJECT || !name) return arg;
    arg.field = table_find(object.field->fields, object.field->field_count, name);
    if (arg.field) arg.token = nt_json_field(object.args->json, object.token, name);
    return arg;
}

size_t nt_scene_items(NtSceneArg list)
{
    const NtJsonToken *t = arg_token(list);
    return t && t->type == NT_JSON_ARRAY ? t->count : 0;
}

NtSceneArg nt_scene_item(NtSceneArg list, size_t index)
{
    const bool tuple = list.field && list.field->type == NT_SCENE_TUPLE && (list.item || !(list.field->flags & NT_SCENE_LIST));
    NtSceneArg arg = {.args = list.args, .field = list.field, .token = NT_JSON_NONE, .item = !tuple};
    if (tuple) {
        arg.field = index < list.field->field_count ? &list.field->fields[index] : NULL;
        arg.item = false;
    }
    if (index >= nt_scene_items(list) || !arg.field) return arg;
    uint32_t item = list.token + 1;
    for (size_t k = 0; k < index; k++) item = nt_json_token(list.args->json, item)->next;
    arg.token = item;
    return arg;
}

double nt_scene_number(NtSceneArg arg)
{
    const NtJsonToken *t = arg_token(arg);
    return t && t->type == NT_JSON_NUMBER ? t->number : 0;
}

int64_t nt_scene_integer(NtSceneArg arg) { return (int64_t)nt_scene_number(arg); }

bool nt_scene_bool(NtSceneArg arg)
{
    const NtJsonToken *t = arg_token(arg);
    return t && t->type == NT_JSON_TRUE;
}

NtByteView nt_scene_text(NtSceneArg arg)
{
    const NtJsonToken *t = arg_token(arg);
    if (!t || t->type != NT_JSON_STRING) return (NtByteView){"", 0};
    NtSceneArgs *a = (NtSceneArgs *)arg.args;
    if (a->text_count == a->text_capacity) {
        const size_t next = a->text_capacity ? a->text_capacity * 2 : 8;
        void **grown = (void **)nt_heap_resize(&a->scene->allocator, a->texts, next * sizeof *grown);
        if (!grown) {
            a->text_refused = true;
            return (NtByteView){"", 0};
        }
        a->texts = grown;
        a->text_capacity = next;
    }
    const size_t cap = t->end - t->start + 1;
    char *buffer = (char *)nt_heap_alloc(&a->scene->allocator, cap);
    size_t n;
    if (!buffer) a->text_refused = true;
    if (!buffer || nt_json_string(a->json, arg.token, buffer, cap, &n)) {
        nt_heap_free(&a->scene->allocator, buffer);
        return (NtByteView){"", 0};
    }
    a->texts[a->text_count++] = buffer;
    return (NtByteView){buffer, n};
}

size_t nt_scene_choice(NtSceneArg arg)
{
    size_t index = 0;
    if (arg_token(arg) && arg.field && arg.field->choices) choice_index(arg.field->choices, arg.args->json, arg.token, &index);
    return index;
}

NtRgba nt_scene_color(NtSceneArg arg)
{
    NtRgba c = {0, 0, 0, 0};
    if (arg_token(arg)) color_of(arg.args->json, arg.token, &c);
    return c;
}

NtGlyph nt_scene_glyph(NtSceneArg arg)
{
    NtGlyph g = {.utf8 = {0}, .length = 0};
    if (arg_token(arg)) glyph_of(arg.args->json, arg.token, &g);
    return g;
}

const NtJson *nt_scene_json(NtSceneArg arg, uint32_t *token)
{
    if (!arg_token(arg)) return NULL;
    if (token) *token = arg.token;
    return arg.args->json;
}

/* ---- context ---- */

NtScene *nt_scene_context_scene(NtSceneContext *c) { return c ? c->scene : NULL; }
NtTree *nt_scene_context_tree(NtSceneContext *c) { return c ? c->scene->tree : NULL; }
NtTimeUs nt_scene_context_time(const NtSceneContext *c) { return c ? c->model->time : 0; }
NtTimeUs nt_scene_context_authored_time(const NtSceneContext *c) { return c && c->element ? c->element->authored_us : 0; }
const NtStore *nt_scene_context_store(const NtSceneContext *c) { return c ? c->model->store : NULL; }
const char *nt_scene_context_element(const NtSceneContext *c) { return c && c->element ? c->element->id : NULL; }
NtNodeId nt_scene_context_parent(const NtSceneContext *c) { return c ? c->parent : (NtNodeId){0}; }

NtResult nt_scene_context_fail(NtSceneContext *c, const char *at, const char *message)
{
    if (!c) return NT_RESULT_INVALID_ARGUMENT;
    char where[SCENE_ERROR_BYTES];
    snprintf(where, sizeof where, "%s%s%s", c->at ? c->at : "$", at ? "." : "", at ? at : "");
    c->failed = true;
    return scene_fail(c->scene, where, message ? message : "Operation failed");
}

NtResult nt_scene_context_command(NtSceneContext *c, NtByteView json)
{
    if (!c || c->element) return NT_RESULT_WRONG_PHASE;
    return scene_run_text(c->scene, c->model, json, c->at);
}

NtNodeId nt_scene_context_node(const NtSceneContext *c)
{
    if (!c || !c->element || c->element->fresh || !node_alive(c->scene, c->element->node)) return (NtNodeId){0};
    return c->element->node;
}

/* A node mounted again lands after its siblings. Siblings the scene created
 * later go back after it, through a temporary container, so the sibling
 * order of scene elements stays their creation order. */
static NtResult keep_order(NtSceneContext *c)
{
    NtScene *s = c->scene;
    Model *m = c->model;
    const Element *e = c->element;
    if (!c->parent.tree) return NT_RESULT_OK;
    bool later = false;
    for (size_t i = 0; i < m->element_count && !later; i++) {
        const Element *o = m->elements[i];
        later = o != e && o->order > e->order && o->parent && e->parent && !strcmp(o->parent, e->parent) &&
                !o->fresh && node_alive(s, o->node);
    }
    if (!later) return NT_RESULT_OK;
    NtNodeId hold;
    const NtBoxLayout box = {.kind = NT_BOX_LAYOUT_STACK};
    NtResult r = nt_box_layout_mount(s->tree, c->parent, (NtMountOptions){.enabled = false, .focusable = false, .hit_testable = false}, &box, &hold);
    if (r) return scene_fail(s, e->id, "Siblings cannot be reordered under this parent");
    for (int pass = 0; pass < 2 && !r; pass++)
        for (size_t i = 0; i < m->element_count && !r; i++) {
            const Element *o = m->elements[i];
            if (o != e && o->order > e->order && o->parent && e->parent && !strcmp(o->parent, e->parent) && !o->fresh &&
                node_alive(s, o->node))
                r = nt_tree_move(s->tree, o->node, pass ? c->parent : hold);
        }
    const NtResult removed = nt_tree_remove(s->tree, hold);
    return r ? r : removed;
}

NtResult nt_scene_context_bind(NtSceneContext *c, NtNodeId node)
{
    if (!c || !c->element || !node_alive(c->scene, node)) return NT_RESULT_INVALID_ARGUMENT;
    /* First mounts run in creation order. Only replacing a previous node
     * can displace existing descendants or put it after later siblings. */
    const bool replaced = c->element->bound_before && !same_node(c->element->node, node);
    if (replaced) {
        Model *m = c->model;
        for (size_t i = 0; i < m->element_count; i++) {
            for (Element *p = m->elements[i]; p && p->parent; p = scene_element(m, p->parent))
                if (!strcmp(p->parent, c->element->id)) { m->elements[i]->fresh = true; break; }
        }
    }
    c->element->node = node;
    c->element->fresh = false;
    c->element->bound_before = true;
    return replaced ? keep_order(c) : NT_RESULT_OK;
}

NtMountOptions nt_scene_context_mount(const NtSceneContext *c)
{
    NtMountOptions o = {.enabled = true, .focusable = false, .hit_testable = false};
    if (!c || !c->args) return o;
    o.enabled = nt_scene_bool(nt_scene_get(c->args, "enabled"));
    o.focusable = nt_scene_bool(nt_scene_get(c->args, "focusable"));
    o.hit_testable = nt_scene_bool(nt_scene_get(c->args, "hitTestable"));
    return o;
}

NtResult nt_scene_context_memory(NtSceneContext *c, size_t bytes, void (*release)(void *), void **out)
{
    if (!c || !c->element || !out || !bytes) return NT_RESULT_INVALID_ARGUMENT;
    NtScene *s = c->scene;
    Memory *m = c->element->memory;
    if (m && m->size >= bytes) { *out = m->data; return NT_RESULT_OK; }
    if (m) return NT_RESULT_WRONG_PHASE;
    m = (Memory *)nt_heap_zalloc(&s->allocator, sizeof *m);
    if (!m || !(m->data = nt_heap_zalloc(&s->allocator, bytes))) {
        nt_heap_free(&s->allocator, m);
        return NT_RESULT_ALLOCATION_FAILED;
    }
    m->size = bytes;
    m->refs = 1;
    m->release = release;
    c->element->memory = m;
    *out = m->data;
    return NT_RESULT_OK;
}

NtResult nt_scene_context_lookup(const NtSceneContext *c, const char *id, NtNodeId *out)
{
    const Element *e = c && id && out ? scene_element(c->model, id) : NULL;
    if (!e) return NT_RESULT_INVALID_ARGUMENT;
    if (e->fresh || !node_alive(c->scene, e->node)) return NT_RESULT_WRONG_PHASE;
    *out = e->node;
    return NT_RESULT_OK;
}

size_t nt_scene_context_element_count(const NtSceneContext *c)
{
    return c && c->model ? c->model->element_count : 0;
}

const char *nt_scene_context_element_at(const NtSceneContext *c, size_t index, const char **op)
{
    if (!c || !c->model || index >= c->model->element_count) return NULL;
    if (op) *op = c->model->elements[index]->op;
    return c->model->elements[index]->id;
}

NtResult nt_scene_context_authored(const NtSceneContext *c, const char *id, const NtJson **json, const char **op)
{
    const Element *e = c && id && json ? scene_element(c->model, id) : NULL;
    if (!e) return NT_RESULT_INVALID_ARGUMENT;
    *json = e->args;
    if (op) *op = e->op;
    return NT_RESULT_OK;
}

const NtSceneCallback *nt_scene_context_callback(NtSceneContext *c, NtSceneArg arg)
{
    char name[96];
    if (!c || !arg_token(arg) || !callback_name(arg.args->json, arg.token, name, sizeof name, NULL)) return NULL;
    return use_callback(c->scene, name);
}

static NtResult instantiate(NtScene *s, Instances *into, const NtSceneArgs *element, const NtSceneCallback *cb,
                            const NtJson *j, uint32_t params, void **out)
{
    if (!cb->make) { *out = cb->user; return NT_RESULT_OK; }
    void *instance = NULL;
    if (cb->make(cb->user, element, params == NT_JSON_NONE ? NULL : j, params, &instance)) return NT_RESULT_CALLBACK_FAILED;
    Shared *o = shared_new(s, instance, NULL, cb->release, cb->user);
    Shared **grown = o && into ? (Shared **)nt_heap_resize(&s->allocator, into->items, (into->count + 1) * sizeof *grown) : NULL;
    if (!grown) {
        if (o) shared_drop(s, o);
        else if (cb->release) cb->release(cb->user, instance);
        return NT_RESULT_ALLOCATION_FAILED;
    }
    into->items = grown;
    into->items[into->count++] = o;
    *out = instance;
    return NT_RESULT_OK;
}

NtResult nt_scene_context_instance(NtSceneContext *c, NtSceneArg arg, const NtSceneCallback **callback, void **instance)
{
    char name[96];
    uint32_t params;
    if (!c || !instance || !arg_token(arg) || !callback_name(arg.args->json, arg.token, name, sizeof name, &params))
        return NT_RESULT_INVALID_ARGUMENT;
    const NtSceneCallback *cb = use_callback(c->scene, name);
    if (!cb) return nt_scene_context_fail(c, arg.field ? arg.field->name : NULL, "Unknown callback");
    if (callback) *callback = cb;
    const NtResult r = instantiate(c->scene, c->instances, c->args, cb, arg.args->json, params, instance);
    return r ? nt_scene_context_fail(c, arg.field ? arg.field->name : NULL, "Callback rejected its parameters") : r;
}

static void heap_release(void *user, void *data) { nt_heap_free((const NtAllocator *)user, data); }

NtResult nt_scene_context_keep(NtSceneContext *c, size_t bytes, void **out)
{
    if (!c || !out || !c->instances) return NT_RESULT_INVALID_ARGUMENT;
    NtScene *s = c->scene;
    void *data = nt_heap_zalloc(&s->allocator, bytes ? bytes : 1);
    Shared *o = data ? shared_new(s, data, NULL, heap_release, &s->allocator) : NULL;
    Shared **grown = o ? (Shared **)nt_heap_resize(&s->allocator, c->instances->items, (c->instances->count + 1) * sizeof *grown) : NULL;
    if (!grown) {
        if (o) shared_drop(s, o);
        else nt_heap_free(&s->allocator, data);
        return NT_RESULT_ALLOCATION_FAILED;
    }
    c->instances->items = grown;
    c->instances->items[c->instances->count++] = o;
    *out = data;
    return NT_RESULT_OK;
}

NtResult nt_scene_context_resource(NtSceneContext *c, NtSceneArg arg, void **object, const char **op)
{
    char id[SCENE_ID_BYTES + 1];
    if (!c || !object || !arg_token(arg) || nt_json_string(arg.args->json, arg.token, id, sizeof id, NULL))
        return NT_RESULT_INVALID_ARGUMENT;
    const Resource *r = find_resource(c->model, id);
    if (!r) return nt_scene_context_fail(c, arg.field ? arg.field->name : NULL, "Unknown resource");
    *object = r->object->data;
    if (op) *op = r->op;
    return NT_RESULT_OK;
}

NtResult nt_scene_context_provide(NtSceneContext *c, void *object, void (*destroy)(void *))
{
    if (!c || !c->resource || c->provided) return NT_RESULT_WRONG_PHASE;
    if (!(c->provided = shared_new(c->scene, object, destroy, NULL, NULL))) {
        if (destroy) destroy(object);
        return NT_RESULT_ALLOCATION_FAILED;
    }
    return NT_RESULT_OK;
}

NtResult nt_scene_name_node(NtScene *scene, NtNodeId node, const char *name)
{
    if (!scene || !node.tree || (name && name[0] && !scene_text_valid_id(name))) return NT_RESULT_INVALID_ARGUMENT;
    size_t i = 0;
    while (i < scene->host_name_count && !same_node(scene->host_names[i].node, node)) i++;
    if (!name || !name[0]) {
        if (i < scene->host_name_count) scene->host_names[i] = scene->host_names[--scene->host_name_count];
        return NT_RESULT_OK;
    }
    for (size_t k = 0; k < scene->host_name_count; k++)
        if (k != i && !strcmp(scene->host_names[k].name, name)) return NT_RESULT_INVALID_ARGUMENT;
    if (!node_alive(scene, node)) return NT_RESULT_INVALID_ARGUMENT;
    if (i == scene->host_name_count) {
        struct HostName *grown = (struct HostName *)nt_heap_resize(&scene->allocator, scene->host_names, (i + 1) * sizeof *grown);
        if (!grown) return NT_RESULT_ALLOCATION_FAILED;
        scene->host_names = grown;
        scene->host_name_count++;
    }
    scene->host_names[i].node = node;
    memcpy(scene->host_names[i].name, name, strlen(name) + 1);
    return NT_RESULT_OK;
}

/* ---- running commands ---- */

/* Whether a field of a command names an element the scene does not have. */
static bool lacks(const Model *m, const NtJson *j, uint32_t token, const char *field)
{
    char id[SCENE_ID_BYTES + 1];
    const uint32_t at = nt_json_field(j, token, field);
    return at != NT_JSON_NONE && nt_json_token(j, at)->type == NT_JSON_STRING &&
           !nt_json_string(j, at, id, sizeof id, NULL) && scene_text_valid_id(id) && !scene_element(m, id);
}

static bool rooted(const Model *m)
{
    for (size_t i = 0; i < m->element_count; i++) if (!m->elements[i]->parent) return true;
    return false;
}

/* Keep what a rule says of an element that is not there, the last value of
 * each field: values for a hidden part or, with a parent, a part shown
 * inside a page that is hidden. */
static NtResult keep(NtScene *s, Model *m, const char *id, const char *parent, const NtJson *j, uint32_t token, const char *at)
{
    const Kept *k = kept_find(m, id, parent != NULL);
    if (!k && m->kept_count / 2 >= s->options.elements) return scene_fail(s, at, "Element capacity reached");
    NtJson *old = NULL;
    const NtResult r = k ? parse(s, (NtByteView){k->command, strlen(k->command)}, &old) : NT_RESULT_OK;
    if (r) return r;
    char op[96], was[96] = "";
    nt_json_string(j, nt_json_field(j, token, "op"), op, sizeof op, NULL);
    if (old) nt_json_string(old, nt_json_field(old, 0, "op"), was, sizeof was, NULL);
    NtJsonWriter *w = s->scratch;
    nt_json_writer_reset(w);
    nt_json_write_begin(w, '{');
    for (int pass = strcmp(op, was) ? 1 : 0; pass < 2; pass++) {
        const NtJson *from = pass ? j : old;
        const uint32_t top = pass ? token : 0;
        for (uint32_t key = nt_json_first(from, top); key != NT_JSON_NONE; key = nt_json_after(from, top, key)) {
            char name[96];
            nt_json_string(from, key, name, sizeof name, NULL);
            if (!pass && nt_json_field(j, token, name) != NT_JSON_NONE) continue;
            nt_json_write_key(w, name);
            nt_json_write_raw(w, nt_json_span(from, key + 1));
        }
    }
    nt_json_write_end(w);
    nt_json_destroy(old);
    if (nt_json_writer_status(w)) return scene_fail(s, at, "Element arguments too large");
    const NtByteView text = nt_json_writer_view(w);
    return kept_put(s, m, id, parent, nt_heap_strndup(&s->allocator, text.data, text.count));
}

static NtResult run_element(NtScene *s, Model *m, const OpEntry *op, const NtJson *j, uint32_t token, const char *at);

/* Run what was kept for an element, unless the element refused it before,
 * or e, the element as made, is another one under the same id. */
static NtResult kept_run(NtScene *s, Model *m, const Kept *k, const Element *e)
{
    if (k->refused) return NT_RESULT_OK;
    NtJson *j;
    NtResult r = parse(s, (NtByteView){k->command, strlen(k->command)}, &j);
    if (r) return r;
    char name[96], at[SCENE_ID_BYTES + 16];
    snprintf(at, sizeof at, "element %s", k->id);
    const OpEntry *op = nt_json_string(j, nt_json_field(j, 0, "op"), name, sizeof name, NULL) ? NULL : find_op(s, name);
    if (op && (!e || !strcmp(e->op, op->name))) r = run_element(s, m, op, j, 0, at);
    nt_json_destroy(j);
    return r;
}

/* Make the parts that were shown while their page was hidden, once the
 * commands that show the page have all run. */
static NtResult kept_settle(NtScene *s, Model *m)
{
    NtResult r = NT_RESULT_OK;
    for (size_t i = 0; i < m->kept_count && !r;) {
        if (!m->kept[i].parent || !scene_element(m, m->kept[i].parent)) { i++; continue; }
        if (m->kept[i].refused) kept_hide(s, m, m->kept[i].id);
        else {
            Kept k = kept_take(m, &m->kept[i]);
            r = kept_run(s, m, &k, NULL);
            kept_clear(s, &k);
        }
        i = 0;
    }
    return r;
}

/* Whether a command colors a panel anew by a material that fills, and says
 * nothing of the panel's own fill: an earlier fill would lie over it. */
static bool fills_anew(const Model *m, const OpEntry *op, const NtJson *j, uint32_t token)
{
    const uint32_t at = nt_json_field(j, token, "material");
    char id[SCENE_ID_BYTES + 1];
    if (strcmp(op->name, "panel") || at == NT_JSON_NONE || nt_json_token(j, at)->type != NT_JSON_STRING ||
        nt_json_string(j, at, id, sizeof id, NULL))
        return false;
    const Resource *r = find_resource(m, id);
    return r && r->args && !strcmp(r->op, "material") && nt_json_field(r->args, 0, "fill") != NT_JSON_NONE;
}

static NtResult run_element(NtScene *s, Model *m, const OpEntry *op, const NtJson *j, uint32_t token, const char *at)
{
    char id[SCENE_ID_BYTES + 1], parent[SCENE_ID_BYTES + 1] = "";
    /* A rule shows a part inside a page that is hidden: it waits for the page. */
    const bool waits = s->in_trigger && lacks(m, j, token, "parent") && lacks(m, j, token, "id");
    if (waits) nt_json_string(j, nt_json_field(j, token, "parent"), parent, sizeof parent, NULL);
    s->awaited = waits ? parent : NULL;
    Validate v = {s, m, true, false};
    NtResult r = validate_object(&v, op->op.fields, op->op.field_count, common_fields, COMMON_COUNT, j, token, at, true, false);
    s->awaited = NULL;
    if (r) return r;
    char where[SCENE_ERROR_BYTES];
    snprintf(where, sizeof where, "%s.id", at);
    if (nt_json_field(j, token, "id") == NT_JSON_NONE) return scene_fail(s, where, "Required field missing");
    const uint32_t parent_token = nt_json_field(j, token, "parent");
    if (nt_json_token(j, nt_json_field(j, token, "id"))->type != NT_JSON_STRING ||
        (parent_token != NT_JSON_NONE && nt_json_token(j, parent_token)->type != NT_JSON_STRING))
        return scene_fail(s, at, "id and parent are literal strings");
    if (nt_json_string(j, nt_json_field(j, token, "id"), id, sizeof id, NULL) || !scene_text_valid_id(id))
        return scene_fail(s, where, "Invalid element id");
    const uint32_t parent_at = nt_json_field(j, token, "parent");
    if (parent_at != NT_JSON_NONE) nt_json_string(j, parent_at, parent, sizeof parent, NULL);
    Element *e = scene_element(m, id);
    /* A scene has one root. Where it is there, an element without a parent
     * that the scene does not have is a hidden part: a rule that sets a value
     * of it sets it for when it is shown. */
    if (!e && s->in_trigger && parent_at == NT_JSON_NONE && rooted(m)) return keep(s, m, id, NULL, j, token, at);
    if (waits && strcmp(parent, id)) return keep(s, m, id, parent, j, token, at);
    const bool made = !e;
    /* Merge the command's members over the authored ones. */
    NtJsonWriter *w = s->scratch;
    nt_json_writer_reset(w);
    nt_json_write_begin(w, '{');
    if (e) {
        if (strcmp(e->op, op->name)) return scene_fail(s, where, "Element exists with another op");
        if (parent_at != NT_JSON_NONE && strcmp(parent, e->parent ? e->parent : ""))
            return scene_fail(s, at, "An element's parent cannot change");
        const bool anew = fills_anew(m, op, j, token);
        for (uint32_t key = nt_json_first(e->args, 0); key != NT_JSON_NONE; key = nt_json_after(e->args, 0, key)) {
            char name[96];
            nt_json_string(e->args, key, name, sizeof name, NULL);
            if (nt_json_field(j, token, name) != NT_JSON_NONE || (anew && !strcmp(name, "fill"))) continue;
            nt_json_write_key(w, name);
            nt_json_write_raw(w, nt_json_span(e->args, key + 1));
        }
    } else {
        if (m->element_count >= s->options.elements) return scene_fail(s, at, "Element capacity reached");
        if (parent_at != NT_JSON_NONE && !strcmp(parent, id)) return scene_fail(s, at, "An element cannot contain itself");
    }
    for (uint32_t key = nt_json_first(j, token); key != NT_JSON_NONE; key = nt_json_after(j, token, key)) {
        char name[96];
        nt_json_string(j, key, name, sizeof name, NULL);
        if (!strcmp(name, "op")) continue;
        const uint32_t value = key + 1;
        const NtSceneField *f = table_find(op->op.fields, op->op.field_count, name);
        if (!f) f = table_find(common_fields, COMMON_COUNT, name);
        if (nt_json_token(j, value)->type == NT_JSON_NULL && f && (f->flags & NT_SCENE_NULLABLE)) continue;
        nt_json_write_key(w, name);
        nt_json_write_raw(w, nt_json_span(j, value));
    }
    nt_json_write_end(w);
    if (nt_json_writer_status(w)) return scene_fail(s, at, "Element arguments too large");
    NtJson *merged;
    if ((r = parse(s, nt_json_writer_view(w), &merged))) return scene_fail(s, at, "Element arguments too large");
    v = (Validate){s, m, true, false};
    r = validate_object(&v, op->op.fields, op->op.field_count, common_fields, COMMON_COUNT, merged, 0, at, false, true);
    if (r) { nt_json_destroy(merged); return r; }
    if (!e) {
        if (m->element_count == m->element_capacity) {
            const size_t next = m->element_capacity ? m->element_capacity * 2 : 16;
            Element **grown = (Element **)nt_heap_resize(&s->allocator, m->elements, next * sizeof *grown);
            if (!grown) { nt_json_destroy(merged); return NT_RESULT_ALLOCATION_FAILED; }
            m->elements = grown;
            m->element_capacity = next;
        }
        e = (Element *)nt_heap_zalloc(&s->allocator, sizeof *e);
        if (!e || !(e->id = dup(s, id)) || !(e->op = dup(s, op->name)) || (parent[0] && !(e->parent = dup(s, parent)))) {
            element_destroy(s, e);
            nt_json_destroy(merged);
            return NT_RESULT_ALLOCATION_FAILED;
        }
        e->order = m->next_order++;
        e->fresh = true;
        m->elements[m->element_count++] = e;
    }
    nt_json_destroy(e->args);
    e->args = merged;
    e->dynamic = v.found;
    e->dirty = true;
    e->authored_us = m->time;
    char role[64] = "";
    const uint32_t role_at = nt_json_field(merged, 0, "role");
    if (role_at != NT_JSON_NONE && nt_json_token(merged, role_at)->type == NT_JSON_STRING) nt_json_string(merged, role_at, role, sizeof role, NULL);
    nt_heap_free(&s->allocator, e->role);
    e->role = role[0] ? dup(s, role) : NULL;
    for (int shown = 1; made && shown >= 0; shown--) {
        Kept *kept = kept_find(m, id, shown);
        if (!kept) continue;
        Kept k = kept_take(m, kept);
        /* The part is there: only the values set on it are still to come. */
        if (!shown) r = kept_run(s, m, &k, e);
        kept_clear(s, &k);
        if (r) return r;
    }
    return NT_RESULT_OK;
}

/* ---- resources ---- */

/* Whether a value of a field table names resource id, at any depth. */
static bool names_resource(const NtSceneField *f, const NtJson *j, uint32_t token, const char *id);

static bool object_names(const NtSceneField *fields, size_t count, const NtJson *j, uint32_t token, const char *id)
{
    const NtJsonToken *t = nt_json_token(j, token);
    if (!t || t->type != NT_JSON_OBJECT) return false;
    for (uint32_t key = nt_json_first(j, token); key != NT_JSON_NONE; key = nt_json_after(j, token, key)) {
        char name[96];
        if (nt_json_string(j, key, name, sizeof name, NULL)) continue;
        const NtSceneField *f = table_find(fields, count, name);
        if (f && names_resource(f, j, key + 1, id)) return true;
    }
    return false;
}

static bool names_resource(const NtSceneField *f, const NtJson *j, uint32_t token, const char *id)
{
    const NtJsonToken *t = nt_json_token(j, token);
    if (!t) return false;
    if ((f->flags & NT_SCENE_LIST) && t->type == NT_JSON_ARRAY) {
        NtSceneField item = *f;
        item.flags &= ~(uint32_t)NT_SCENE_LIST;
        for (uint32_t at = nt_json_first(j, token); at != NT_JSON_NONE; at = nt_json_after(j, token, at))
            if (names_resource(&item, j, at, id)) return true;
        return false;
    }
    switch (f->type) {
    case NT_SCENE_RESOURCE: return t->type == NT_JSON_STRING && nt_json_string_equal(j, token, id);
    case NT_SCENE_OBJECT: return object_names(f->fields, f->field_count, j, token, id);
    case NT_SCENE_TUPLE: {
        uint32_t at = nt_json_first(j, token);
        for (size_t k = 0; t->type == NT_JSON_ARRAY && k < f->field_count && at != NT_JSON_NONE; k++, at = nt_json_after(j, token, at))
            if (names_resource(&f->fields[k], j, at, id)) return true;
        return false;
    }
    case NT_SCENE_MAP:
        for (uint32_t key = t->type == NT_JSON_OBJECT ? nt_json_first(j, token) : NT_JSON_NONE; key != NT_JSON_NONE;
             key = nt_json_after(j, token, key))
            if (names_resource(&f->fields[0], j, key + 1, id)) return true;
        return false;
    default: return false;
    }
}

static bool element_names(NtScene *s, const Element *e, const char *id)
{
    const OpEntry *op = find_op(s, e->op);
    if (!op) return false;
    if (object_names(op->op.fields, op->op.field_count, e->args, 0, id)) return true;
    if (!e->realized) return false;
    NtJson *resolved;
    if (parse(s, (NtByteView){e->realized, strlen(e->realized)}, &resolved)) return false;
    const bool named = object_names(op->op.fields, op->op.field_count, resolved, 0, id);
    nt_json_destroy(resolved);
    return named;
}

static bool resource_dependents(NtScene *s, const Model *m, const char *id)
{
    for (size_t i = 0; i < m->resource_count; i++) {
        const OpEntry *op = find_op(s, m->resources[i].op);
        if (op && strcmp(m->resources[i].id, id) && object_names(op->op.fields, op->op.field_count, m->resources[i].args, 0, id))
            return true;
    }
    return false;
}

static NtResult run_resource(NtScene *s, Model *m, const OpEntry *op, const NtJson *j, uint32_t token, const char *at)
{
    Validate v = {s, m, false, false};
    NtResult r = validate_object(&v, op->op.fields, op->op.field_count, resource_fields, RESOURCE_COUNT, j, token, at, true, true);
    if (r) return r;
    char id[SCENE_ID_BYTES + 1], where[SCENE_ERROR_BYTES];
    snprintf(where, sizeof where, "%s.id", at);
    if (nt_json_string(j, nt_json_field(j, token, "id"), id, sizeof id, NULL) || !scene_text_valid_id(id))
        return scene_fail(s, where, "Invalid resource id");
    Resource *existing = find_resource(m, id);
    if (existing && strcmp(existing->op, op->name)) return scene_fail(s, where, "Resource exists with another op");
    if (existing && resource_dependents(s, m, id)) return scene_fail(s, where, "Resources depend on it: remove them first");
    if (!existing && m->resource_count >= s->options.resources) return scene_fail(s, at, "Resource capacity reached");
    NtJsonWriter *w;
    if ((r = nt_json_writer_create(nt_allocator_arg(&s->allocator), 0, &w))) return r;
    Resolve resolve = {s, m, w, at, false};
    NtJson *normal = NULL;
    r = resolve_object(&resolve, op->op.fields, op->op.field_count, resource_fields, RESOURCE_COUNT, j, token);
    if (!r) r = parse(s, nt_json_writer_view(w), &normal);
    nt_json_writer_destroy(w);
    if (r) return r;
    NtSceneArgs args = {s, normal, 0, op->op.fields, op->op.field_count, NULL, 0, 0, false};
    Instances made = {NULL, 0};
    NtSceneContext context = {s, m, at, NULL, {0}, &args, false, &made, NULL, true};
    use_op(s, op);
    own_begin(s);
    if (op->op.check) r = op->op.check(&context, &args, op->op.user);
    if (!r) r = op->op.apply(&context, &args, op->op.user);
    if (!r) r = args_read(s, &args, at);
    own_end(s);
    args_release(&args);
    if (!r && !context.provided) r = scene_fail(s, at, "Resource op provided no object");
    if (r) {
        shared_drop(s, context.provided);
        scene_instances_drop(s, &made);
        nt_json_destroy(normal);
        return r;
    }
    if (existing) {
        shared_drop(s, existing->object);
        scene_instances_drop(s, &existing->instances);
        existing->instances = made;
        existing->object = context.provided;
        nt_json_destroy(existing->args);
        existing->args = normal;
        /* Consumers realize again with the new object. */
        for (size_t i = 0; i < m->element_count; i++) {
            Element *e = m->elements[i];
            if (!element_names(s, e, id)) continue;
            e->dirty = true;
            nt_heap_free(&s->allocator, e->realized);
            e->realized = NULL;
        }
        return NT_RESULT_OK;
    }
    if (!m->resources && !(m->resources = (Resource *)nt_heap_zalloc(&s->allocator, s->options.resources * sizeof *m->resources))) {
        shared_drop(s, context.provided);
        scene_instances_drop(s, &made);
        nt_json_destroy(normal);
        return NT_RESULT_ALLOCATION_FAILED;
    }
    Resource *added = &m->resources[m->resource_count];
    *added = (Resource){dup(s, id), dup(s, op->name), normal, context.provided, m->next_order++, made};
    if (!added->id || !added->op) { resource_clear(s, added); return NT_RESULT_ALLOCATION_FAILED; }
    m->resource_count++;
    return NT_RESULT_OK;
}

NtResult scene_resource_remove(NtScene *s, Model *m, const char *id, const char *at)
{
    Resource *r = find_resource(m, id);
    if (!r) return scene_fail(s, at, "Unknown resource");
    if (resource_dependents(s, m, id)) return scene_fail(s, at, "Resources depend on it: remove them first");
    for (size_t i = 0; i < m->element_count; i++)
        if (element_names(s, m->elements[i], id)) return scene_fail(s, at, "Elements use it: remove consumers before resources");
    const size_t index = (size_t)(r - m->resources);
    resource_clear(s, r);
    memmove(r, r + 1, (m->resource_count - index - 1) * sizeof *r);
    m->resource_count--;
    memset(&m->resources[m->resource_count], 0, sizeof *r);
    return NT_RESULT_OK;
}

NtResult scene_run(NtScene *s, Model *m, const NtJson *j, uint32_t token, const char *at, bool nested)
{
    const NtJsonToken *t = nt_json_token(j, token);
    if (!t || t->type != NT_JSON_OBJECT) return scene_fail(s, at, "Command object required");
    if (s->depth > 16) return scene_fail(s, at, "Commands nest too deeply");
    char name[96], where[SCENE_ERROR_BYTES];
    snprintf(where, sizeof where, "%s.op", at);
    const uint32_t op_at = nt_json_field(j, token, "op");
    if (op_at == NT_JSON_NONE || nt_json_string(j, op_at, name, sizeof name, NULL)) return scene_fail(s, where, "Operation name required");
    const OpEntry *op = find_op(s, name);
    if (!op) return scene_fail(s, where, "Unknown operation");
    if (nested && (op->op.flags & NT_SCENE_OP_TOP_LEVEL)) return scene_fail(s, where, "Operation cannot be nested");
    /* A rule that hides a part which is hidden already changes nothing, and
     * neither does a scheduled command whose part is gone when it falls due. */
    if ((s->in_trigger || s->executing_pending) && !strcmp(name, "remove") && lacks(m, j, token, "id") &&
        nt_json_token(j, token)->count == 2) {
        nt_json_string(j, nt_json_field(j, token, "id"), name, sizeof name, NULL);
        if (s->in_trigger) kept_hide(s, m, name);
        return NT_RESULT_OK;
    }
    /* A hidden part takes no focus. */
    if (s->in_trigger && !strcmp(name, "focus") && lacks(m, j, token, "id") && nt_json_token(j, token)->count == 2) return NT_RESULT_OK;
    s->depth++;
    NtResult r;
    if (op->op.kind == NT_SCENE_OP_ELEMENT) r = run_element(s, m, op, j, token, at);
    else if (op->op.kind == NT_SCENE_OP_RESOURCE) r = run_resource(s, m, op, j, token, at);
    else {
        Validate v = {s, m, false, false};
        r = validate_object(&v, op->op.fields, op->op.field_count, NULL, 0, j, token, at, true, true);
        NtJsonWriter *w = NULL;
        NtJson *normal = NULL;
        if (!r) r = nt_json_writer_create(nt_allocator_arg(&s->allocator), 0, &w);
        if (!r) {
            Resolve resolve = {s, m, w, at, false};
            r = resolve_object(&resolve, op->op.fields, op->op.field_count, NULL, 0, j, token);
        }
        if (!r) r = parse(s, nt_json_writer_view(w), &normal);
        nt_json_writer_destroy(w);
        if (!r) {
            NtSceneArgs args = {s, normal, 0, op->op.fields, op->op.field_count, NULL, 0, 0, false};
            /* Ops also see the command as written: fallbacks are additions. */
            args.json = normal;
            NtSceneContext context = {s, m, at, NULL, {0}, &args, false, NULL, NULL, false};
            use_op(s, op);
            own_begin(s);
            if (op->op.check) r = op->op.check(&context, &args, op->op.user);
            if (!r) r = op->op.apply(&context, &args, op->op.user);
            if (!r) r = args_read(s, &args, at);
            own_end(s);
            args_release(&args);
        }
        nt_json_destroy(normal);
    }
    s->depth--;
    if (r && !s->error[0]) scene_fail(s, at, "Operation failed");
    return r;
}

NtResult scene_run_text(NtScene *s, Model *m, NtByteView text, const char *at)
{
    NtJson *j;
    NtJsonError error;
    if (nt_json_parse(nt_allocator_arg(&s->allocator), text, &s->options.json, &j, &error)) {
        char message[160];
        snprintf(message, sizeof message, "%s at byte %zu", error.message, error.offset);
        return scene_fail(s, at, message);
    }
    const NtResult r = scene_run(s, m, j, 0, at, true);
    nt_json_destroy(j);
    return r;
}

/* ---- reconciliation ---- */

/* ---- style rules ---- */

/* The element a pointer node belongs to: the node's own element, or the
 * nearest ancestor that is one (components draw with internal nodes). */
static const Element *pointer_element(NtScene *s, NtNodeId node)
{
    const Model *m = s->eval ? s->eval : s->trial ? s->trial : s->model;
    for (int depth = 0; node.tree && depth < 256; depth++) {
        for (size_t i = 0; i < m->element_count; i++) if (same_node(m->elements[i]->node, node)) return m->elements[i];
        NtNodeGeometry g;
        if (nt_tree_geometry(s->tree, node, &g)) return NULL;
        node = g.parent;
    }
    return NULL;
}

static bool rule_targets(NtScene *s, const StyleRule *rule, const Element *e)
{
    if (!rule->used || !rule->enabled || !rule->truth || strcmp(rule->op, e->op)) return false;
    if (rule->element[0] && strcmp(rule->element, e->id)) return false;
    if (rule->role[0] && (!e->role || strcmp(rule->role, e->role))) return false;
    const int wanted[] = {rule->selected, rule->checked};
    const NtPropertyId ids[] = {NT_PROPERTY_SELECTED, NT_PROPERTY_CHECKED};
    for (int k = 0; k < 2; k++) {
        if (wanted[k] < 0) continue;
        NtValue v;
        bool state = false;
        if (node_alive(s, e->node) && !nt_tree_property_get(s->tree, (NtPropertyRef){.node = e->node, .id = ids[k]}, &v))
            state = v.kind == NT_VALUE_BOOL ? v.as.flag : v.kind == NT_VALUE_U64 ? v.as.u64 != (uint64_t)-1 : false;
        if (state != (wanted[k] == 1)) return false;
    }
    if (rule->focused >= 0 && same_node(nt_tree_focus(s->tree), e->node) != (rule->focused == 1)) return false;
    if (rule->hovered >= 0 && (pointer_element(s, nt_tree_hover(s->tree)) == e) != (rule->hovered == 1)) return false;
    if (rule->pressed >= 0 && (pointer_element(s, nt_tree_pressed(s->tree)) == e) != (rule->pressed == 1)) return false;
    return true;
}

/* Effective fields: each styled field takes the highest-priority matching
 * rule (later slots win ties), over the authored and resolved value. */
static NtResult apply_styles(NtScene *s, Model *m, const Element *e, const OpEntry *op, NtJsonWriter *w, const char *at)
{
    const StyleRule *best[64] = {0};
    const char *names[64];
    size_t count = 0;
    for (uint32_t i = 0; i < s->options.style_rules; i++) {
        const StyleRule *rule = &m->styles[i];
        if (!rule_targets(s, rule, e)) continue;
        for (uint32_t key = nt_json_first(rule->style, 0); key != NT_JSON_NONE; key = nt_json_after(rule->style, 0, key)) {
            const NtSceneField *f = NULL;
            char name[96];
            if (nt_json_string(rule->style, key, name, sizeof name, NULL) ||
                !(f = table_find(op->op.fields, op->op.field_count, name))) continue;
            size_t k = 0;
            while (k < count && strcmp(names[k], f->name)) k++;
            if (k == count) { if (count == 64) continue; names[count++] = f->name; best[k] = NULL; }
            if (!best[k] || rule->priority >= best[k]->priority) best[k] = rule;
        }
    }
    if (!count) return NT_RESULT_OK;
    NtJson *resolved;
    NtResult r = parse(s, nt_json_writer_view(w), &resolved);
    if (r) return r;
    NtJsonWriter *out;
    if ((r = nt_json_writer_create(nt_allocator_arg(&s->allocator), 0, &out))) { nt_json_destroy(resolved); return r; }
    nt_json_write_begin(out, '{');
    for (uint32_t key = nt_json_first(resolved, 0); key != NT_JSON_NONE; key = nt_json_after(resolved, 0, key)) {
        char name[96];
        nt_json_string(resolved, key, name, sizeof name, NULL);
        bool styled = false;
        for (size_t k = 0; k < count; k++) styled |= !strcmp(names[k], name);
        if (styled) continue;
        nt_json_write_key(out, name);
        nt_json_write_raw(out, nt_json_span(resolved, key + 1));
    }
    for (size_t k = 0; k < count && !r; k++) {
        const NtJson *style = best[k]->style;
        const uint32_t value = nt_json_field(style, 0, names[k]);
        nt_json_write_key(out, names[k]);
        const uint32_t path = nt_json_field(style, value, "path");
        if (path == NT_JSON_NONE || nt_json_token(style, value)->type != NT_JSON_OBJECT) {
            nt_json_write_raw(out, nt_json_span(style, value));
            continue;
        }
        char text[NT_DATA_PATH_BYTES];
        nt_json_string(style, path, text, sizeof text, NULL);
        const uint32_t slot = nt_store_find(m->store, text);
        const double in0 = nt_json_token(style, nt_json_field(style, value, "inputMin"))->number,
                     in1 = nt_json_token(style, nt_json_field(style, value, "inputMax"))->number,
                     out0 = nt_json_token(style, nt_json_field(style, value, "outputMin"))->number,
                     out1 = nt_json_token(style, nt_json_field(style, value, "outputMax"))->number;
        if (slot == NT_JSON_NONE || nt_store_kind(m->store, slot) != NT_DATA_NUMBER) { r = scene_fail(s, at, "Style source value missing"); break; }
        double t = (nt_store_number(m->store, slot) - in0) / (in1 - in0);
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        double x = out0 + (out1 - out0) * t;
        if (table_find(op->op.fields, op->op.field_count, names[k])->type == NT_SCENE_INTEGER) x = (double)(int64_t)(x + (x < 0 ? -.5 : .5));
        nt_json_write_number(out, x);
    }
    nt_json_write_end(out);
    if (!r) r = nt_json_writer_status(out);
    if (!r) {
        /* Styled values are field values: the field's own rules apply. */
        NtJson *styled;
        r = parse(s, nt_json_writer_view(out), &styled);
        if (!r) {
            Validate v = {s, m, false, false};
            r = validate_object(&v, op->op.fields, op->op.field_count, common_fields, COMMON_COUNT, styled, 0, at, false, true);
            nt_json_destroy(styled);
        }
        if (!r) { nt_json_writer_reset(w); nt_json_write_raw(w, nt_json_writer_view(out)); }
    }
    nt_json_writer_destroy(out);
    nt_json_destroy(resolved);
    return r;
}

/* Check one value against an op's field, for style rules. */
NtResult scene_check_field(NtScene *s, Model *m, const char *opname, const char *field, const NtJson *j, uint32_t token,
                           const char *at, bool *numeric)
{
    const OpEntry *op = find_op(s, opname);
    const NtSceneField *f = op ? table_find(op->op.fields, op->op.field_count, field) : NULL;
    if (!f || op->op.kind != NT_SCENE_OP_ELEMENT) return scene_fail(s, at, "Style names no field of the selected op");
    if (numeric) *numeric = (f->type == NT_SCENE_NUMBER || f->type == NT_SCENE_INTEGER) && !(f->flags & NT_SCENE_LIST);
    if (!j) return NT_RESULT_OK;
    Validate v = {s, m, false, false};
    NtSceneField plain = *f;
    plain.flags &= ~(uint32_t)NT_SCENE_DYNAMIC;
    return validate_field(&v, &plain, j, token, at);
}

static NtResult element_resolve(NtScene *s, Model *m, Element *e, char **out)
{
    const OpEntry *op = find_op(s, e->op);
    if (!op) return scene_fail(s, e->id, "Element op is no longer registered");
    NtJsonWriter *w;
    NtResult r = nt_json_writer_create(nt_allocator_arg(&s->allocator), 0, &w);
    if (r) return r;
    char at[SCENE_ERROR_BYTES];
    snprintf(at, sizeof at, "element %s", e->id);
    Resolve resolve = {s, m, w, at, true};
    r = resolve_object(&resolve, op->op.fields, op->op.field_count, common_fields, COMMON_COUNT, e->args, 0);
    if (!r && scene_styles_any(s, m)) r = apply_styles(s, m, e, op, w, at);
    if (!r) {
        const NtByteView v = nt_json_writer_view(w);
        *out = nt_heap_strndup(&s->allocator, v.data, v.count);
        if (!*out) r = NT_RESULT_ALLOCATION_FAILED;
    }
    nt_json_writer_destroy(w);
    return r;
}

static NtNodeId parent_node(NtScene *s, Model *m, const Element *e)
{
    (void)s;
    const Element *p = scene_element(m, e->parent);
    return p ? p->node : (NtNodeId){0};
}

static NtResult property_value(NtScene *s, NtNodeId node, const NtSceneField *f, const NtJson *j, uint32_t token,
                               NtPropertyAssignment *out, char **owned)
{
    size_t count;
    if (nt_tree_property_count(s->tree, node, &count)) return NT_RESULT_INVALID_ARGUMENT;
    NtPropertyInfo info = {0};
    bool found = false;
    for (size_t i = 0; i < count && !found; i++)
        if (!nt_tree_property_at(s->tree, node, i, &info) && info.id == f->property && info.writable) found = true;
    if (!found) return NT_RESULT_INVALID_ARGUMENT;
    const NtJsonToken *t = nt_json_token(j, token);
    NtValue v = {.kind = info.kind, .as = {0}};
    switch (info.kind) {
    case NT_VALUE_BOOL:
        if (t->type != NT_JSON_TRUE && t->type != NT_JSON_FALSE) return NT_RESULT_INVALID_ARGUMENT;
        v.as.flag = t->type == NT_JSON_TRUE;
        break;
    case NT_VALUE_I64:
        if (t->type != NT_JSON_NUMBER || t->number != (double)(int64_t)t->number) return NT_RESULT_INVALID_ARGUMENT;
        v.as.i64 = (int64_t)t->number;
        break;
    case NT_VALUE_U64:
        /* write_value writes "none", the largest number, as -1; older snapshots hold it as 2 to the 64th. */
        if (t->type == NT_JSON_NUMBER && (t->number == -1.0 || t->number == 18446744073709551616.0)) {
            v.as.u64 = UINT64_MAX;
            break;
        }
        if (t->type != NT_JSON_NUMBER || t->number < 0 || t->number >= 18446744073709551616.0 ||
            t->number != (double)(uint64_t)t->number) return NT_RESULT_INVALID_ARGUMENT;
        v.as.u64 = (uint64_t)t->number;
        break;
    case NT_VALUE_REAL:
        if (t->type != NT_JSON_NUMBER) return NT_RESULT_INVALID_ARGUMENT;
        v.as.real = t->number;
        break;
    case NT_VALUE_RGBA:
        if (!color_of(j, token, &v.as.rgba)) return NT_RESULT_INVALID_ARGUMENT;
        break;
    case NT_VALUE_TEXT: {
        const size_t cap = t->end - t->start + 1;
        char *text = (char *)nt_heap_alloc(&s->allocator, cap);
        size_t n;
        if (!text || nt_json_string(j, token, text, cap, &n)) { nt_heap_free(&s->allocator, text); return NT_RESULT_INVALID_ARGUMENT; }
        *owned = text;
        v.as.text = (NtByteView){text, n};
        break;
    }
    }
    *out = (NtPropertyAssignment){.property = {.node = node, .id = f->property}, .value = v};
    return NT_RESULT_OK;
}

/* When only property-backed fields changed, collect their writes. */
static bool property_only(NtScene *s, const OpEntry *op, Element *e, const char *resolved,
                          NtPropertyAssignment **list, size_t *count, char ***texts)
{
    if (!e->realized || e->fresh || !node_alive(s, e->node)) return false;
    NtJson *before, *after;
    if (parse(s, (NtByteView){e->realized, strlen(e->realized)}, &before)) return false;
    if (parse(s, (NtByteView){resolved, strlen(resolved)}, &after)) { nt_json_destroy(before); return false; }
    bool ok = nt_json_token(before, 0)->count == nt_json_token(after, 0)->count;
    size_t added = 0;
    for (uint32_t key = nt_json_first(after, 0); ok && key != NT_JSON_NONE; key = nt_json_after(after, 0, key)) {
        char name[96];
        nt_json_string(after, key, name, sizeof name, NULL);
        const uint32_t old = nt_json_field(before, 0, name);
        if (old == NT_JSON_NONE) { ok = false; break; }
        const NtByteView a = nt_json_span(before, old), b = nt_json_span(after, key + 1);
        if (a.count == b.count && !memcmp(a.data, b.data, a.count)) continue;
        const NtSceneField *f = table_find(op->op.fields, op->op.field_count, name);
        if (!f || !f->property) { ok = false; break; }
        NtPropertyAssignment *grown = (NtPropertyAssignment *)nt_heap_resize(&s->allocator, *list, (*count + 1) * sizeof **list);
        char **text_grown = (char **)nt_heap_resize(&s->allocator, *texts, (*count + 1) * sizeof **texts);
        if (grown) *list = grown;
        if (text_grown) *texts = text_grown;
        if (!grown || !text_grown) { ok = false; break; }
        (*texts)[*count] = NULL;
        if (property_value(s, e->node, f, after, key + 1, &(*list)[*count], &(*texts)[*count])) { ok = false; break; }
        (*count)++;
        added++;
    }
    nt_json_destroy(before);
    nt_json_destroy(after);
    if (!ok) {
        for (size_t i = *count - added; i < *count; i++) nt_heap_free(&s->allocator, (*texts)[i]);
        *count -= added;
    }
    return ok;
}

static void write_value(NtJsonWriter *w, NtValue v)
{
    char text[16];
    switch (v.kind) {
    case NT_VALUE_BOOL: nt_json_write_bool(w, v.as.flag); break;
    case NT_VALUE_I64: nt_json_write_number(w, (double)v.as.i64); break;
    case NT_VALUE_U64: nt_json_write_number(w, v.as.u64 == UINT64_MAX ? -1.0 : (double)v.as.u64); break;
    case NT_VALUE_REAL: nt_json_write_number(w, v.as.real); break;
    case NT_VALUE_TEXT: nt_json_write_string(w, v.as.text); break;
    case NT_VALUE_RGBA:
        snprintf(text, sizeof text, "#%02x%02x%02x%02x", v.as.rgba.red, v.as.rgba.green, v.as.rgba.blue, v.as.rgba.alpha);
        nt_json_write_text(w, text);
        break;
    }
}

/* A property-backed field writes only when its resolved value changes:
 * otherwise the node keeps what input made of it, and the op is handed the
 * live value, so updating other fields keeps the state. */
static char *keep_live(NtScene *s, const OpEntry *op, const Element *e, const char *resolved)
{
    if (e->fresh || !e->realized || !node_alive(s, e->node)) return NULL;
    bool any = false;
    for (size_t i = 0; i < op->op.field_count && !any; i++) any = op->op.fields[i].property != 0;
    NtJson *before, *after;
    if (!any || parse(s, (NtByteView){e->realized, strlen(e->realized)}, &before)) return NULL;
    if (parse(s, (NtByteView){resolved, strlen(resolved)}, &after)) { nt_json_destroy(before); return NULL; }
    NtJsonWriter *w = NULL;
    char *out = NULL;
    bool changed = false;
    if (!nt_json_writer_create(nt_allocator_arg(&s->allocator), 0, &w)) {
        nt_json_write_begin(w, '{');
        for (size_t i = 0; i < op->op.field_count; i++) {
            const NtSceneField *f = &op->op.fields[i];
            const uint32_t a = nt_json_field(before, 0, f->name), b = nt_json_field(after, 0, f->name);
            NtValue v;
            if (!f->property || (a == NT_JSON_NONE) != (b == NT_JSON_NONE)) continue;
            if (a != NT_JSON_NONE) {
                const NtByteView x = nt_json_span(before, a), y = nt_json_span(after, b);
                if (x.count != y.count || memcmp(x.data, y.data, x.count)) continue;
            }
            if (nt_tree_property_get(s->tree, (NtPropertyRef){.node = e->node, .id = f->property}, &v)) continue;
            nt_json_write_key(w, f->name);
            write_value(w, v);
            changed = true;
        }
        for (uint32_t key = nt_json_first(after, 0); key != NT_JSON_NONE; key = nt_json_after(after, 0, key)) {
            char name[96];
            nt_json_string(after, key, name, sizeof name, NULL);
            const NtSceneField *f = table_find(op->op.fields, op->op.field_count, name);
            const uint32_t a = nt_json_field(before, 0, name);
            if (f && f->property && a != NT_JSON_NONE) {
                const NtByteView x = nt_json_span(before, a), y = nt_json_span(after, key + 1);
                NtValue v;
                if (x.count == y.count && !memcmp(x.data, y.data, x.count) &&
                    !nt_tree_property_get(s->tree, (NtPropertyRef){.node = e->node, .id = f->property}, &v)) continue;
            }
            nt_json_write_key(w, name);
            nt_json_write_raw(w, nt_json_span(after, key + 1));
        }
        nt_json_write_end(w);
        const NtByteView v = nt_json_writer_view(w);
        if (changed && !nt_json_writer_status(w)) out = nt_heap_strndup(&s->allocator, v.data, v.count);
        nt_json_writer_destroy(w);
    }
    nt_json_destroy(before);
    nt_json_destroy(after);
    return out;
}

static NtResult realize_parts(NtScene *s, Model *m, Element *e, const char *resolved);

static NtResult realize(NtScene *s, Model *m, Element *e, const char *resolved)
{
    own_begin(s);
    const NtResult r = realize_parts(s, m, e, resolved);
    own_end(s);
    return r;
}

static NtResult realize_parts(NtScene *s, Model *m, Element *e, const char *resolved)
{
    const OpEntry *op = find_op(s, e->op);
    NtJson *json;
    char *kept = keep_live(s, op, e, resolved);
    NtResult r = parse(s, kept ? (NtByteView){kept, strlen(kept)} : (NtByteView){resolved, strlen(resolved)}, &json);
    nt_heap_free(&s->allocator, kept);
    if (r) return r;
    char at[SCENE_ERROR_BYTES];
    snprintf(at, sizeof at, "element %s", e->id);
    NtSceneArgs args = {s, json, 0, op->op.fields, op->op.field_count, NULL, 0, 0, false};
    Instances made = {NULL, 0};
    NtSceneContext context = {s, m, at, e, parent_node(s, m, e), &args, false, &made, NULL, false};
    if (e->fresh) e->node = (NtNodeId){0};
    const NtNodeId before = e->node;
    use_op(s, op);
    r = op->op.apply(&context, &args, op->op.user);
    if (!r && (e->fresh || !node_alive(s, e->node))) r = scene_fail(s, at, "Element op did not bind a node");
    NtMountOptions mount;
    if (!r && same_node(before, e->node) && !nt_tree_mount_options(s->tree, e->node, &mount)) {
        /* An updated node takes changed mount fields in place; absent ones keep the op's default. */
        mount.enabled = nt_scene_bool(nt_scene_get(&args, "enabled"));
        if (nt_scene_present(nt_scene_get(&args, "focusable"))) mount.focusable = nt_scene_bool(nt_scene_get(&args, "focusable"));
        if (nt_scene_present(nt_scene_get(&args, "hitTestable"))) mount.hit_testable = nt_scene_bool(nt_scene_get(&args, "hitTestable"));
        if (nt_tree_set_mount_options(s->tree, e->node, mount)) r = scene_fail(s, at, "Mount options rejected");
    }
    if (!r) {
        /* The paint hook follows the node. */
        char hook[96] = "";
        uint32_t params = NT_JSON_NONE;
        const NtSceneArg h = nt_scene_get(&args, "paintHook");
        if (nt_scene_present(h)) callback_name(json, h.token, hook, sizeof hook, &params);
        const NtSceneCallback *cb = hook[0] ? use_callback(s, hook) : NULL;
        NtPaintHook installed = cb ? cb->paint : (NtPaintHook){0};
        const NtSceneArg material = nt_scene_get(&args, "material");
        if (hook[0] && !cb) r = scene_fail(s, at, "Paint hook is no longer registered");
        else if (hook[0] && nt_scene_present(material)) r = scene_fail(s, at, "An element has a paint hook or a material, not both");
        else if (cb && cb->make && instantiate(s, &made, &args, cb, json, params, &installed.user))
            r = scene_fail(s, at, "Paint hook rejected its parameters");
        else if (nt_scene_present(material)) {
            if (!(r = scene_material_hook(&context, material, &installed))) r = nt_tree_set_paint_hook(s->tree, e->node, &installed);
        } else if (cb || s->tree->nodes[e->node.slot].hooked || !s->tree->nodes[e->node.slot].closed) {
            /* Setting a hook, or none, paints every node. A closed node's setter has named what it changed, so one
             * without a hook to take off is left at that. */
            r = nt_tree_set_paint_hook(s->tree, e->node, cb ? &installed : NULL);
        }
        if (r) scene_fail(s, at, "Paint hook rejected");
        else {
            nt_heap_free(&s->allocator, e->hook);
            e->hook = hook[0] ? dup(s, hook) : NULL;
        }
    }
    if (!r) r = args_read(s, &args, at);
    if (!r) {
        scene_instances_drop(s, &e->instances);
        e->instances = made;
    } else scene_instances_drop(s, &made);
    if (r) scene_fail(s, at, "Element rejected its options");
    args_release(&args);
    nt_json_destroy(json);
    return r;
}

/* The live values of an element's property-backed fields, as an object. */
static char *live_props(NtScene *s, const OpEntry *op, NtNodeId node)
{
    NtJsonWriter *w;
    if (!op || nt_json_writer_create(nt_allocator_arg(&s->allocator), 0, &w)) return NULL;
    nt_json_write_begin(w, '{');
    for (size_t i = 0; i < op->op.field_count; i++) {
        NtValue v;
        const NtSceneField *f = &op->op.fields[i];
        if (!f->property || nt_tree_property_get(s->tree, (NtPropertyRef){.node = node, .id = f->property}, &v)) continue;
        nt_json_write_key(w, f->name);
        write_value(w, v);
    }
    nt_json_write_end(w);
    const NtByteView v = nt_json_writer_view(w);
    char *out = nt_json_writer_status(w) ? NULL : nt_heap_strndup(&s->allocator, v.data, v.count);
    nt_json_writer_destroy(w);
    return out;
}

static void put_props(NtScene *s, const OpEntry *op, NtNodeId node, const char *props)
{
    NtJson *j;
    if (!op || !props || parse(s, (NtByteView){props, strlen(props)}, &j)) return;
    for (uint32_t key = nt_json_first(j, 0); key != NT_JSON_NONE; key = nt_json_after(j, 0, key)) {
        char name[96];
        nt_json_string(j, key, name, sizeof name, NULL);
        const NtSceneField *f = table_find(op->op.fields, op->op.field_count, name);
        NtPropertyAssignment a;
        char *owned = NULL;
        if (f && f->property && !property_value(s, node, f, j, key + 1, &a, &owned)) nt_tree_properties_apply(s->tree, &a, 1);
        nt_heap_free(&s->allocator, owned);
    }
    nt_json_destroy(j);
}

/* Bring the tree in line with a trial model. On failure the caller restores
 * the committed model with restore(). */
static NtResult sync(NtScene *s, Model *m)
{
    NtPropertyAssignment *list = NULL;
    char **texts = NULL;
    size_t count = 0;
    NtResult r = NT_RESULT_OK;
    const bool styled = scene_styles_any(s, m);
    bool realized = false;
    for (size_t i = 0; i < m->element_count && !r; i++) {
        Element *e = m->elements[i];
        if (!e->fresh && !node_alive(s, e->node)) e->fresh = true;
        if (!e->dirty && !e->dynamic && !e->fresh && !styled) continue;
        char *resolved = NULL;
        if ((r = element_resolve(s, m, e, &resolved))) break;
        const bool same = e->realized && !strcmp(e->realized, resolved) && !e->fresh;
        if (!same) {
            e->attempted = true;
            realized = true;
            const OpEntry *op = find_op(s, e->op);
            if (!e->live_before && !e->fresh && node_alive(s, e->node)) e->live_before = live_props(s, op, e->node);
            if (!property_only(s, op, e, resolved, &list, &count, &texts)) r = realize(s, m, e, resolved);
        }
        if (!r) {
            nt_heap_free(&s->allocator, e->realized);
            e->realized = resolved;
            e->dirty = false;
        } else nt_heap_free(&s->allocator, resolved);
    }
    if (!r && count && nt_tree_properties_apply(s->tree, list, count)) r = scene_fail(s, "$", "Element property write rejected");
    for (size_t i = 0; i < count; i++) nt_heap_free(&s->allocator, texts[i]);
    nt_heap_free(&s->allocator, texts);
    nt_heap_free(&s->allocator, list);
    /* Style selectors read node state: settle once more after property writes. */
    if (!r && styled && (count || realized) && !s->resettling) {
        s->resettling = true;
        r = sync(s, m);
        s->resettling = false;
    }
    return r;
}

/* Remove nodes of committed elements the trial no longer has. */
static void remove_missing(NtScene *s, const Model *committed, const Model *trial)
{
    for (size_t i = 0; i < committed->element_count; i++) {
        const Element *e = committed->elements[i];
        const Element *kept = scene_element(trial, e->id);
        if (kept && same_node(kept->node, e->node)) continue;
        if (!kept && e->parent && !scene_element(trial, e->parent) && scene_element(committed, e->parent)) continue;
        if (node_alive(s, e->node)) nt_tree_remove(s->tree, e->node);
    }
}

/* Put the tree back to the committed model after a failed sync. */
static void restore_tree(NtScene *s, Model *committed, Model *trial)
{
    /* Nodes only the trial created go first. */
    for (size_t i = 0; i < trial->element_count; i++) {
        const Element *e = trial->elements[i];
        const Element *was = scene_element(committed, e->id);
        if ((!was || !same_node(was->node, e->node)) && node_alive(s, e->node)) nt_tree_remove(s->tree, e->node);
    }
    for (size_t i = 0; i < committed->element_count; i++) {
        Element *e = committed->elements[i];
        const Element *t = scene_element(trial, e->id);
        const bool touched = !t || t->attempted || !same_node(t->node, e->node);
        if (!node_alive(s, e->node)) e->fresh = true;
        /* Input-made state the trial overwrote comes back first. */
        if (t && t->live_before && !e->fresh) put_props(s, find_op(s, e->op), e->node, t->live_before);
        if ((touched || e->fresh) && e->realized) {
            char *copy = dup(s, e->realized);
            if (copy) {
                if (realize(s, committed, e, copy)) e->fresh = true;
                nt_heap_free(&s->allocator, copy);
            }
        }
    }
}

/* A reset trial realizes into a new tree, which replaces the old one only
 * on success, so the scene comes back exactly as a fresh one. */
static void commit_focus(NtScene *s, Model *trial)
{
    if (!trial->focus[0]) return;
    memcpy(s->focus, trial->focus, sizeof s->focus);
    trial->focus[0] = 0;
}

static NtResult finish_fresh(NtScene *s, Model *trial)
{
    NtTree *old = s->tree, *tree = NULL;
    NtResult r = nt_tree_create(nt_allocator_arg(&s->allocator), &tree);
    if (!r) {
        s->tree = tree;
        for (size_t i = 0; i < trial->element_count; i++) trial->elements[i]->fresh = true;
        r = scene_styles_tick(s, trial);
        if (!r) r = sync(s, trial);
    }
    if (r) {
        s->tree = old;
        nt_tree_destroy(tree);
        if (!s->error[0]) scene_fail(s, "$", "Transaction failed");
        scene_model_destroy(s, trial);
        s->trial = NULL;
        return r;
    }
    trial->fresh_tree = false;
    nt_tree_destroy(old);
    s->host_name_count = 0;
    s->focus[0] = 0;
    commit_focus(s, trial);
    scene_model_destroy(s, s->model);
    s->model = trial;
    s->trial = NULL;
    return NT_RESULT_OK;
}

/* What is kept for a hidden part can be something the part refuses once it
 * is made. The change that shows the part then fails, with the reason, and
 * the next one that shows it leaves that out. */
static void kept_refused(NtScene *s)
{
    for (size_t i = 0; i < s->model->kept_count; i++) {
        char at[SCENE_ID_BYTES + 16];
        const int n = snprintf(at, sizeof at, "element %s", s->model->kept[i].id);
        if (!strncmp(s->error, at, (size_t)n) && (s->error[n] == ':' || s->error[n] == '.')) s->model->kept[i].refused = true;
    }
}

/* Commit or roll back a trial. */
static NtResult finish(NtScene *s, Model *trial, NtResult r)
{
    if (!r) r = kept_settle(s, trial);
    if (!r && trial->fresh_tree) return finish_fresh(s, trial);
    char saved[SCENE_ERROR_BYTES];
    if (!r) r = scene_styles_tick(s, trial);
    const bool commands = r == NT_RESULT_OK;
    if (!r) r = sync(s, trial);
    if (r) {
        memcpy(saved, s->error, sizeof saved);
        if (commands) restore_tree(s, s->model, trial);
        memcpy(s->error, saved, sizeof saved);
        if (!s->error[0]) scene_fail(s, "$", "Transaction failed");
        kept_refused(s);
        scene_model_destroy(s, trial);
        s->trial = NULL;
        return r;
    }
    remove_missing(s, s->model, trial);
    commit_focus(s, trial);
    scene_model_destroy(s, s->model);
    s->model = trial;
    s->trial = NULL;
    return NT_RESULT_OK;
}

static NtResult begin(NtScene *s, Model **trial)
{
    s->error[0] = 0;
    if (s->trial) return NT_RESULT_WRONG_PHASE;
    const NtResult r = scene_model_clone(s, s->model, trial);
    if (r) return scene_fail(s, "$", "Allocation failed"), r;
    s->trial = *trial;
    s->deferred = false;
    s->dirty_values = false;
    return NT_RESULT_OK;
}

NtResult nt_scene_command(NtScene *scene, NtByteView text)
{
    if (!scene || (!text.data && text.count)) return NT_RESULT_INVALID_ARGUMENT;
    Model *t;
    NtResult r = begin(scene, &t);
    if (r) return r;
    NtJson *j;
    NtJsonError error;
    if ((r = nt_json_parse(nt_allocator_arg(&scene->allocator), text, &scene->options.json, &j, &error))) {
        char message[160];
        snprintf(message, sizeof message, "%s at byte %zu", error.message, error.offset);
        scene_fail(scene, "$", message);
        return finish(scene, t, r);
    }
    if (nt_json_token(j, 0)->type == NT_JSON_ARRAY) {
        uint32_t k = 0;
        for (uint32_t item = nt_json_first(j, 0); item != NT_JSON_NONE && !r; item = nt_json_after(j, 0, item), k++) {
            char at[32];
            snprintf(at, sizeof at, "$[%u]", k);
            r = scene_run(scene, t, j, item, at, false);
        }
    } else r = scene_run(scene, t, j, 0, "$", false);
    nt_json_destroy(j);
    r = finish(scene, t, r);
    /* Input and time commands run once their transaction has committed. */
    const size_t pending = scene->input_count;
    char refused[SCENE_ERROR_BYTES] = "";
    scene->input_count = 0;
    for (size_t i = 0; !r && i < pending; i++) {
        SceneInput *in = &scene->inputs[i];
        if (in->time) {
            r = nt_scene_advance(scene, in->now, in->motion);
            if (!r) scene_note(refused, scene->error);
            continue;
        }
        NtDispatchResult routed;
        NtByteView text = {in->text, in->text_bytes};
        in->event.at = scene->model->time;
        if (in->event.kind == NT_EVENT_TEXT || in->event.kind == NT_EVENT_PASTE) {
            in->event.data.text = text;
            text = (NtByteView){0};
        }
        r = nt_scene_dispatch(scene, &in->event, text, NULL, &routed);
        if (r && !scene->error[0]) scene_fail(scene, "$", "The input was refused");
    }
    if (refused[0]) {
        if (!r) scene->error[0] = 0;
        scene_note(scene->error, refused);
    }
    return r;
}

/* ---- clock, input ---- */

/* floor(((us + 1) * hz - 1) / 1e6), by whole seconds so that no product
 * outgrows 64 bits: the step the time us falls in. */
static uint64_t step_at(const NtScene *s, uint64_t us)
{
    const uint64_t hz = s->options.steps_per_second, seconds = (us + 1) / 1000000, rest = (us + 1) % 1000000;
    return rest ? seconds * hz + (rest * hz - 1) / 1000000 : seconds * hz - 1;
}

/* floor(step * 1e6 / hz): the time step runs at. */
static uint64_t step_time(const NtScene *s, uint64_t step)
{
    const uint64_t hz = s->options.steps_per_second;
    return step / hz * 1000000 + step % hz * 1000000 / hz;
}

/* How many of the steps after this one, up to desired, would find nothing to
 * do: no command is due and no rule can change before the last of them. */
static uint64_t quiet_steps(const NtScene *s, const Model *m, uint64_t desired)
{
    uint64_t next = s->next_change;
    for (uint32_t i = 0; i < s->options.schedules; i++)
        if (m->pending[i].used && m->pending[i].at_us < next) next = m->pending[i].at_us;
    if (next <= m->time) return 0;
    if (next > SCENE_LAST_US) return desired - m->step;
    const uint64_t last = step_at(s, next - 1);
    return (last < desired ? last : desired) - m->step;
}

/* An advance made of chunks commits after each of them. The commits in a
 * quiet stretch can be one, when no element or style guard follows the time. */
static bool still(const NtScene *s, const Model *m)
{
    for (size_t i = 0; i < m->element_count; i++) if (m->elements[i]->dynamic || m->elements[i]->dirty) return false;
    for (uint32_t i = 0; i < s->options.style_rules; i++) if (m->styles[i].used && nt_expression_moves(m->styles[i].guard)) return false;
    return true;
}

/* With no value or component work to commit, advancing changes just the
 * clock. A node removed directly from the borrowed tree still needs sync. */
static bool clock_only(NtScene *scene)
{
    Model *model = scene->model;
    if (scene_styles_any(scene, model)) return false;
    for (uint32_t i = 0; i < scene->options.triggers; ++i)
        if (model->triggers[i].used) return false;
    for (uint32_t i = 0; i < scene->options.schedules; ++i)
        if (model->pending[i].used) return false;
    for (size_t i = 0; i < model->element_count; ++i) {
        const Element *element = model->elements[i];
        if (element->dynamic || element->dirty || element->fresh || !node_alive(scene, element->node))
            return false;
    }
    return true;
}

/* The result of an advance, with the due commands it dropped on the way. */
static NtResult told(NtScene *s, const char *refused, NtResult r)
{
    scene_note(s->error, refused);
    return r;
}

NtResult nt_scene_advance(NtScene *scene, NtTimeUs now, NtMotionPolicy motion)
{
    if (!scene || (motion != NT_MOTION_FULL && motion != NT_MOTION_REDUCED)) return NT_RESULT_INVALID_ARGUMENT;
    if (now < scene->model->time) {
        scene->error[0] = 0;
        scene_fail(scene, "$", "Time must be monotonic; restore a snapshot to seek backward");
        return NT_RESULT_OUT_OF_RANGE;
    }
    if (now > SCENE_LAST_US) return NT_RESULT_OUT_OF_RANGE;
    const uint64_t desired = step_at(scene, now);
    if (!scene->trial && clock_only(scene)) {
        scene->error[0] = 0;
        scene->motion = motion;
        scene->model->time = now;
        scene->model->step = desired;
        if (nt_tree_tick(scene->tree, now, motion))
            return scene_fail(scene, "$", "Tree tick failed"), NT_RESULT_CALLBACK_FAILED;
        return NT_RESULT_OK;
    }
    const uint32_t chunk = scene->options.advance_chunk_steps;
    bool committed = false;
    char refused[SCENE_ERROR_BYTES] = "";
    scene->careful = false;
    for (;;) {
        Model *t;
        scene->due_ran = false;
        scene->refused[0] = 0;
        NtResult r = begin(scene, &t);
        if (r) scene_note(scene->error, refused);
        if (r) return r;
        uint64_t budget = chunk ? chunk : UINT64_MAX;
        while (!r && t->step < desired && budget) {
            t->step++;
            budget--;
            t->time = step_time(scene, t->step);
            r = scene_run_scheduled(scene, t);
            if (!r) r = scene_values_tick(scene, t);
            if (r) break;
            uint64_t quiet = quiet_steps(scene, t, desired);
            if (quiet > budget) {
                quiet = committed && still(scene, t) ? budget + (quiet - budget) / chunk * chunk : budget;
                budget = 0;
            } else budget -= quiet;
            t->step += quiet;
            t->time = step_time(scene, t->step);
        }
        const bool done = t->step >= desired;
        if (!r && done) {
            t->time = now;
            r = scene_values_tick(scene, t);
        }
        scene->motion = motion;
        r = finish(scene, t, r);
        if (r && scene->due_ran && !scene->careful && r != NT_RESULT_ALLOCATION_FAILED) {
            /* A due command may be what failed: run these steps again and
             * drop the ones that are refused. */
            scene->careful = true;
            continue;
        }
        if (r) {
            /* Chunks committed before the failure stand. */
            if (committed) {
                char saved[SCENE_ERROR_BYTES];
                memcpy(saved, scene->error, sizeof saved);
                nt_tree_tick(scene->tree, scene->model->time, motion);
                memcpy(scene->error, saved, sizeof saved);
            }
            return told(scene, refused, r);
        }
        scene_note(refused, scene->refused);
        scene->careful = false;
        committed = true;
        if (done) break;
    }
    if (nt_tree_tick(scene->tree, now, motion)) return scene_fail(scene, "$", "Tree tick failed"), told(scene, refused, NT_RESULT_CALLBACK_FAILED);
    return told(scene, refused, NT_RESULT_OK);
}

NtTimeUs nt_scene_time(const NtScene *scene) { return scene ? scene->model->time : 0; }

/* Focus an element: its node, or, when that node takes no focus, the first
 * node inside it that does (the input row of a prompt with a look). */
static NtResult focus_element(NtTree *tree, NtNodeId node)
{
    if (!nt_tree_set_focus(tree, node)) return NT_RESULT_OK;
    if (!node.tree) return NT_RESULT_INVALID_ARGUMENT;
    for (uint32_t slot = nt_tree_preorder(tree, node.slot, node.slot, true); slot != NT_NO_SLOT;
         slot = nt_tree_preorder(tree, node.slot, slot, true))
        if (!nt_tree_set_focus(tree, nt_node_ref(tree, slot))) return NT_RESULT_OK;
    return NT_RESULT_INVALID_ARGUMENT;
}

NtResult nt_scene_render(NtScene *scene, NtCellSize size, const NtFrame **out)
{
    if (!scene || !out) return NT_RESULT_INVALID_ARGUMENT;
    /* Nothing changed since the last frame: it is still the scene's frame, so it is not painted again. A scene with
     * operation or callback from outside the stock set in use is painted every time, as it always was. */
    if (scene->tree->parts != scene->own_parts) scene->foreign = true;
    if (!scene->focus[0] && !scene->foreign && nt_tree_current(scene->tree, size)) {
        *out = nt_tree_frame(scene->tree);
        return NT_RESULT_OK;
    }
    /* Painted whole: an invalidation that names one node says nothing about the others such a scene may have changed. */
    if (scene->foreign) nt_tree_dirty(scene->tree, NT_INVALIDATE_PAINT);
    NtResult r = nt_tree_publish(scene->tree, size);
    if (!r && scene->focus[0]) {
        /* A restored focus needs published geometry, then a repaint. */
        const Element *e = scene_element(scene->model, scene->focus);
        scene->focus[0] = 0;
        if (e && !focus_element(scene->tree, e->node)) r = nt_tree_publish(scene->tree, size);
    }
    if (!r) *out = nt_tree_frame(scene->tree);
    return r;
}

static const char *control_name(NtControlEventKind kind)
{
    static const char *const names[] = {"activated", "item-changed", "checkbox-changed", "choice-changed",
                                        "scroll-changed", "editor-changed", "editor-submitted"};
    return (size_t)kind < sizeof names / sizeof *names ? names[kind] : "control";
}

NtResult nt_scene_dispatch(NtScene *scene, const NtEvent *event, NtByteView key_text,
                           const NtDispatchPolicy *policy, NtDispatchResult *out)
{
    if (!scene || !event) return NT_RESULT_INVALID_ARGUMENT;
    NtResult r = nt_tree_dispatch(scene->tree, event, key_text, policy, out);
    if (r) return r;
    Model *t;
    if ((r = begin(scene, &t))) return r;
    NtEventIntentView view;
    while (!r && nt_tree_peek_event_intent(scene->tree, &view)) {
        const Element *owner = NULL;
        for (size_t i = 0; i < t->element_count; i++)
            if (same_node(t->elements[i]->node, view.intent.source)) owner = t->elements[i];
        const char *host = NULL;
        for (size_t i = 0; !owner && i < scene->host_name_count; i++)
            if (same_node(scene->host_names[i].node, view.intent.source)) host = scene->host_names[i].name;
        char path[SCENE_EVENT_BYTES], what[48], payload[96];
        double value = 0;
        NtControlEvent control;
        if (view.intent.kind == NT_INTENT_CONTROL && !nt_control_event_decode(view.intent, &control)) {
            snprintf(what, sizeof what, "%s", control_name(control.kind));
            value = (double)control.value;
        } else snprintf(what, sizeof what, "intent-%08x", (unsigned)view.intent.kind);
        if (owner) snprintf(path, sizeof path, "/element/%s/%s", owner->id, what);
        else if (host) snprintf(path, sizeof path, "/host/%s/%s", host, what);
        else snprintf(path, sizeof path, "/host/node/%s", what);
        NtJson *node = NULL;
        if (!owner && !host) {
            snprintf(payload, sizeof payload, "{\"slot\":%u,\"generation\":%u}", (unsigned)view.intent.source.slot,
                     (unsigned)view.intent.source.generation);
            r = parse(scene, (NtByteView){payload, strlen(payload)}, &node);
        }
        scene->deferred = true;
        if (!r) r = scene_intent_emit(scene, t, path, value, node, 0);
        scene->deferred = false;
        nt_json_destroy(node);
        nt_tree_pop_intent(scene->tree);
    }
    /* Component output becomes events of the same transaction. */
    for (size_t i = 0; !r && i < t->element_count; i++) {
        Element *e = t->elements[i];
        const OpEntry *op = find_op(scene, e->op);
        if (!op || !op->op.collect || e->fresh || !node_alive(scene, e->node)) continue;
        char at[SCENE_ERROR_BYTES];
        snprintf(at, sizeof at, "element %s", e->id);
        NtSceneContext context = {scene, t, at, e, parent_node(scene, t, e), NULL, false, NULL, NULL, false};
        scene->deferred = true;
        r = op->op.collect(&context, NULL, op->op.user);
        scene->deferred = false;
    }
    if (!r) r = scene_values_tick(scene, t);
    return finish(scene, t, r);
}

NtResult nt_scene_context_emit(NtSceneContext *c, const char *what, double value, NtByteView payload)
{
    if (!c || !c->element || !what || !what[0] || (!payload.data && payload.count)) return NT_RESULT_INVALID_ARGUMENT;
    char path[SCENE_EVENT_BYTES];
    snprintf(path, sizeof path, "/element/%s/%s", c->element->id, what);
    NtJson *json = NULL;
    if (payload.count && parse(c->scene, payload, &json)) return nt_scene_context_fail(c, NULL, "Event payload is not JSON");
    const NtResult r = scene_intent_emit(c->scene, c->model, path, value, json, 0);
    nt_json_destroy(json);
    return r;
}

/* Run one command on a throwaway copy, realizing it, then put the tree back. */
NtResult scene_probe(NtScene *s, Model *m, const NtJson *j, uint32_t token, const char *at)
{
    Model *p;
    NtResult r = scene_model_clone(s, m, &p);
    if (r) return r;
    const bool deferred = s->deferred, dirty = s->dirty_values;
    s->deferred = false;
    r = scene_run(s, p, j, token, at, true);
    s->deferred = deferred;
    s->dirty_values = dirty;
    if (!r) {
        r = sync(s, p);
        restore_tree(s, s->model, p);
    }
    scene_model_destroy(s, p);
    return r;
}

/* A value bound to an element field must be a valid value of that field. */
NtResult scene_validate_binding(NtScene *s, Model *m, const char *element, const char *field, uint32_t slot,
                                const char *at)
{
    const Element *e = scene_element(m, element);
    const OpEntry *op = e ? find_op(s, e->op) : NULL;
    const NtSceneField *f = op ? table_find(op->op.fields, op->op.field_count, field) : NULL;
    if (!f) return scene_fail(s, at, "Binding names no element field");
    NtJsonWriter *w = s->scratch;
    nt_json_writer_reset(w);
    nt_store_write(m->store, slot, w);
    NtJson *value;
    if (parse(s, nt_json_writer_view(w), &value)) return scene_fail(s, at, "Bound value rejected");
    Validate v = {s, m, false, false};
    NtSceneField plain = *f;
    plain.flags &= ~(uint32_t)NT_SCENE_DYNAMIC;
    const NtResult r = validate_field(&v, &plain, value, 0, at);
    nt_json_destroy(value);
    return r;
}

/* Write a bound value into its element's authored field. */
NtResult scene_bind_write(NtScene *s, Model *m, uint32_t slot)
{
    if (slot >= m->meta_count || !m->meta[slot].bind_element) return NT_RESULT_OK;
    const ValueMeta *meta = &m->meta[slot];
    NtResult r = scene_validate_binding(s, m, meta->bind_element, meta->bind_field, slot, nt_store_path(m->store, slot));
    if (r) return r;
    Element *e = scene_element(m, meta->bind_element);
    NtJsonWriter *w;
    if ((r = nt_json_writer_create(nt_allocator_arg(&s->allocator), 0, &w))) return r;
    nt_json_write_begin(w, '{');
    for (uint32_t key = nt_json_first(e->args, 0); key != NT_JSON_NONE; key = nt_json_after(e->args, 0, key)) {
        if (nt_json_string_equal(e->args, key, meta->bind_field)) continue;
        char name[96];
        nt_json_string(e->args, key, name, sizeof name, NULL);
        nt_json_write_key(w, name);
        nt_json_write_raw(w, nt_json_span(e->args, key + 1));
    }
    nt_json_write_key(w, meta->bind_field);
    nt_store_write(m->store, slot, w);
    nt_json_write_end(w);
    NtJson *merged = NULL;
    r = nt_json_writer_status(w);
    if (!r) r = parse(s, nt_json_writer_view(w), &merged);
    nt_json_writer_destroy(w);
    if (r) return scene_fail(s, nt_store_path(m->store, slot), "Bound value rejected");
    nt_json_destroy(e->args);
    e->args = merged;
    e->dirty = true;
    e->authored_us = m->time;
    return NT_RESULT_OK;
}

static Model *current(NtScene *s) { return s->eval ? s->eval : s->trial ? s->trial : s->model; }

static const char *const property_names[] = {"", "text", "value", "checked", "selected", "offset", "foreground", "background"};

/* ---- motion leaves ----
 * {"track": {"keys": [{"atUs", "value", "easing"}...], "repeat", "startUs"}}
 * is a keyframe track over scene time: 1 to 64 keys in strictly ascending
 * atUs, each easing shaping the segment that starts at its key. Before the
 * first key the track holds its value; "repeat" (once, loop, ping-pong)
 * says what follows the last. startUs is the scene time the keys count from.
 * {"wave": {"shape", "periodUs", "min", "max", "phase", "startUs"}} is an
 * oscillator between min and max, starting at min for phase zero (phase is
 * in turns): sine, triangle, saw (rising) or square. Both are numeric
 * leaves, so any number a document holds can move without a callback. */
enum { TRACK_KEYS = 64 };

static bool member_bounded(const NtJson *j, uint32_t object, const char *name, double fallback, double limit, double *out)
{
    const uint32_t at = nt_json_field(j, object, name);
    if (at == NT_JSON_NONE) { *out = fallback; return true; }
    const NtJsonToken *t = nt_json_token(j, at);
    if (t->type != NT_JSON_NUMBER || !(t->number >= -limit && t->number <= limit)) return false;
    *out = t->number;
    return true;
}

static bool member_number(const NtJson *j, uint32_t object, const char *name, double fallback, double *out)
{
    return member_bounded(j, object, name, fallback, NT_DATA_NUMBER_LIMIT, out);
}

static bool member_time(const NtJson *j, uint32_t object, const char *name, uint64_t *out)
{
    double value;
    if (!member_bounded(j, object, name, 0, (double)SCENE_LAST_US, &value) || value < 0 || value != (double)(uint64_t)value) return false;
    *out = (uint64_t)value;
    return true;
}

#define MOTION_EASINGS "linear ease-in ease-out ease-in-out smooth smoother sine step-start step-end cubic-in-out bounce-out"

static NtResult track_sample(const NtJson *j, uint32_t track, NtTimeUs now, double *out)
{
    if (nt_json_token(j, track)->type != NT_JSON_OBJECT) return NT_RESULT_INVALID_ARGUMENT;
    const uint32_t list = nt_json_field(j, track, "keys"), repeat_at = nt_json_field(j, track, "repeat");
    if (list == NT_JSON_NONE || nt_json_token(j, list)->type != NT_JSON_ARRAY) return NT_RESULT_INVALID_ARGUMENT;
    const uint32_t n = nt_json_token(j, list)->count;
    const size_t members = 1u + (repeat_at != NT_JSON_NONE) + (nt_json_field(j, track, "startUs") != NT_JSON_NONE);
    if (!n || n > TRACK_KEYS || nt_json_token(j, track)->count != members) return NT_RESULT_INVALID_ARGUMENT;
    NtKeyframe keys[TRACK_KEYS];
    uint64_t first = 0, start = 0;
    uint32_t at = nt_json_first(j, list);
    for (uint32_t i = 0; i < n; ++i, at = nt_json_after(j, list, at)) {
        if (at == NT_JSON_NONE || nt_json_token(j, at)->type != NT_JSON_OBJECT) return NT_RESULT_INVALID_ARGUMENT;
        const uint32_t easing = nt_json_field(j, at, "easing");
        size_t ease = 0;
        uint64_t when;
        if (nt_json_field(j, at, "value") == NT_JSON_NONE || !member_number(j, at, "value", 0, &keys[i].value) ||
            !member_time(j, at, "atUs", &when) || (easing != NT_JSON_NONE && !choice_index(MOTION_EASINGS, j, easing, &ease)) ||
            nt_json_token(j, at)->count != 1u + (nt_json_field(j, at, "atUs") != NT_JSON_NONE) + (easing != NT_JSON_NONE))
            return NT_RESULT_INVALID_ARGUMENT;
        if (!i) first = when;
        else if (when <= first + keys[i - 1].at_us) return NT_RESULT_INVALID_ARGUMENT;
        keys[i].at_us = when - first;
        keys[i].easing = (NtEasing)ease;
    }
    size_t repeat = 0;
    if (repeat_at != NT_JSON_NONE && !choice_index("once loop ping-pong", j, repeat_at, &repeat)) return NT_RESULT_INVALID_ARGUMENT;
    if (!member_time(j, track, "startUs", &start)) return NT_RESULT_INVALID_ARGUMENT;
    /* A single key cannot repeat; it is a constant. */
    const NtKeyframeTrack sampled = {keys, n, first, n > 1 ? (NtRepeat)repeat : NT_ONCE};
    NtAnimationSample sample;
    if (nt_keyframes_sample(&sampled, now > start ? now - start : 0, &sample) != NT_OK) return NT_RESULT_INVALID_ARGUMENT;
    *out = sample.value;
    return NT_RESULT_OK;
}

static NtResult wave_sample(const NtJson *j, uint32_t wave, NtTimeUs now, double *out)
{
    if (nt_json_token(j, wave)->type != NT_JSON_OBJECT) return NT_RESULT_INVALID_ARGUMENT;
    static const char *const names[] = {"shape", "periodUs", "min", "max", "phase", "startUs"};
    size_t known = 0;
    for (size_t i = 0; i < sizeof names / sizeof names[0]; ++i) known += nt_json_field(j, wave, names[i]) != NT_JSON_NONE;
    const uint32_t shape_at = nt_json_field(j, wave, "shape");
    size_t shape = 0;
    uint64_t period, start;
    double low, high, phase;
    if (known != nt_json_token(j, wave)->count || (shape_at != NT_JSON_NONE && !choice_index("sine triangle saw square", j, shape_at, &shape)) ||
        !member_time(j, wave, "periodUs", &period) || !period || !member_time(j, wave, "startUs", &start) ||
        !member_number(j, wave, "min", 0, &low) || !member_number(j, wave, "max", 1, &high) ||
        !member_number(j, wave, "phase", 0, &phase))
        return NT_RESULT_INVALID_ARGUMENT;
    const uint64_t elapsed = now > start ? now - start : 0;
    double turn = phase + (double)(elapsed % period) / (double)period;
    turn -= floor(turn);
    double level;
    switch (shape) {
    case 0: level = 0.5 - 0.5 * nt_cos(turn * 6.283185307179586); break;
    case 1: level = turn < 0.5 ? turn * 2 : 2 - turn * 2; break;
    case 2: level = turn; break;
    default: level = turn < 0.5 ? 0 : 1; break;
    }
    *out = low + (high - low) * level;
    return NT_RESULT_OK;
}

/* Extension leaves: {"time":"us"|"ms"|"s"}, {"element":id,"property":name}
 * reading a live node property, {"element":id,"field":name} reading the
 * element's resolved field, and the motion leaves above. */
static NtResult host_compile(void *context, const NtJson *j, uint32_t token, bool *claimed, bool *numeric, uint64_t *ref)
{
    NtScene *s = (NtScene *)context;
    const uint32_t time = nt_json_field(j, token, "time"), element = nt_json_field(j, token, "element");
    if (time != NT_JSON_NONE) {
        size_t unit;
        if (nt_json_token(j, token)->count != 1 || !choice_index("us ms s", j, time, &unit)) return NT_RESULT_INVALID_ARGUMENT;
        *claimed = *numeric = true;
        *ref = unit;
        s->reads |= NT_EXPRESSION_CLOCK;
        return NT_RESULT_OK;
    }
    const uint32_t track = nt_json_field(j, token, "track"), wave = nt_json_field(j, token, "wave");
    if (track != NT_JSON_NONE || wave != NT_JSON_NONE) {
        /* Motion as data: validated here, sampled at the scene's time. */
        if (nt_json_token(j, token)->count != 1) return NT_RESULT_INVALID_ARGUMENT;
        double ignored;
        const NtResult r = track != NT_JSON_NONE ? track_sample(j, track, 0, &ignored) : wave_sample(j, wave, 0, &ignored);
        if (r != NT_RESULT_OK) return r;
        *claimed = *numeric = true;
        *ref = track != NT_JSON_NONE ? 128 : 129;
        s->reads |= NT_EXPRESSION_MOTION;
        return NT_RESULT_OK;
    }
    if (element == NT_JSON_NONE) return NT_RESULT_OK;
    char id[SCENE_ID_BYTES + 1];
    const uint32_t property = nt_json_field(j, token, "property"), field = nt_json_field(j, token, "field");
    if (nt_json_token(j, token)->count != 2 || (property == NT_JSON_NONE) == (field == NT_JSON_NONE) ||
        nt_json_string(j, element, id, sizeof id, NULL) || !scene_element(current(s), id)) return NT_RESULT_INVALID_ARGUMENT;
    size_t which = 0;
    if (property != NT_JSON_NONE && !choice_index("text value checked selected offset foreground background", j, property, &which))
        return NT_RESULT_INVALID_ARGUMENT;
    if (field != NT_JSON_NONE && nt_json_token(j, field)->type != NT_JSON_STRING) return NT_RESULT_INVALID_ARGUMENT;
    *claimed = true;
    *numeric = property != NT_JSON_NONE && (which == 1 || which == 4);
    *ref = property != NT_JSON_NONE ? 16 + which : 64;
    return NT_RESULT_OK;
}

/* The leaves that follow the clock, as numbers. */
static bool host_sample(void *context, const NtJson *j, uint32_t token, uint64_t ref, double *out)
{
    const NtTimeUs now = current((NtScene *)context)->time;
    static const double scale[] = {1, 1000, 1000000};
    if (ref < 3) { *out = ref ? (double)now / scale[ref] : (double)now; return true; }
    if (ref == 128) return track_sample(j, nt_json_field(j, token, "track"), now, out) == NT_RESULT_OK;
    return ref == 129 && wave_sample(j, nt_json_field(j, token, "wave"), now, out) == NT_RESULT_OK;
}

static NtResult host_evaluate(void *context, const NtJson *j, uint32_t token, uint64_t ref, NtJsonWriter *out)
{
    NtScene *s = (NtScene *)context;
    Model *m = current(s);
    double number;
    if (ref < 3 || ref == 128 || ref == 129)
        return host_sample(context, j, token, ref, &number) ? nt_json_write_number(out, number) : NT_RESULT_INVALID_ARGUMENT;
    char id[SCENE_ID_BYTES + 1], name[96];
    if (nt_json_string(j, nt_json_field(j, token, "element"), id, sizeof id, NULL)) return NT_RESULT_INVALID_ARGUMENT;
    const Element *e = scene_element(m, id);
    if (!e) return NT_RESULT_INVALID_ARGUMENT;
    if (ref == 64) {
        if (nt_json_string(j, nt_json_field(j, token, "field"), name, sizeof name, NULL) || !e->realized) return NT_RESULT_INVALID_ARGUMENT;
        NtJson *resolved;
        if (parse(s, (NtByteView){e->realized, strlen(e->realized)}, &resolved)) return NT_RESULT_INVALID_ARGUMENT;
        const uint32_t at = nt_json_field(resolved, 0, name);
        const NtResult r = at == NT_JSON_NONE ? NT_RESULT_INVALID_ARGUMENT : nt_json_write_raw(out, nt_json_span(resolved, at));
        nt_json_destroy(resolved);
        return r;
    }
    NtValue value;
    if (!node_alive(s, e->node) || nt_tree_property_get(s->tree, (NtPropertyRef){.node = e->node, .id = (NtPropertyId)(ref - 16)}, &value))
        return NT_RESULT_INVALID_ARGUMENT;
    switch (value.kind) {
    case NT_VALUE_BOOL: return nt_json_write_bool(out, value.as.flag);
    case NT_VALUE_I64: return nt_json_write_number(out, (double)value.as.i64);
    case NT_VALUE_U64: return nt_json_write_number(out, (double)value.as.u64);
    case NT_VALUE_REAL: return nt_json_write_number(out, value.as.real);
    case NT_VALUE_TEXT: return nt_json_write_string(out, value.as.text);
    case NT_VALUE_RGBA: {
        char text[16];
        snprintf(text, sizeof text, "#%02x%02x%02x%02x", value.as.rgba.red, value.as.rgba.green, value.as.rgba.blue,
                 value.as.rgba.alpha);
        return nt_json_write_text(out, text);
    }
    }
    (void)property_names;
    return NT_RESULT_INVALID_ARGUMENT;
}

const NtExpressionHost *scene_host(NtScene *s) { return &s->host; }

NtResult scene_expression_compile(NtScene *s, const NtStore *store, NtExpressionLanguage language, const NtJson *json,
                                  uint32_t token, NtExpression **out)
{
    s->reads = 0;
    const NtResult r = nt_expression_compile(nt_allocator_arg(&s->allocator), store, language, json, token, &s->host, out);
    if (!r) nt_expression_mark(*out, s->reads, host_sample);
    return r;
}

/* ---- lifecycle ---- */

NtResult nt_scene_create(const NtAllocator *allocator, const NtSceneOptions *options, NtScene **out)
{
    NtAllocator a;
    if (!out || !nt_allocator_get(allocator, &a)) return NT_RESULT_INVALID_ARGUMENT;
    NtSceneOptions o = options ? *options : (NtSceneOptions){0};
    if (o.steps_per_second > 1000000) return NT_RESULT_INVALID_ARGUMENT;
    if (!o.steps_per_second) o.steps_per_second = STOCK_STEPS;
    if (!o.values) o.values = STOCK_VALUES;
    if (!o.triggers) o.triggers = STOCK_TRIGGERS;
    if (!o.schedules) o.schedules = STOCK_SCHEDULES;
    if (!o.intents) o.intents = STOCK_INTENTS;
    if (!o.elements) o.elements = STOCK_ELEMENTS;
    if (!o.style_rules) o.style_rules = 32;
    if (!o.resources) o.resources = STOCK_RESOURCES;
    NtScene *s = (NtScene *)nt_heap_zalloc(&a, sizeof *s);
    if (!s) return NT_RESULT_ALLOCATION_FAILED;
    s->allocator = a;
    s->options = o;
    s->host = (NtExpressionHost){.context = s, .compile = host_compile, .evaluate = host_evaluate};
    s->restore_slot = -1;
    NtResult r = nt_tree_create(allocator, &s->tree);
    if (!r && !(s->model = scene_model_new(s))) r = NT_RESULT_ALLOCATION_FAILED;
    if (!r) r = nt_json_writer_create(allocator, 0, &s->scratch);
    if (r) { nt_scene_destroy(s); return r; }
    *out = s;
    return NT_RESULT_OK;
}

void nt_scene_destroy(NtScene *scene)
{
    if (!scene) return;
    NtAllocator a = scene->allocator;
    /* Mounted components can still use model-owned callback instances while
     * their disposers run. */
    nt_tree_destroy(scene->tree);
    scene->tree = NULL;
    scene_model_destroy(scene, scene->trial);
    scene_model_destroy(scene, scene->model);
    nt_heap_free(&a, scene->inputs);
    for (size_t i = 0; i < scene->op_count; i++) nt_heap_free(&a, scene->ops[i].name);
    for (size_t i = 0; i < scene->callback_count; i++) nt_heap_free(&a, scene->callbacks[i].name);
    nt_heap_free(&a, scene->ops);
    nt_heap_free(&a, scene->callbacks);
    nt_heap_free(&a, scene->host_names);
    scene_packs_free(scene);
    nt_json_writer_destroy(scene->scratch);
    nt_heap_free(&a, scene);
}

NtTree *nt_scene_tree(NtScene *scene) { return scene ? scene->tree : NULL; }

NtResult nt_scene_register_stock(NtScene *scene)
{
    if (!scene) return NT_RESULT_INVALID_ARGUMENT;
    ++scene->own_registration;
    NtResult r = scene_register_values(scene);
    if (!r) r = scene_register_place(scene);
    if (!r) r = scene_register_components(scene);
    if (!r) r = scene_register_assets(scene);
    if (!r) r = scene_register_views(scene);
    if (!r) r = scene_register_formulas(scene);
    --scene->own_registration;
    return r;
}

/* ---- descriptions ---- */

static const char *const kind_names[] = {"number", "boolean", "string", "json"};

static void write_binding(const ValueMeta *meta, NtJsonWriter *w)
{
    if (!meta || !meta->bind_element) { nt_json_write_null(w); return; }
    nt_json_write_begin(w, '{');
    nt_json_write_key(w, "element");
    nt_json_write_text(w, meta->bind_element);
    nt_json_write_key(w, "field");
    nt_json_write_text(w, meta->bind_field);
    nt_json_write_end(w);
}

/* tree: the tree of a realized model, for what its nodes say of themselves; NULL writes the model alone. */
static void write_elements(const Model *m, const NtTree *tree, NtJsonWriter *w)
{
    nt_json_write_begin(w, '[');
    for (size_t i = 0; i < m->element_count; i++) {
        const Element *e = m->elements[i];
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "id");
        nt_json_write_text(w, e->id);
        nt_json_write_key(w, "op");
        nt_json_write_text(w, e->op);
        nt_json_write_key(w, "args");
        nt_json_write_raw(w, nt_json_text(e->args));
        if (tree) {
            nt_json_write_key(w, "resolved");
            if (e->realized) nt_json_write_raw(w, (NtByteView){e->realized, strlen(e->realized)});
            else nt_json_write_null(w);
            nt_json_write_key(w, "dynamic");
            nt_json_write_bool(w, e->dynamic);
            NtTimeUs ends;
            if (e->realized && !strcmp(e->op, "text-effect") && !nt_text_effect_view_ends_(tree, e->node, &ends) &&
                ends <= SCENE_LAST_US) {
                nt_json_write_key(w, "endsUs");
                nt_json_write_integer(w, (int64_t)ends);
            }
        } else {
            nt_json_write_key(w, "order");
            nt_json_write_integer(w, (int64_t)e->order);
        }
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
}

NtResult nt_scene_info(NtScene *scene, NtJsonWriter *w)
{
    if (!scene || !w) return NT_RESULT_INVALID_ARGUMENT;
    const Model *m = scene->model;
    nt_json_writer_reset(w);
    nt_json_write_begin(w, '{');
    nt_json_write_key(w, "timeUs");
    nt_json_write_integer(w, (int64_t)m->time);
    nt_json_write_key(w, "step");
    nt_json_write_integer(w, (int64_t)m->step);
    nt_json_write_key(w, "elements");
    write_elements(m, scene->tree, w);
    nt_json_write_key(w, "resources");
    nt_json_write_begin(w, '[');
    for (size_t i = 0; i < m->resource_count; i++) {
        const Resource *res = &m->resources[i];
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "id"); nt_json_write_text(w, res->id);
        nt_json_write_key(w, "op"); nt_json_write_text(w, res->op);
        nt_json_write_key(w, "dependencies");
        nt_json_write_begin(w, '[');
        const OpEntry *op = find_op(scene, res->op);
        for (size_t k = 0; op && k < m->resource_count; k++)
            if (k != i && object_names(op->op.fields, op->op.field_count, res->args, 0, m->resources[k].id))
                nt_json_write_text(w, m->resources[k].id);
        nt_json_write_end(w);
        nt_json_write_key(w, "consumers");
        nt_json_write_begin(w, '[');
        for (size_t k = 0; k < m->resource_count; k++) {
            const OpEntry *other = find_op(scene, m->resources[k].op);
            if (k != i && other && object_names(other->op.fields, other->op.field_count, m->resources[k].args, 0, res->id))
                nt_json_write_text(w, m->resources[k].id);
        }
        for (size_t k = 0; k < m->element_count; k++)
            if (element_names(scene, m->elements[k], res->id)) nt_json_write_text(w, m->elements[k]->id);
        nt_json_write_end(w);
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
    nt_json_write_key(w, "values");
    nt_json_write_begin(w, '{');
    bool typed = false;
    for (uint32_t i = 0; i < nt_store_slots(m->store); i++) {
        if (!nt_store_used(m->store, i)) continue;
        nt_json_write_key(w, nt_store_path(m->store, i));
        nt_store_write(m->store, i, w);
        typed |= nt_store_kind(m->store, i) != NT_DATA_NUMBER;
    }
    nt_json_write_end(w);
    if (typed) {
        nt_json_write_key(w, "valueTypes");
        nt_json_write_begin(w, '{');
        for (uint32_t i = 0; i < nt_store_slots(m->store); i++)
            if (nt_store_used(m->store, i) && nt_store_kind(m->store, i) != NT_DATA_NUMBER) {
                nt_json_write_key(w, nt_store_path(m->store, i));
                nt_json_write_text(w, kind_names[nt_store_kind(m->store, i)]);
            }
        nt_json_write_end(w);
    }
    nt_json_write_key(w, "valueDescriptors");
    nt_json_write_begin(w, '{');
    for (uint32_t i = 0; i < nt_store_slots(m->store); i++) {
        if (!nt_store_used(m->store, i)) continue;
        nt_json_write_key(w, nt_store_path(m->store, i));
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "type");
        nt_json_write_text(w, kind_names[nt_store_kind(m->store, i)]);
        nt_json_write_key(w, "readonly");
        nt_json_write_bool(w, i < m->meta_count && m->meta[i].readonly);
        nt_json_write_key(w, "binding");
        write_binding(i < m->meta_count ? &m->meta[i] : NULL, w);
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
    nt_json_write_key(w, "triggers");
    scene_write_triggers(scene, m, w);
    nt_json_write_key(w, "styleRules");
    scene_write_styles(scene, m, w, false);
    nt_json_write_key(w, "intents");
    nt_json_write_begin(w, '[');
    uint64_t previous = 0;
    for (uint32_t n = 0; n < scene->options.intents; n++) {
        const Intent *chosen = NULL;
        for (uint32_t i = 0; i < scene->options.intents; i++)
            if (m->intents[i].used && m->intents[i].id > previous && (!chosen || m->intents[i].id < chosen->id)) chosen = &m->intents[i];
        if (!chosen) break;
        previous = chosen->id;
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "id"); nt_json_write_integer(w, (int64_t)chosen->id);
        nt_json_write_key(w, "messageId"); nt_json_write_number(w, chosen->message_id);
        nt_json_write_key(w, "actionId"); nt_json_write_number(w, chosen->action_id);
        nt_json_write_key(w, "messageSequence"); nt_json_write_integer(w, (int64_t)chosen->message_sequence);
        nt_json_write_key(w, "event"); nt_json_write_text(w, chosen->event);
        nt_json_write_key(w, "value"); nt_json_write_number(w, chosen->value);
        nt_json_write_key(w, "atUs"); nt_json_write_integer(w, (int64_t)chosen->at_us);
        if (chosen->payload) { nt_json_write_key(w, "payload"); nt_json_write_raw(w, nt_json_text(chosen->payload)); }
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
    nt_json_write_key(w, "pending");
    nt_json_write_begin(w, '[');
    for (uint32_t i = 0; i < scene->options.schedules; i++) {
        const Pending *p = &m->pending[i];
        if (!p->used) continue;
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "id"); nt_json_write_integer(w, p->id);
        nt_json_write_key(w, "atUs"); nt_json_write_integer(w, (int64_t)p->at_us);
        nt_json_write_key(w, "sequence"); nt_json_write_integer(w, (int64_t)p->sequence);
        nt_json_write_key(w, "command"); nt_json_write_raw(w, (NtByteView){p->command, p->length});
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
    nt_json_write_end(w);
    return nt_json_writer_status(w);
}

static const char *const type_names[] = {"number", "integer", "boolean", "string", "choice", "color", "glyph",
                                         "element", "path", "json", "object", "expression", "condition", "command",
                                         "callback", "map", "tuple", "resource"};

/* op is the op the fields belong to ("" for the common ones), path the
 * dotted path of the object they are members of, parent its field name: a
 * field without help of its own takes the help the help table gives it. */
static void write_fields(const NtSceneField *fields, size_t count, NtJsonWriter *w, const char *op, const char *path, const char *parent)
{
    nt_json_write_begin(w, '[');
    for (size_t i = 0; i < count; i++) {
        const NtSceneField *f = &fields[i];
        char here[SCENE_HELP_PATH];
        snprintf(here, sizeof here, "%s%s%s", path, path[0] ? "." : "", f->name);
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "name"); nt_json_write_text(w, f->name);
        nt_json_write_key(w, "type"); nt_json_write_text(w, type_names[f->type]);
        nt_json_write_key(w, "required"); nt_json_write_bool(w, (f->flags & NT_SCENE_REQUIRED) != 0);
        nt_json_write_key(w, "list"); nt_json_write_bool(w, (f->flags & NT_SCENE_LIST) != 0);
        nt_json_write_key(w, "dynamic"); nt_json_write_bool(w, (f->flags & NT_SCENE_DYNAMIC) != 0);
        nt_json_write_key(w, "nullable"); nt_json_write_bool(w, (f->flags & NT_SCENE_NULLABLE) != 0);
        if (f->flags & NT_SCENE_BOUNDED) {
            nt_json_write_key(w, "minimum"); nt_json_write_number(w, f->minimum);
            nt_json_write_key(w, "maximum"); nt_json_write_number(w, f->maximum);
        }
        if (f->flags & NT_SCENE_LIST) {
            nt_json_write_key(w, "minItems"); nt_json_write_integer(w, (int64_t)f->min_items);
            nt_json_write_key(w, "maxItems"); nt_json_write_integer(w, (int64_t)(f->max_items ? f->max_items : STOCK_ITEMS));
        }
        if (f->type == NT_SCENE_CHOICE) {
            nt_json_write_key(w, "choices");
            nt_json_write_begin(w, '[');
            for (const char *p = f->choices; *p;) {
                const char *q = p;
                while (*q && *q != ' ') q++;
                nt_json_write_string(w, (NtByteView){p, (size_t)(q - p)});
                p = *q ? q + 1 : q;
            }
            nt_json_write_end(w);
        }
        if (f->type == NT_SCENE_CALLBACK) { nt_json_write_key(w, "callbackKind"); nt_json_write_text(w, f->choices); }
        if (f->type == NT_SCENE_RESOURCE) {
            nt_json_write_key(w, "resourceOps");
            nt_json_write_begin(w, '[');
            for (const char *p = f->choices; *p;) {
                const char *q = p;
                while (*q && *q != ' ') q++;
                nt_json_write_string(w, (NtByteView){p, (size_t)(q - p)});
                p = *q ? q + 1 : q;
            }
            nt_json_write_end(w);
        }
        if (f->fallback) { nt_json_write_key(w, "default"); nt_json_write_raw(w, (NtByteView){f->fallback, strlen(f->fallback)}); }
        if (f->property) { nt_json_write_key(w, "property"); nt_json_write_integer(w, f->property); }
        const char *help = f->help ? f->help : scene_help_text(op, here, parent, f->name);
        if (help) { nt_json_write_key(w, "help"); nt_json_write_text(w, help); }
        if (f->type == NT_SCENE_OBJECT || f->type == NT_SCENE_MAP || f->type == NT_SCENE_TUPLE) {
            nt_json_write_key(w, f->type == NT_SCENE_MAP ? "values" : f->type == NT_SCENE_TUPLE ? "items" : "fields");
            write_fields(f->fields, f->field_count, w, op, here, f->name);
        }
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
}

NtResult nt_scene_help(const NtScene *scene, NtJsonWriter *w)
{
    if (!scene || !w) return NT_RESULT_INVALID_ARGUMENT;
    nt_json_writer_reset(w);
    nt_json_write_begin(w, '{');
    nt_json_write_key(w, "format"); nt_json_write_text(w, "nocturne-scene-help");
    nt_json_write_key(w, "version"); nt_json_write_integer(w, 1);
    nt_json_write_key(w, "commonElementFields");
    write_fields(common_fields, COMMON_COUNT, w, "", "", "");
    nt_json_write_key(w, "commonResourceFields");
    write_fields(resource_fields, RESOURCE_COUNT, w, "", "", "");
    nt_json_write_key(w, "elementStates");
    nt_json_write_begin(w, '[');
    static const char *const states[] = {"selected", "checked", "focused", "hovered", "pressed"};
    for (size_t i = 0; i < sizeof states / sizeof *states; i++) nt_json_write_text(w, states[i]);
    nt_json_write_end(w);
    nt_json_write_key(w, "operations");
    nt_json_write_begin(w, '[');
    for (size_t i = 0; i < scene->op_count; i++) {
        const NtSceneOp *op = &scene->ops[i].op;
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "op"); nt_json_write_text(w, op->name);
        nt_json_write_key(w, "kind");
        nt_json_write_text(w, op->kind == NT_SCENE_OP_ELEMENT ? "element" : op->kind == NT_SCENE_OP_RESOURCE ? "resource" : "command");
        nt_json_write_key(w, "topLevel"); nt_json_write_bool(w, (op->flags & NT_SCENE_OP_TOP_LEVEL) != 0);
        if (op->help) { nt_json_write_key(w, "help"); nt_json_write_text(w, op->help); }
        nt_json_write_key(w, "realizes");
        nt_json_write_begin(w, '[');
        for (const char *p = op->realizes ? op->realizes : ""; *p;) {
            const char *q = p;
            while (*q && *q != ' ') q++;
            nt_json_write_string(w, (NtByteView){p, (size_t)(q - p)});
            p = *q ? q + 1 : q;
        }
        nt_json_write_end(w);
        nt_json_write_key(w, "liveState"); nt_json_write_bool(w, op->save != NULL);
        nt_json_write_key(w, "fields");
        write_fields(op->fields, op->field_count, w, op->name, "", "");
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
    nt_json_write_key(w, "callbacks");
    nt_json_write_begin(w, '[');
    for (size_t i = 0; i < scene->callback_count; i++) {
        const NtSceneCallback *c = &scene->callbacks[i].callback;
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "name"); nt_json_write_text(w, c->name);
        nt_json_write_key(w, "kind"); nt_json_write_text(w, callback_kind_name(c->kind, c->signature));
        nt_json_write_key(w, "parameters"); nt_json_write_bool(w, c->make != NULL);
        if (c->help) { nt_json_write_key(w, "help"); nt_json_write_text(w, c->help); }
        if (scene->callbacks[i].stock) { nt_json_write_key(w, "stock"); nt_json_write_bool(w, true); }
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
    scene_write_packs(scene, w);
    nt_json_write_end(w);
    return nt_json_writer_status(w);
}

/* ---- live component state ---- */

/* Component state that input changed lives in node properties: capture the
 * property-backed fields of every element and the focused element. */
static void capture_live(NtScene *s, const Model *m, NtJsonWriter *w)
{
    nt_json_write_begin(w, '{');
    nt_json_write_key(w, "elements");
    nt_json_write_begin(w, '{');
    const NtNodeId focus = nt_tree_focus(s->tree);
    const char *focused = NULL;
    for (size_t i = 0; i < m->element_count; i++) {
        const Element *e = m->elements[i];
        const OpEntry *op = find_op(s, e->op);
        if (!op || !node_alive(s, e->node)) continue;
        if (same_node(e->node, focus)) focused = e->id;
        bool open = false;
        for (size_t k = 0; k < op->op.field_count; k++) {
            const NtSceneField *f = &op->op.fields[k];
            NtValue v;
            if (!f->property || nt_tree_property_get(s->tree, (NtPropertyRef){.node = e->node, .id = f->property}, &v)) continue;
            if (!open) { nt_json_write_key(w, e->id); nt_json_write_begin(w, '{'); open = true; }
            nt_json_write_key(w, f->name);
            write_value(w, v);
        }
        if (open) nt_json_write_end(w);
    }
    nt_json_write_end(w);
    nt_json_write_key(w, "saved");
    nt_json_write_begin(w, '{');
    for (size_t i = 0; i < m->element_count; i++) {
        Element *e = m->elements[i];
        const OpEntry *op = find_op(s, e->op);
        if (!op || !op->op.save || !node_alive(s, e->node)) continue;
        char at[SCENE_ERROR_BYTES];
        snprintf(at, sizeof at, "element %s", e->id);
        NtSceneContext context = {s, (Model *)m, at, e, parent_node(s, (Model *)m, e), NULL, false, NULL, NULL, false};
        nt_json_write_key(w, e->id);
        if (op->op.save(&context, w, op->op.user)) nt_json_write_null(w);
    }
    nt_json_write_end(w);
    if (s->focus[0] && scene_element(m, s->focus)) focused = s->focus;
    nt_json_write_key(w, "focus");
    if (focused) nt_json_write_text(w, focused); else nt_json_write_null(w);
    nt_json_write_end(w);
}

static NtResult apply_live(NtScene *s, Model *m, const NtJson *j, uint32_t live)
{
    if (live == NT_JSON_NONE) return NT_RESULT_OK;
    const uint32_t elements = nt_json_field(j, live, "elements"), focus = nt_json_field(j, live, "focus");
    if (!nt_json_token(j, elements) || nt_json_token(j, elements)->type != NT_JSON_OBJECT) return scene_fail(s, "$.live", "Invalid live state");
    NtPropertyAssignment *list = NULL;
    char **texts = NULL;
    size_t count = 0;
    NtResult r = NT_RESULT_OK;
    for (uint32_t key = nt_json_first(j, elements); key != NT_JSON_NONE && !r; key = nt_json_after(j, elements, key)) {
        char id[SCENE_ID_BYTES + 1];
        const Element *e = nt_json_string(j, key, id, sizeof id, NULL) ? NULL : scene_element(m, id);
        const OpEntry *op = e ? find_op(s, e->op) : NULL;
        if (!op || nt_json_token(j, key + 1)->type != NT_JSON_OBJECT) { r = scene_fail(s, "$.live", "Invalid live state"); break; }
        for (uint32_t field = nt_json_first(j, key + 1); field != NT_JSON_NONE; field = nt_json_after(j, key + 1, field)) {
            char name[96];
            const NtSceneField *f = nt_json_string(j, field, name, sizeof name, NULL) ? NULL :
                                    table_find(op->op.fields, op->op.field_count, name);
            NtPropertyAssignment *grown = (NtPropertyAssignment *)nt_heap_resize(&s->allocator, list, (count + 1) * sizeof *list);
            char **text_grown = (char **)nt_heap_resize(&s->allocator, texts, (count + 1) * sizeof *texts);
            if (grown) list = grown;
            if (text_grown) texts = text_grown;
            if (!grown || !text_grown) { r = NT_RESULT_ALLOCATION_FAILED; break; }
            texts[count] = NULL;
            if (!f || !f->property || property_value(s, e->node, f, j, field + 1, &list[count], &texts[count])) {
                r = scene_fail(s, "$.live", "Invalid live property");
                break;
            }
            count++;
        }
    }
    if (!r && count && nt_tree_properties_apply(s->tree, list, count)) r = scene_fail(s, "$.live", "Live property rejected");
    for (size_t i = 0; i < count; i++) nt_heap_free(&s->allocator, texts[i]);
    nt_heap_free(&s->allocator, texts);
    nt_heap_free(&s->allocator, list);
    const uint32_t saved = nt_json_field(j, live, "saved");
    if (!r && saved != NT_JSON_NONE) {
        if (nt_json_token(j, saved)->type != NT_JSON_OBJECT) return scene_fail(s, "$.live.saved", "Invalid saved state");
        for (uint32_t key = nt_json_first(j, saved); key != NT_JSON_NONE && !r; key = nt_json_after(j, saved, key)) {
            char id[SCENE_ID_BYTES + 1], at[SCENE_ERROR_BYTES];
            Element *e = nt_json_string(j, key, id, sizeof id, NULL) ? NULL : scene_element(m, id);
            const OpEntry *op = e ? find_op(s, e->op) : NULL;
            if (!op || !op->op.load) { r = scene_fail(s, "$.live.saved", "No element loads this state"); break; }
            if (nt_json_token(j, key + 1)->type == NT_JSON_NULL) continue;
            snprintf(at, sizeof at, "$.live.saved.%s", id);
            NtSceneContext context = {s, m, at, e, parent_node(s, m, e), NULL, false, NULL, NULL, false};
            if (op->op.load(&context, j, key + 1, op->op.user)) r = scene_fail(s, at, "Saved state rejected");
        }
    }
    if (!r && focus != NT_JSON_NONE && nt_json_token(j, focus)->type == NT_JSON_STRING) {
        char id[SCENE_ID_BYTES + 1];
        const Element *e = nt_json_string(j, focus, id, sizeof id, NULL) ? NULL : scene_element(m, id);
        if (!e) r = scene_fail(s, "$.live.focus", "Focus target unavailable");
        else memcpy(s->focus, id, strlen(id) + 1);
    }
    return r;
}

/* ---- snapshots ---- */

NtResult nt_scene_snapshot(NtScene *scene, NtJsonWriter *w)
{
    if (!scene || !w) return NT_RESULT_INVALID_ARGUMENT;
    const Model *m = scene->model;
    nt_json_writer_reset(w);
    nt_json_write_begin(w, '{');
    nt_json_write_key(w, "format"); nt_json_write_text(w, "nocturne-scene-snapshot");
    nt_json_write_key(w, "version"); nt_json_write_integer(w, 1);
    nt_json_write_key(w, "timeUs"); nt_json_write_integer(w, (int64_t)m->time);
    nt_json_write_key(w, "step"); nt_json_write_integer(w, (int64_t)m->step);
    nt_json_write_key(w, "nextIntent"); nt_json_write_integer(w, (int64_t)m->next_intent);
    nt_json_write_key(w, "nextSequence"); nt_json_write_integer(w, (int64_t)m->next_sequence);
    nt_json_write_key(w, "nextOrder"); nt_json_write_integer(w, (int64_t)m->next_order);
    nt_json_write_key(w, "values");
    nt_json_write_begin(w, '[');
    for (uint32_t i = 0; i < nt_store_slots(m->store); i++) {
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "used"); nt_json_write_bool(w, nt_store_used(m->store, i));
        if (nt_store_used(m->store, i)) {
            nt_json_write_key(w, "path"); nt_json_write_text(w, nt_store_path(m->store, i));
            nt_json_write_key(w, "type"); nt_json_write_text(w, kind_names[nt_store_kind(m->store, i)]);
            nt_json_write_key(w, "value"); nt_store_write(m->store, i, w);
            nt_json_write_key(w, "readonly"); nt_json_write_bool(w, i < m->meta_count && m->meta[i].readonly);
            nt_json_write_key(w, "binding"); write_binding(i < m->meta_count ? &m->meta[i] : NULL, w);
        }
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
    nt_json_write_key(w, "triggers");
    nt_json_write_begin(w, '[');
    for (uint32_t i = 0; i < scene->options.triggers; i++) {
        if (!m->triggers[i].used) continue;
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "slot"); nt_json_write_integer(w, i);
        scene_trigger_snapshot(&m->triggers[i], w);
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
    nt_json_write_key(w, "pending");
    nt_json_write_begin(w, '[');
    for (uint32_t i = 0; i < scene->options.schedules; i++) {
        const Pending *p = &m->pending[i];
        if (!p->used) continue;
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "slot"); nt_json_write_integer(w, i);
        nt_json_write_key(w, "id"); nt_json_write_integer(w, p->id);
        nt_json_write_key(w, "atUs"); nt_json_write_integer(w, (int64_t)p->at_us);
        nt_json_write_key(w, "sequence"); nt_json_write_integer(w, (int64_t)p->sequence);
        nt_json_write_key(w, "command"); nt_json_write_raw(w, (NtByteView){p->command, p->length});
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
    if (m->kept_count) {
        nt_json_write_key(w, "hidden");
        nt_json_write_begin(w, '[');
        for (size_t i = 0; i < m->kept_count; i++)
            nt_json_write_raw(w, (NtByteView){m->kept[i].command, strlen(m->kept[i].command)});
        nt_json_write_end(w);
    }
    nt_json_write_key(w, "intents");
    nt_json_write_begin(w, '[');
    for (uint32_t i = 0; i < scene->options.intents; i++) {
        const Intent *q = &m->intents[i];
        if (!q->used) continue;
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "slot"); nt_json_write_integer(w, i);
        nt_json_write_key(w, "id"); nt_json_write_integer(w, (int64_t)q->id);
        nt_json_write_key(w, "atUs"); nt_json_write_integer(w, (int64_t)q->at_us);
        nt_json_write_key(w, "messageSequence"); nt_json_write_integer(w, (int64_t)q->message_sequence);
        nt_json_write_key(w, "value"); nt_json_write_number(w, q->value);
        nt_json_write_key(w, "messageId"); nt_json_write_number(w, q->message_id);
        nt_json_write_key(w, "actionId"); nt_json_write_number(w, q->action_id);
        nt_json_write_key(w, "event"); nt_json_write_text(w, q->event);
        if (q->payload) { nt_json_write_key(w, "payload"); nt_json_write_raw(w, nt_json_text(q->payload)); }
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
    nt_json_write_key(w, "resources");
    nt_json_write_begin(w, '[');
    for (size_t i = 0; i < m->resource_count; i++) {
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "id"); nt_json_write_text(w, m->resources[i].id);
        nt_json_write_key(w, "op"); nt_json_write_text(w, m->resources[i].op);
        nt_json_write_key(w, "args"); nt_json_write_raw(w, nt_json_text(m->resources[i].args));
        nt_json_write_key(w, "order"); nt_json_write_integer(w, (int64_t)m->resources[i].order);
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
    nt_json_write_key(w, "elements");
    write_elements(m, NULL, w);
    nt_json_write_key(w, "styleRules");
    scene_write_styles(scene, m, w, true);
    nt_json_write_key(w, "live");
    capture_live(scene, m, w);
    nt_json_write_end(w);
    return nt_json_writer_status(w);
}

static bool uint_of(const NtJson *j, uint32_t at, const char *name, uint64_t max, uint64_t *out)
{
    const NtJsonToken *t = nt_json_token(j, nt_json_field(j, at, name));
    if (!t || t->type != NT_JSON_NUMBER || t->number < 0 || t->number > (double)max || t->number != (double)(uint64_t)t->number)
        return false;
    *out = (uint64_t)t->number;
    return true;
}

static NtResult restore_model(NtScene *s, const NtJson *j, Model *m)
{
    const uint32_t root = 0;
    if (!nt_json_string_equal(j, nt_json_field(j, root, "format"), "nocturne-scene-snapshot")) return scene_fail(s, "$.format", "Not a scene snapshot");
    uint64_t version, time, step, next_intent, next_sequence, next_order;
    if (!uint_of(j, root, "version", 1, &version) || version != 1) return scene_fail(s, "$.version", "Unsupported snapshot version");
    if (!uint_of(j, root, "timeUs", SCENE_LAST_US, &time) || !uint_of(j, root, "step", SCENE_LAST_US, &step) ||
        !uint_of(j, root, "nextIntent", 9007199254740991ull, &next_intent) ||
        !uint_of(j, root, "nextSequence", 9007199254740991ull, &next_sequence) ||
        !uint_of(j, root, "nextOrder", 9007199254740991ull, &next_order))
        return scene_fail(s, "$", "Invalid snapshot clock or counters");
    if (step > step_at(s, time)) return scene_fail(s, "$.step", "Step does not match time");
    m->time = time;
    m->step = step;
    m->next_intent = next_intent ? next_intent : 1;
    m->next_sequence = next_sequence;
    m->next_order = next_order;
    /* Values in their slots: placeholders hold the holes until all are defined. */
    const uint32_t values = nt_json_field(j, root, "values");
    if (nt_json_token(j, values) == NULL || nt_json_token(j, values)->type != NT_JSON_ARRAY ||
        nt_json_token(j, values)->count > s->options.values) return scene_fail(s, "$.values", "Invalid values");
    uint32_t slot = 0;
    for (uint32_t item = nt_json_first(j, values); item != NT_JSON_NONE; item = nt_json_after(j, values, item), slot++) {
        char where[48];
        snprintf(where, sizeof where, "$.values[%u]", slot);
        const NtJsonToken *used = nt_json_token(j, nt_json_field(j, item, "used"));
        if (!used || (used->type != NT_JSON_TRUE && used->type != NT_JSON_FALSE)) return scene_fail(s, where, "Invalid value record");
        char path[NT_DATA_PATH_BYTES];
        uint32_t index;
        if (used->type == NT_JSON_FALSE) {
            snprintf(path, sizeof path, "/\x01hole%u", slot);
            if (nt_store_define(m->store, path, NT_DATA_NUMBER, (NtByteView){0}, &index) || index != slot)
                return scene_fail(s, where, "Invalid value record");
            continue;
        }
        size_t kind;
        const uint32_t type = nt_json_field(j, item, "type"), value = nt_json_field(j, item, "value");
        if (nt_json_string(j, nt_json_field(j, item, "path"), path, sizeof path, NULL) || type == NT_JSON_NONE ||
            !choice_index("number boolean string json", j, type, &kind) || value == NT_JSON_NONE)
            return scene_fail(s, where, "Invalid value record");
        /* A number a clock's formula wrote may be beyond what define takes. */
        const bool number = kind == NT_DATA_NUMBER && nt_json_token(j, value)->type == NT_JSON_NUMBER;
        if (nt_store_define(m->store, path, (NtDataKind)kind, number ? (NtByteView){0} : nt_json_span(j, value), &index) ||
            index != slot || (number && nt_store_set_clock(m->store, slot, nt_json_token(j, value)->number)))
            return scene_fail(s, where, "Invalid value record");
        if (slot >= m->meta_count) {
            ValueMeta *grown = (ValueMeta *)nt_heap_resize(&s->allocator, m->meta, (slot + 1) * sizeof *grown);
            if (!grown) return NT_RESULT_ALLOCATION_FAILED;
            memset(grown + m->meta_count, 0, (slot + 1 - m->meta_count) * sizeof *grown);
            m->meta = grown;
            m->meta_count = slot + 1;
        }
        const NtJsonToken *readonly = nt_json_token(j, nt_json_field(j, item, "readonly"));
        m->meta[slot].readonly = readonly && readonly->type == NT_JSON_TRUE;
        const uint32_t binding = nt_json_field(j, item, "binding");
        if (binding != NT_JSON_NONE && nt_json_token(j, binding)->type == NT_JSON_OBJECT) {
            char element[SCENE_ID_BYTES + 1], name[96];
            if (nt_json_string(j, nt_json_field(j, binding, "element"), element, sizeof element, NULL) ||
                nt_json_string(j, nt_json_field(j, binding, "field"), name, sizeof name, NULL))
                return scene_fail(s, where, "Invalid binding");
            m->meta[slot].bind_element = dup(s, element);
            m->meta[slot].bind_field = dup(s, name);
        }
    }
    for (uint32_t i = 0; i < nt_store_slots(m->store); i++) {
        const char *path = nt_store_path(m->store, i);
        if (path && path[1] == '\x01') nt_store_remove(m->store, i);
    }
    /* Resources, in creation order, before the elements that use them. */
    const uint32_t resources = nt_json_field(j, root, "resources");
    if (resources != NT_JSON_NONE) {
        if (nt_json_token(j, resources)->type != NT_JSON_ARRAY || nt_json_token(j, resources)->count > s->options.resources)
            return scene_fail(s, "$.resources", "Invalid resources");
        uint32_t n = 0;
        for (uint32_t item = nt_json_first(j, resources); item != NT_JSON_NONE; item = nt_json_after(j, resources, item), n++) {
            char where[48], op[96];
            snprintf(where, sizeof where, "$.resources[%u]", n);
            const uint32_t args = nt_json_field(j, item, "args");
            uint64_t order;
            if (nt_json_string(j, nt_json_field(j, item, "op"), op, sizeof op, NULL) || !find_op(s, op) ||
                find_op(s, op)->op.kind != NT_SCENE_OP_RESOURCE || !nt_json_token(j, args) ||
                nt_json_token(j, args)->type != NT_JSON_OBJECT || !uint_of(j, item, "order", next_order, &order) ||
                order >= next_order || nt_json_field(j, args, "op") != NT_JSON_NONE)
                return scene_fail(s, where, "Invalid resource record");
            NtJsonWriter *w = s->scratch;
            nt_json_writer_reset(w);
            nt_json_write_begin(w, '{');
            nt_json_write_key(w, "op");
            nt_json_write_text(w, op);
            for (uint32_t key = nt_json_first(j, args); key != NT_JSON_NONE; key = nt_json_after(j, args, key)) {
                char name[96];
                if (nt_json_string(j, key, name, sizeof name, NULL)) return scene_fail(s, where, "Invalid resource record");
                nt_json_write_key(w, name);
                nt_json_write_raw(w, nt_json_span(j, key + 1));
            }
            nt_json_write_end(w);
            NtJson *command;
            if (nt_json_writer_status(w) || parse(s, nt_json_writer_view(w), &command)) return scene_fail(s, where, "Invalid resource record");
            const size_t before = m->resource_count;
            const NtResult r = run_resource(s, m, find_op(s, op), command, 0, where);
            nt_json_destroy(command);
            if (r) return r;
            if (m->resource_count != before + 1) return scene_fail(s, where, "Duplicate resource");
            m->resources[m->resource_count - 1].order = order;
        }
    }
    /* Elements, in creation order. */
    const uint32_t elements = nt_json_field(j, root, "elements");
    if (!nt_json_token(j, elements) || nt_json_token(j, elements)->type != NT_JSON_ARRAY ||
        nt_json_token(j, elements)->count > s->options.elements) return scene_fail(s, "$.elements", "Invalid elements");
    uint32_t k = 0;
    for (uint32_t item = nt_json_first(j, elements); item != NT_JSON_NONE; item = nt_json_after(j, elements, item), k++) {
        char where[48], op[96];
        snprintf(where, sizeof where, "$.elements[%u]", k);
        const uint32_t args = nt_json_field(j, item, "args");
        uint64_t order;
        if (nt_json_string(j, nt_json_field(j, item, "op"), op, sizeof op, NULL) || !find_op(s, op) ||
            find_op(s, op)->op.kind != NT_SCENE_OP_ELEMENT || !nt_json_token(j, args) ||
            nt_json_token(j, args)->type != NT_JSON_OBJECT || !uint_of(j, item, "order", next_order, &order) ||
            (k && order <= m->elements[m->element_count - 1]->order) || order >= next_order)
            return scene_fail(s, where, "Invalid element record");
        /* Replay the element's authored fields through its op's validation. */
        NtJsonWriter *w = s->scratch;
        nt_json_writer_reset(w);
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "op");
        nt_json_write_text(w, op);
        for (uint32_t key = nt_json_first(j, args); key != NT_JSON_NONE; key = nt_json_after(j, args, key)) {
            char name[96];
            if (nt_json_string(j, key, name, sizeof name, NULL) || !strcmp(name, "op")) return scene_fail(s, where, "Invalid element record");
            nt_json_write_key(w, name);
            nt_json_write_raw(w, nt_json_span(j, key + 1));
        }
        nt_json_write_end(w);
        char id[SCENE_ID_BYTES + 1];
        if (nt_json_writer_status(w) || nt_json_string(j, nt_json_field(j, args, "id"), id, sizeof id, NULL) || scene_element(m, id))
            return scene_fail(s, where, "Invalid element record");
        NtJson *command;
        if (parse(s, nt_json_writer_view(w), &command)) return scene_fail(s, where, "Invalid element record");
        const NtResult r = run_element(s, m, find_op(s, op), command, 0, where);
        nt_json_destroy(command);
        if (r) return r;
        m->elements[m->element_count - 1]->order = order;
    }
    m->next_order = next_order;
    /* Style rules, in slot order, with their guard truth. */
    const uint32_t styles = nt_json_field(j, root, "styleRules");
    if (styles != NT_JSON_NONE) {
        if (nt_json_token(j, styles)->type != NT_JSON_ARRAY) return scene_fail(s, "$.styleRules", "Invalid style rules");
        for (uint32_t item = nt_json_first(j, styles); item != NT_JSON_NONE; item = nt_json_after(j, styles, item)) {
            uint64_t slot;
            const uint32_t command = nt_json_field(j, item, "command");
            bool truth;
            const NtJsonToken *t = nt_json_token(j, nt_json_field(j, item, "truth"));
            if (!uint_of(j, item, "slot", s->options.style_rules - 1, &slot) || m->styles[slot].used || command == NT_JSON_NONE ||
                !nt_json_string_equal(j, nt_json_field(j, command, "op"), "style-rule") || !t ||
                (t->type != NT_JSON_TRUE && t->type != NT_JSON_FALSE)) return scene_fail(s, "$.styleRules", "Invalid style rule");
            truth = t->type == NT_JSON_TRUE;
            s->restore_slot = (int)slot;
            const NtResult r = scene_run(s, m, j, command, "$.styleRules", true);
            s->restore_slot = -1;
            if (r) return r;
            if (!m->styles[slot].used) return scene_fail(s, "$.styleRules", "Style op did not restore the rule");
            m->styles[slot].truth = truth;
        }
    }
    /* Triggers compile against the restored values and elements. */
    const uint32_t triggers = nt_json_field(j, root, "triggers");
    if (!nt_json_token(j, triggers) || nt_json_token(j, triggers)->type != NT_JSON_ARRAY) return scene_fail(s, "$.triggers", "Invalid triggers");
    for (uint32_t item = nt_json_first(j, triggers); item != NT_JSON_NONE; item = nt_json_after(j, triggers, item)) {
        const NtResult r = scene_trigger_restore(s, m, j, item);
        if (r) return r;
    }
    const uint32_t pending = nt_json_field(j, root, "pending");
    if (!nt_json_token(j, pending) || nt_json_token(j, pending)->type != NT_JSON_ARRAY) return scene_fail(s, "$.pending", "Invalid pending");
    for (uint32_t item = nt_json_first(j, pending); item != NT_JSON_NONE; item = nt_json_after(j, pending, item)) {
        uint64_t index, id, at, sequence;
        const uint32_t command = nt_json_field(j, item, "command");
        if (!uint_of(j, item, "slot", s->options.schedules - 1, &index) || m->pending[index].used ||
            !uint_of(j, item, "id", 65535, &id) || !id || !uint_of(j, item, "atUs", SCENE_LAST_US, &at) ||
            !uint_of(j, item, "sequence", next_sequence, &sequence) || !nt_json_token(j, command) ||
            nt_json_token(j, command)->type != NT_JSON_OBJECT) return scene_fail(s, "$.pending", "Invalid scheduled command");
        for (uint32_t i = 0; i < s->options.schedules; i++)
            if (m->pending[i].used && m->pending[i].id == (int)id) return scene_fail(s, "$.pending", "Duplicate schedule id");
        const NtByteView text = nt_json_span(j, command);
        Pending *p = &m->pending[index];
        p->command = nt_heap_strndup(&s->allocator, text.data, text.count);
        if (!p->command) return NT_RESULT_ALLOCATION_FAILED;
        p->used = true;
        p->id = (int)id;
        p->at_us = at;
        p->sequence = sequence;
        p->length = text.count;
    }
    /* Values for hidden parts; a snapshot without any does not name them. */
    const uint32_t hidden = nt_json_field(j, root, "hidden");
    if (hidden != NT_JSON_NONE && nt_json_token(j, hidden)->type != NT_JSON_ARRAY) return scene_fail(s, "$.hidden", "Invalid hidden values");
    for (uint32_t item = hidden == NT_JSON_NONE ? hidden : nt_json_first(j, hidden); item != NT_JSON_NONE; item = nt_json_after(j, hidden, item)) {
        char name[96], id[SCENE_ID_BYTES + 1];
        const bool object = nt_json_token(j, item)->type == NT_JSON_OBJECT;
        const uint32_t op_at = object ? nt_json_field(j, item, "op") : NT_JSON_NONE;
        const OpEntry *op = op_at == NT_JSON_NONE || nt_json_string(j, op_at, name, sizeof name, NULL) ? NULL : find_op(s, name);
        if (!op || op->op.kind != NT_SCENE_OP_ELEMENT || !lacks(m, j, item, "id") ||
            (nt_json_field(j, item, "parent") != NT_JSON_NONE && !lacks(m, j, item, "parent"))) return scene_fail(s, "$.hidden", "Invalid hidden values");
        nt_json_string(j, nt_json_field(j, item, "id"), id, sizeof id, NULL);
        char parent[SCENE_ID_BYTES + 1] = "";
        if (nt_json_field(j, item, "parent") != NT_JSON_NONE) nt_json_string(j, nt_json_field(j, item, "parent"), parent, sizeof parent, NULL);
        const NtResult r = keep(s, m, id, parent[0] ? parent : NULL, j, item, "$.hidden");
        if (r) return r;
    }
    const uint32_t intents = nt_json_field(j, root, "intents");
    if (!nt_json_token(j, intents) || nt_json_token(j, intents)->type != NT_JSON_ARRAY) return scene_fail(s, "$.intents", "Invalid intents");
    for (uint32_t item = nt_json_first(j, intents); item != NT_JSON_NONE; item = nt_json_after(j, intents, item)) {
        uint64_t index, id, at, sequence;
        char event[SCENE_EVENT_BYTES];
        const NtJsonToken *value = nt_json_token(j, nt_json_field(j, item, "value")),
                          *message = nt_json_token(j, nt_json_field(j, item, "messageId")),
                          *action = nt_json_token(j, nt_json_field(j, item, "actionId"));
        if (!uint_of(j, item, "slot", s->options.intents - 1, &index) || m->intents[index].used ||
            !uint_of(j, item, "id", next_intent ? next_intent - 1 : 0, &id) || !id ||
            !uint_of(j, item, "atUs", time, &at) || !uint_of(j, item, "messageSequence", SCENE_LAST_US, &sequence) ||
            !value || value->type != NT_JSON_NUMBER || !message || message->type != NT_JSON_NUMBER || !action ||
            action->type != NT_JSON_NUMBER || nt_json_string(j, nt_json_field(j, item, "event"), event, sizeof event, NULL) ||
            !scene_event_path(event)) return scene_fail(s, "$.intents", "Invalid intent");
        Intent *q = &m->intents[index];
        *q = (Intent){true, id, at, sequence, value->number, message->number, action->number, {0}, NULL};
        memcpy(q->event, event, strlen(event) + 1);
        const uint32_t payload = nt_json_field(j, item, "payload");
        if (payload != NT_JSON_NONE && reparse(s, j, payload, &q->payload)) return scene_fail(s, "$.intents", "Invalid intent payload");
    }
    m->started = true;
    return NT_RESULT_OK;
}

NtResult nt_scene_restore(NtScene *scene, NtByteView snapshot)
{
    if (!scene || (!snapshot.data && snapshot.count)) return NT_RESULT_INVALID_ARGUMENT;
    scene->error[0] = 0;
    if (scene->trial) return NT_RESULT_WRONG_PHASE;
    NtJson *j;
    NtJsonError error;
    if (nt_json_parse(nt_allocator_arg(&scene->allocator), snapshot, &scene->options.json, &j, &error)) {
        char message[160];
        snprintf(message, sizeof message, "%s at byte %zu", error.message, error.offset);
        return scene_fail(scene, "$", message);
    }
    Model *m = scene_model_new(scene);
    if (!m) { nt_json_destroy(j); return NT_RESULT_ALLOCATION_FAILED; }
    scene->trial = m;
    NtResult r = nt_json_token(j, 0)->type == NT_JSON_OBJECT ? restore_model(scene, j, m) : scene_fail(scene, "$", "Object required");
    /* The snapshot is realized in a fresh tree, which replaces the old one
     * only on success: the old tree's clock may be ahead of the snapshot. */
    Model *old = scene->model;
    NtTree *old_tree = scene->tree, *tree = NULL;
    char old_focus[sizeof scene->focus];
    memcpy(old_focus, scene->focus, sizeof old_focus);
    scene->focus[0] = 0;
    if (!r && !(r = nt_tree_create(nt_allocator_arg(&scene->allocator), &tree))) {
        scene->tree = tree;
        for (size_t i = 0; i < m->element_count; i++) m->elements[i]->fresh = true;
        r = sync(scene, m);
        if (!r) r = apply_live(scene, m, j, nt_json_field(j, 0, "live"));
        if (!r && nt_tree_tick(tree, m->time, scene->motion)) r = scene_fail(scene, "$", "Tree tick failed");
    }
    nt_json_destroy(j);
    scene->trial = NULL;
    if (r) {
        scene->tree = old_tree;
        nt_tree_destroy(tree);
        memcpy(scene->focus, old_focus, sizeof old_focus);
        scene_model_destroy(scene, m);
        return r;
    }
    nt_tree_destroy(old_tree);
    scene->host_name_count = 0;
    scene_model_destroy(scene, old);
    scene->model = m;
    return NT_RESULT_OK;
}
