#include "scene_internal.h"

#include <stdio.h>

/* The value layer of the command contract: values, bindings, triggers,
 * schedules, events and the batch transaction, with their conditions and
 * transaction semantics. */

#define LIMIT_EXACT ((double)SCENE_LAST_US)

static NtResult fail(NtSceneContext *c, const char *at, const char *message) { return nt_scene_context_fail(c, at, message); }

static Model *model_of(NtSceneContext *c) { return c->model; }

static bool text_of(const NtSceneArgs *a, const char *name, char *out, size_t cap)
{
    uint32_t token;
    const NtJson *j = nt_scene_json(nt_scene_get(a, name), &token);
    return j && nt_json_string(j, token, out, cap, NULL) == NT_RESULT_OK;
}

static const NtJsonToken *token_of(const NtSceneArgs *a, const char *name, const NtJson **json, uint32_t *at)
{
    uint32_t token;
    const NtJson *j = nt_scene_json(nt_scene_get(a, name), &token);
    if (!j) return NULL;
    if (json) *json = j;
    if (at) *at = token;
    return nt_json_token(j, token);
}

static NtResult meta_reserve(NtScene *s, Model *m, uint32_t slot)
{
    if (slot < m->meta_count) return NT_RESULT_OK;
    ValueMeta *grown = (ValueMeta *)nt_heap_resize(&s->allocator, m->meta, (slot + 1) * sizeof *grown);
    if (!grown) return NT_RESULT_ALLOCATION_FAILED;
    memset(grown + m->meta_count, 0, (slot + 1 - m->meta_count) * sizeof *grown);
    m->meta = grown;
    m->meta_count = slot + 1;
    return NT_RESULT_OK;
}

static uint32_t value_count(const Model *m)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < nt_store_slots(m->store); i++) n += nt_store_used(m->store, i);
    return n;
}

static NtResult intent_view(const Intent *q, NtExpressionIntent *out)
{
    *out = (NtExpressionIntent){.id = q->id, .message_sequence = q->message_sequence, .at_us = q->at_us, .value = q->value, .message_id = q->message_id, .action_id = q->action_id, .payload = q->payload};
    return NT_RESULT_OK;
}

static const Intent *intent_by_id(const NtScene *s, const Model *m, uint64_t id)
{
    for (uint32_t i = 0; i < s->options.intents; i++) if (m->intents[i].used && m->intents[i].id == id) return &m->intents[i];
    return NULL;
}

/* Bounded event payloads: 4095 bytes, 128 tokens, 8 levels, decodable strings. */
static int payload_depth(const NtJson *j, uint32_t at, int depth)
{
    const NtJsonToken *t = nt_json_token(j, at);
    if (!t || depth > NT_DATA_PAYLOAD_DEPTH) return 0;
    if (t->type == NT_JSON_ARRAY || t->type == NT_JSON_OBJECT)
        for (uint32_t child = at + 1; child < t->next; child = nt_json_token(j, child)->next)
            if (!payload_depth(j, child, depth + 1)) return 0;
    return 1;
}

static bool payload_ok(const NtJson *j, uint32_t at)
{
    const NtJsonToken *t = nt_json_token(j, at);
    if (!t || t->end - t->start > NT_DATA_PAYLOAD_BYTES || t->next - at > NT_DATA_PAYLOAD_TOKENS || !payload_depth(j, at, 1)) return false;
    for (uint32_t i = at; i < t->next; i++) {
        size_t count;
        if (nt_json_token(j, i)->type == NT_JSON_STRING &&
            (nt_json_scalars(j, i, NULL, 0, &count) == NT_RESULT_INVALID_ARGUMENT || count > 4096)) return false;
    }
    return true;
}

/* ---- writes through bindings ---- */

/* clock: the value came from a formula that reads a clock, and may pass +-1e12. */
static NtResult write_number(NtScene *s, Model *m, uint32_t slot, double value, bool clock)
{
    const double old = nt_store_number(m->store, slot);
    NtResult r = clock ? nt_store_set_clock(m->store, slot, value) : nt_store_set_number(m->store, slot, value);
    if (!r && (r = scene_bind_write(s, m, slot))) nt_store_set_clock(m->store, slot, old);
    return r;
}

static NtResult write_typed(NtScene *s, Model *m, uint32_t slot, const NtJson *j, uint32_t token)
{
    const NtJson *old = nt_store_json(m->store, slot);
    NtJson *saved = NULL;
    if (old && nt_json_parse(nt_allocator_arg(&s->allocator), nt_json_text(old), NULL, &saved, NULL)) return NT_RESULT_ALLOCATION_FAILED;
    NtResult r = nt_store_set_json(m->store, slot, j, token);
    if (!r && (r = scene_bind_write(s, m, slot)) && saved) nt_store_set_json(m->store, slot, saved, 0);
    nt_json_destroy(saved);
    return r;
}

static NtResult write_result(NtScene *s, Model *m, uint32_t slot, NtJsonWriter *w)
{
    NtJson *json;
    if (nt_json_parse(nt_allocator_arg(&s->allocator), nt_json_writer_view(w), NULL, &json, NULL)) return NT_RESULT_INVALID_ARGUMENT;
    const NtResult r = write_typed(s, m, slot, json, 0);
    nt_json_destroy(json);
    return r;
}

/* ---- ticks ---- */

NtResult scene_evaluate_values(NtScene *s, Model *m)
{
    if (s->deferred) { s->dirty_values = true; return NT_RESULT_OK; }
    return scene_values_tick(s, m);
}

static NtResult run_commands(NtScene *s, Model *m, const NtJson *list, const char *at)
{
    if (!list) return NT_RESULT_OK;
    const bool deferred = s->deferred, dirty = s->dirty_values, in_trigger = s->in_trigger;
    s->deferred = s->in_trigger = true;
    NtResult r = NT_RESULT_OK;
    uint32_t k = 0;
    for (uint32_t item = nt_json_first(list, 0); item != NT_JSON_NONE && !r; item = nt_json_after(list, 0, item), k++) {
        char where[96];
        snprintf(where, sizeof where, "%s.commands[%u]", at, k);
        r = scene_run(s, m, list, item, where, true);
    }
    s->deferred = deferred;
    s->dirty_values = dirty;
    s->in_trigger = in_trigger;
    return r;
}

/* Every rule reads the same pre-tick values, in stable slot order. Actions
 * write the live values; there are no cascades within a tick. The copy of
 * the values is taken when the first rule fires: until then the live ones
 * are the pre-tick ones. */
NtResult scene_values_tick(NtScene *s, Model *m)
{
    const NtStore *before = m->store;
    NtStore *copy = NULL;
    NtJsonWriter *w = NULL;
    NtResult r = NT_RESULT_OK;
    bool changed = false;
    uint64_t next = UINT64_MAX;
    Model *saved = s->eval;
    s->eval = m;
    for (uint32_t i = 0; i < s->options.triggers && !r; i++) {
        Trigger *t = &m->triggers[i];
        if (!t->used) continue;
        char at[48];
        const Intent *candidate = NULL;
        uint64_t event = 0;
        if (t->event[0])
            for (uint32_t k = 0; k < s->options.intents; k++) {
                const Intent *q = &m->intents[k];
                if (q->used && q->id > t->last_intent && !strcmp(q->event, t->event) && (!event || q->id < event)) {
                    event = q->id;
                    candidate = q;
                }
            }
        NtExpressionIntent view, *intent = NULL;
        if (candidate) { intent_view(candidate, &view); intent = &view; }
        const bool last_truth = t->last_truth, pending = t->pending;
        const uint64_t pending_intent = t->pending_intent;
        bool truth;
        if (t->guard) {
            if (t->event[0] && !candidate) truth = false;
            else {
                if (!w && (r = nt_json_writer_create(nt_allocator_arg(&s->allocator), 0, &w))) break;
                nt_json_writer_reset(w);
                snprintf(at, sizeof at, "trigger %d", t->id);
                if (nt_expression_evaluate(t->guard, before, intent, scene_host(s), w)) { r = scene_fail(s, at, "Guard expression failed"); break; }
                const NtByteView v = nt_json_writer_view(w);
                if (v.count == 4 && !memcmp(v.data, "true", 4)) truth = true;
                else if (v.count == 5 && !memcmp(v.data, "false", 5)) truth = false;
                else { r = scene_fail(s, at, "Guard expression must be boolean"); break; }
                if (nt_expression_moves(t->guard)) changed = true;
            }
        } else truth = nt_condition_evaluate(t->condition, before, intent);
        if (t->event[0]) {
            truth = truth && event != 0;
            if (truth && (!t->pending || t->pending_intent != event)) {
                t->pending = true;
                t->pending_us = m->time;
                t->pending_intent = event;
                t->pending_truth = true;
            }
            if (!truth) { t->pending = false; t->pending_intent = 0; }
        } else {
            const bool edge = t->edge == 0 ? truth && !t->last_truth : t->edge == 1 ? !truth && t->last_truth :
                              t->edge == 2 ? truth != t->last_truth : truth && !t->pending;
            if (edge) { t->pending = true; t->pending_us = m->time; t->pending_truth = truth; changed = true; }
            if (t->pending && truth != t->pending_truth) t->pending = false;
        }
        t->last_truth = truth;
        if (truth != last_truth || t->pending != pending || t->pending_intent != pending_intent) changed = true;
        if (!(t->pending && m->time - t->pending_us >= t->debounce_us &&
              (!t->has_fired || m->time - t->last_fire_us >= t->cooldown_us))) {
            if (t->pending) {
                const uint64_t held = t->pending_us + t->debounce_us, rested = t->has_fired ? t->last_fire_us + t->cooldown_us : 0;
                const uint64_t due = held > rested ? held : rested;
                if (due < next) next = due;
            }
            continue;
        }
        changed = true;
        snprintf(at, sizeof at, "trigger %d", t->id);
        if (!copy && (t->target >= 0 || t->commands)) {
            if ((r = nt_store_clone(m->store, &copy))) break;
            before = copy;
        }
        if (t->from_intent && (!candidate || candidate->id != t->pending_intent)) { r = scene_fail(s, at, "Intent value unavailable"); break; }
        if (t->target >= 0) {
            const uint32_t target = (uint32_t)t->target;
            if (t->data && nt_store_kind(m->store, target) != NT_DATA_NUMBER) {
                if (!w && (r = nt_json_writer_create(nt_allocator_arg(&s->allocator), 0, &w))) break;
                nt_json_writer_reset(w);
                if (nt_expression_evaluate(t->data, before, intent, scene_host(s), w) || write_result(s, m, target, w)) {
                    r = scene_fail(s, at, "Trigger target rejected; transaction rolled back");
                    break;
                }
            } else {
                const NtExpression *formula = t->data ? t->data : t->formula;
                double operand = t->from_intent ? candidate->value : t->value;
                if (formula && nt_expression_number(formula, before, intent, scene_host(s), &operand)) {
                    r = scene_fail(s, at, "Trigger target rejected; transaction rolled back");
                    break;
                }
                const double old = nt_store_number(m->store, target), value = t->action ? old + operand : operand;
                const bool clock = nt_expression_wide(formula, before) || (t->action && (old > NT_DATA_NUMBER_LIMIT || old < -NT_DATA_NUMBER_LIMIT));
                if ((r = write_number(s, m, target, value, clock))) {
                    scene_fail(s, at, "Trigger target rejected; transaction rolled back");
                    break;
                }
            }
        }
        t->has_fired = true;
        t->fire_count++;
        t->last_fire_us = m->time;
        t->pending = false;
        if (t->event[0]) { t->last_intent = t->pending_intent; t->pending_intent = 0; }
        if (t->commands && (r = run_commands(s, m, t->commands, at))) break;
    }
    s->next_change = changed ? m->time : next;
    s->eval = saved;
    nt_json_writer_destroy(w);
    nt_store_destroy(copy);
    return r;
}

/* ---- schedules ---- */

static bool schedulable(NtScene *s, const NtJson *j, uint32_t token)
{
    char name[96];
    const uint32_t op = nt_json_field(j, token, "op");
    if (op == NT_JSON_NONE || nt_json_string(j, op, name, sizeof name, NULL)) return false;
    const NtSceneOp *found = nt_scene_find_op(s, name);
    return found && !(found->flags & NT_SCENE_OP_TOP_LEVEL);
}

/* Try a due command on a copy of the model. One that is refused is noted
 * and dropped, so that the time can pass it. */
static NtResult try_scheduled(NtScene *s, Model *m, const NtJson *j, const char *at, bool *dropped)
{
    NtResult r = NT_RESULT_OK;
    if (!j || !schedulable(s, j, 0)) r = scene_fail(s, at, "Scheduled transaction rejected");
    else r = scene_probe(s, m, j, 0, at);
    if (!r || r == NT_RESULT_ALLOCATION_FAILED) return r;
    if (!s->error[0]) scene_fail(s, at, "Transaction failed");
    char message[SCENE_ERROR_BYTES] = "";
    if (strncmp(s->error, at, strlen(at))) snprintf(message, sizeof message, "%s: ", at);
    const size_t used = strlen(message);
    snprintf(message + used, sizeof message - used, "%s", s->error);
    scene_note(s->refused, message);
    s->error[0] = 0;
    *dropped = true;
    return NT_RESULT_OK;
}

/* Run the commands that are due. One that fails fails the transaction, which
 * nt_scene_advance then runs again with s->careful set. */
NtResult scene_run_scheduled(NtScene *s, Model *m)
{
    for (uint32_t count = 0; count < s->options.schedules; count++) {
        int selected = -1;
        for (uint32_t i = 0; i < s->options.schedules; i++) {
            const Pending *p = &m->pending[i];
            if (!p->used || p->at_us > m->time) continue;
            if (selected < 0 || p->at_us < m->pending[selected].at_us ||
                (p->at_us == m->pending[selected].at_us && p->sequence < m->pending[selected].sequence)) selected = (int)i;
        }
        if (selected < 0) return NT_RESULT_OK;
        Pending *p = &m->pending[selected];
        NtJson *j;
        char at[48];
        snprintf(at, sizeof at, "schedule %d", p->id);
        s->due_ran = true;
        NtResult r = nt_json_parse(nt_allocator_arg(&s->allocator), (NtByteView){p->command, p->length}, NULL, &j, NULL);
        if (r == NT_RESULT_ALLOCATION_FAILED) return r;
        if (r) j = NULL;
        const uint64_t previous = s->executing_pending;
        bool dropped = false;
        s->executing_pending = (uint64_t)p->id;
        r = s->careful ? try_scheduled(s, m, j, at, &dropped) : NT_RESULT_OK;
        if (!r && !dropped)
            r = j && schedulable(s, j, 0) ? scene_run(s, m, j, 0, at, true) : scene_fail(s, at, "Scheduled transaction rejected");
        s->executing_pending = previous;
        nt_json_destroy(j);
        if (r) return r;
        nt_heap_free(&s->allocator, p->command);
        memset(p, 0, sizeof *p);
    }
    return NT_RESULT_OK;
}

/* ---- events ---- */

NtResult scene_intent_raise(NtScene *s, Model *m, const char *event, double value, const NtJson *payload, uint32_t token)
{
    int slot = -1;
    for (uint32_t i = 0; i < s->options.intents; i++) if (!m->intents[i].used) { slot = (int)i; break; }
    if (slot < 0 || m->next_intent > (uint64_t)LIMIT_EXACT)
        return scene_fail(s, event, "Intent capacity reached; acknowledge consumed intentions");
    Intent *q = &m->intents[slot];
    memset(q, 0, sizeof *q);
    if (payload && nt_json_parse(nt_allocator_arg(&s->allocator), nt_json_span(payload, token), NULL, &q->payload, NULL))
        return NT_RESULT_ALLOCATION_FAILED;
    q->used = true;
    q->id = m->next_intent++;
    q->at_us = m->time;
    q->value = value;
    memcpy(q->event, event, strlen(event) + 1);
    return scene_evaluate_values(s, m);
}

/* An event a component produced. The host may not be acknowledging events
 * at all (a viewer, a recording), and that must never stop input: when the
 * queue is full the oldest event gives up its place. */
NtResult scene_intent_emit(NtScene *s, Model *m, const char *event, double value, const NtJson *payload, uint32_t token)
{
    int oldest = -1;
    bool room = false;
    for (uint32_t i = 0; i < s->options.intents && !room; i++) {
        if (!m->intents[i].used) room = true;
        else if (oldest < 0 || m->intents[i].id < m->intents[oldest].id) oldest = (int)i;
    }
    if (!room && oldest >= 0) {
        nt_json_destroy(m->intents[oldest].payload);
        memset(&m->intents[oldest], 0, sizeof m->intents[oldest]);
    }
    return scene_intent_raise(s, m, event, value, payload, token);
}

/* ---- usage ---- */

static bool field_equals(const NtJson *j, uint32_t at, const char *field, const char *path)
{
    const uint32_t value = nt_json_field(j, at, field);
    return value != NT_JSON_NONE && nt_json_string_equal(j, value, path);
}

static bool expression_uses_path(const NtJson *j, uint32_t at, const char *path, int depth)
{
    const NtJsonToken *t = nt_json_token(j, at);
    if (!t) return false;
    if (depth > 128) return true;
    if (t->type == NT_JSON_ARRAY) {
        for (uint32_t child = at + 1; child < t->next; child = nt_json_token(j, child)->next)
            if (expression_uses_path(j, child, path, depth + 1)) return true;
        return false;
    }
    if (t->type != NT_JSON_OBJECT) return false;
    if (nt_json_field(j, at, "literal") != NT_JSON_NONE) return false;
    if (field_equals(j, at, "path", path)) return true;
    const uint32_t object = nt_json_field(j, at, "object");
    if (object != NT_JSON_NONE && nt_json_token(j, object)->type == NT_JSON_OBJECT) {
        for (uint32_t key = object + 1; key < nt_json_token(j, object)->next; key = nt_json_token(j, key + 1)->next)
            if (expression_uses_path(j, key + 1, path, depth + 1)) return true;
        return false;
    }
    for (uint32_t key = at + 1; key < t->next; key = nt_json_token(j, key + 1)->next)
        if (expression_uses_path(j, key + 1, path, depth + 1)) return true;
    return false;
}

static bool subtree_uses(const NtJson *j, uint32_t at, const char *path)
{
    return at != NT_JSON_NONE && expression_uses_path(j, at, path, 0);
}

static bool command_uses_path(const NtJson *j, uint32_t at, const char *path)
{
    const uint32_t op = nt_json_field(j, at, "op");
    if (nt_json_string_equal(j, op, "batch")) {
        const uint32_t commands = nt_json_field(j, at, "commands");
        if (commands == NT_JSON_NONE || nt_json_token(j, commands)->type != NT_JSON_ARRAY) return true;
        for (uint32_t child = nt_json_first(j, commands); child != NT_JSON_NONE; child = nt_json_after(j, commands, child))
            if (command_uses_path(j, child, path)) return true;
        return false;
    }
    if (nt_json_string_equal(j, op, "set"))
        return field_equals(j, at, "path", path) || subtree_uses(j, nt_json_field(j, at, "expression"), path);
    if (nt_json_string_equal(j, op, "bind") || nt_json_string_equal(j, op, "remove-value")) return field_equals(j, at, "path", path);
    if (nt_json_string_equal(j, op, "trigger"))
        return field_equals(j, at, "source", path) || field_equals(j, at, "target", path) ||
               subtree_uses(j, nt_json_field(j, at, "when"), path) || subtree_uses(j, nt_json_field(j, at, "whenExpression"), path) ||
               subtree_uses(j, nt_json_field(j, at, "expression"), path);
    /* Element commands: expressions in their fields. */
    for (uint32_t key = nt_json_first(j, at); key != NT_JSON_NONE; key = nt_json_after(j, at, key)) {
        const uint32_t value = key + 1;
        const NtJsonToken *t = nt_json_token(j, value);
        if (t->type == NT_JSON_OBJECT && t->count == 1 && subtree_uses(j, nt_json_field(j, value, "expression"), path)) return true;
    }
    return false;
}

bool scene_value_in_use(NtScene *s, const Model *m, uint32_t slot)
{
    const char *path = nt_store_path(m->store, slot);
    for (uint32_t i = 0; i < s->options.triggers; i++) {
        const Trigger *t = &m->triggers[i];
        if (!t->used) continue;
        if (t->target == (int)slot || nt_condition_uses_slot(t->condition, slot) || nt_expression_uses_slot(t->formula, slot) ||
            nt_expression_uses_slot(t->data, slot) || nt_expression_uses_slot(t->guard, slot)) return true;
        if (t->commands)
            for (uint32_t c = nt_json_first(t->commands, 0); c != NT_JSON_NONE; c = nt_json_after(t->commands, 0, c))
                if (command_uses_path(t->commands, c, path)) return true;
    }
    for (size_t i = 0; i < m->element_count; i++) {
        const NtJson *args = m->elements[i]->args;
        if (command_uses_path(args, 0, path)) return true;
    }
    for (uint32_t i = 0; i < s->options.schedules; i++) {
        const Pending *p = &m->pending[i];
        if (!p->used || (uint64_t)p->id == s->executing_pending) continue;
        NtJson *j;
        if (nt_json_parse(nt_allocator_arg(&s->allocator), (NtByteView){p->command, p->length}, NULL, &j, NULL)) return true;
        const bool used = command_uses_path(j, 0, path);
        nt_json_destroy(j);
        if (used) return true;
    }
    return false;
}

/* ---- ops ---- */

static NtResult parse_binding(NtSceneContext *c, const NtJson *j, uint32_t token, char *element, char *field)
{
    const NtJsonToken *t = nt_json_token(j, token);
    const uint32_t e = nt_json_field(j, token, "element"), f = nt_json_field(j, token, "field");
    if (!t || t->type != NT_JSON_OBJECT || t->count != 2 || e == NT_JSON_NONE || f == NT_JSON_NONE ||
        nt_json_string(j, e, element, SCENE_ID_BYTES + 1, NULL) || nt_json_string(j, f, field, 96, NULL) ||
        !scene_element(model_of(c), element))
        return fail(c, "binding", "Invalid value binding");
    return NT_RESULT_OK;
}

static NtResult op_define(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtScene *s = c->scene;
    Model *m = model_of(c);
    char path[NT_DATA_PATH_BYTES];
    if (!text_of(a, "path", path, sizeof path) || path[0] != '/') return fail(c, "path", "Absolute value path required");
    if (nt_store_find(m->store, path) != NT_JSON_NONE) return fail(c, "path", "Duplicate value path");
    if (value_count(m) >= s->options.values) return fail(c, NULL, "Value capacity");
    const NtJson *vj = NULL;
    uint32_t vt = 0;
    const NtJsonToken *value = token_of(a, "value", &vj, &vt);
    NtDataKind kind = NT_DATA_NUMBER;
    if (nt_scene_present(nt_scene_get(a, "type"))) kind = (NtDataKind)nt_scene_choice(nt_scene_get(a, "type"));
    else if (value) kind = value->type == NT_JSON_NUMBER ? NT_DATA_NUMBER : (value->type == NT_JSON_TRUE || value->type == NT_JSON_FALSE) ?
                       NT_DATA_BOOLEAN : value->type == NT_JSON_STRING ? NT_DATA_STRING : NT_DATA_JSON;
    uint32_t slot;
    if (kind == NT_DATA_NUMBER) {
        if (value && (value->type != NT_JSON_NUMBER || !(value->number >= -1e12 && value->number <= 1e12)))
            return fail(c, "value", "Invalid numeric parameter: value");
        if (nt_store_define(m->store, path, kind, value ? nt_json_span(vj, vt) : (NtByteView){0}, &slot))
            return fail(c, "value", "Invalid numeric parameter: value");
    } else {
        if (!value || nt_store_define(m->store, path, kind, nt_json_span(vj, vt), &slot))
            return fail(c, "value", "Typed value or binding rejected");
    }
    NtResult r = meta_reserve(s, m, slot);
    if (r) return r;
    m->meta[slot].readonly = nt_scene_bool(nt_scene_get(a, "readonly"));
    const NtJson *bj;
    uint32_t bt;
    if (token_of(a, "binding", &bj, &bt)) {
        char element[SCENE_ID_BYTES + 1], field[96];
        if ((r = parse_binding(c, bj, bt, element, field)) ||
            (r = scene_validate_binding(s, m, element, field, slot, "$.binding"))) return r;
        m->meta[slot].bind_element = nt_heap_strndup(&s->allocator, element, strlen(element));
        m->meta[slot].bind_field = nt_heap_strndup(&s->allocator, field, strlen(field));
        if (!m->meta[slot].bind_element || !m->meta[slot].bind_field) return NT_RESULT_ALLOCATION_FAILED;
        if ((r = scene_bind_write(s, m, slot))) return r;
    }
    return NT_RESULT_OK;
}

static NtResult op_bind(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtScene *s = c->scene;
    Model *m = model_of(c);
    char path[NT_DATA_PATH_BYTES];
    if (!text_of(a, "path", path, sizeof path) || path[0] != '/') return fail(c, "path", "Absolute value path required");
    const uint32_t slot = nt_store_find(m->store, path);
    if (slot == NT_JSON_NONE) return fail(c, "path", "Missing value path");
    NtResult r = meta_reserve(s, m, slot);
    if (r) return r;
    const NtJson *bj;
    uint32_t bt;
    const NtJsonToken *binding = token_of(a, "binding", &bj, &bt);
    if (!binding) return fail(c, "binding", "Explicit binding or null required");
    ValueMeta *meta = &m->meta[slot];
    nt_heap_free(&s->allocator, meta->bind_element);
    nt_heap_free(&s->allocator, meta->bind_field);
    meta->bind_element = meta->bind_field = NULL;
    if (binding->type == NT_JSON_NULL) return NT_RESULT_OK;
    char element[SCENE_ID_BYTES + 1], field[96];
    if ((r = parse_binding(c, bj, bt, element, field)) || (r = scene_validate_binding(s, m, element, field, slot, "$.binding")))
        return r;
    meta->bind_element = nt_heap_strndup(&s->allocator, element, strlen(element));
    meta->bind_field = nt_heap_strndup(&s->allocator, field, strlen(field));
    if (!meta->bind_element || !meta->bind_field) return NT_RESULT_ALLOCATION_FAILED;
    return scene_bind_write(s, m, slot);
}

static NtResult op_set(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtScene *s = c->scene;
    Model *m = model_of(c);
    char path[NT_DATA_PATH_BYTES] = "";
    if (nt_scene_present(nt_scene_get(a, "path")) && !text_of(a, "path", path, sizeof path)) return fail(c, "path", "Value path");
    const uint32_t slot = nt_store_find(m->store, path);
    if (slot == NT_JSON_NONE || (slot < m->meta_count && m->meta[slot].readonly)) return fail(c, "path", "Missing or readonly value");
    const NtJson *ej = NULL, *vj = NULL;
    uint32_t et = 0, vt = 0;
    const NtJsonToken *expression = token_of(a, "expression", &ej, &et), *value = token_of(a, "value", &vj, &vt);
    const bool has_intent = nt_scene_present(nt_scene_get(a, "intentId"));
    if (expression && value) return fail(c, NULL, "Choose value OR expression");
    if (!expression && has_intent) return fail(c, "intentId", "intentId requires an expression");
    NtExpressionIntent view, *intent = NULL;
    if (has_intent) {
        const double id = nt_scene_number(nt_scene_get(a, "intentId"));
        const Intent *q = id >= 1 && id <= LIMIT_EXACT && id == (double)(uint64_t)id ? intent_by_id(s, m, (uint64_t)id) : NULL;
        if (!q) return fail(c, "intentId", "Invalid numeric expression or retained intention");
        intent_view(q, &view);
        intent = &view;
    }
    const NtAllocator *alloc = nt_allocator_arg(&s->allocator);
    NtResult r = NT_RESULT_OK;
    Model *saved = s->eval;
    s->eval = m;
    if (nt_store_kind(m->store, slot) != NT_DATA_NUMBER) {
        if (expression) {
            NtExpression *e = NULL;
            NtJsonWriter *w = NULL;
            r = scene_expression_compile(s, m->store, NT_EXPRESSION_DATA, ej, et, &e);
            if (!r) r = nt_json_writer_create(alloc, 0, &w);
            if (!r) r = nt_expression_evaluate(e, m->store, intent, scene_host(s), w);
            if (!r) r = write_result(s, m, slot, w);
            nt_expression_destroy(e);
            nt_json_writer_destroy(w);
        } else r = value ? write_typed(s, m, slot, vj, vt) : NT_RESULT_INVALID_ARGUMENT;
        s->eval = saved;
        if (r) return fail(c, expression ? "expression" : "value", "Typed value, expression or binding rejected");
    } else {
        double v = nt_store_number(m->store, slot);
        if (expression) {
            NtExpression *e = NULL;
            bool ok = false;
            if (!scene_expression_compile(s, m->store, NT_EXPRESSION_NUMERIC, ej, et, &e))
                ok = !nt_expression_number(e, m->store, intent, scene_host(s), &v);
            nt_expression_destroy(e);
            e = NULL;
            if (!ok && !scene_expression_compile(s, m->store, NT_EXPRESSION_DATA, ej, et, &e))
                ok = !nt_expression_number(e, m->store, intent, scene_host(s), &v);
            nt_expression_destroy(e);
            if (!ok) { s->eval = saved; return fail(c, "expression", "Invalid numeric expression or retained intention"); }
        } else if (value) {
            if (value->type != NT_JSON_NUMBER || !(value->number >= -1e12 && value->number <= 1e12)) {
                s->eval = saved;
                return fail(c, "value", "Invalid numeric parameter: value");
            }
            v = value->number;
        }
        s->eval = saved;
        if (write_number(s, m, slot, v, !value)) return fail(c, "value", "Bound value rejected");
    }
    if ((r = scene_evaluate_values(s, m))) return fail(c, NULL, "Trigger target rejected; transaction rolled back");
    return NT_RESULT_OK;
}

static NtResult op_remove_value(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtScene *s = c->scene;
    Model *m = model_of(c);
    char path[NT_DATA_PATH_BYTES];
    if (!text_of(a, "path", path, sizeof path) || path[0] != '/') return fail(c, "path", "Absolute value path required");
    const uint32_t slot = nt_store_find(m->store, path);
    if (slot == NT_JSON_NONE) return NT_RESULT_OK;
    if (scene_value_in_use(s, m, slot)) return fail(c, "path", "Value still referenced by trigger, element or scheduled command");
    if (slot < m->meta_count) {
        nt_heap_free(&s->allocator, m->meta[slot].bind_element);
        nt_heap_free(&s->allocator, m->meta[slot].bind_field);
        memset(&m->meta[slot], 0, sizeof m->meta[slot]);
    }
    return nt_store_remove(m->store, slot);
}

void scene_trigger_clear(Trigger *t)
{
    nt_json_destroy(t->command);
    nt_json_destroy(t->commands);
    nt_condition_destroy(t->condition);
    nt_expression_destroy(t->guard);
    nt_expression_destroy(t->formula);
    nt_expression_destroy(t->data);
    memset(t, 0, sizeof *t);
}

NtResult scene_trigger_clone(const Trigger *src, Trigger *out)
{
    *out = *src;
    out->command = out->commands = NULL;
    out->condition = NULL;
    out->guard = out->formula = out->data = NULL;
    NtResult r = NT_RESULT_OK;
    if (src->command) r = nt_json_parse(NULL, nt_json_text(src->command), NULL, &out->command, NULL);
    if (!r && src->commands) r = nt_json_parse(NULL, nt_json_text(src->commands), NULL, &out->commands, NULL);
    if (!r && src->condition) r = nt_condition_clone(src->condition, &out->condition);
    if (!r && src->guard) r = nt_expression_clone(src->guard, &out->guard);
    if (!r && src->formula) r = nt_expression_clone(src->formula, &out->formula);
    if (!r && src->data) r = nt_expression_clone(src->data, &out->data);
    if (r) scene_trigger_clear(out);
    return r;
}

static NtResult duration_us(NtSceneContext *c, const NtSceneArgs *a, const char *name, uint64_t *out)
{
    const NtSceneArg arg = nt_scene_get(a, name);
    if (!nt_scene_present(arg)) { *out = 0; return NT_RESULT_OK; }
    const double ms = nt_scene_number(arg), us = ms * 1000;
    if (!(ms >= 0 && ms <= 86400000.0) || us != (double)(uint64_t)us) return fail(c, name, "Invalid duration");
    *out = (uint64_t)us;
    return NT_RESULT_OK;
}

/* Register or reauthor a trigger in slot index (or its id's slot). */
static NtResult register_trigger(NtSceneContext *c, const NtSceneArgs *a, int forced_slot)
{
    NtScene *s = c->scene;
    Model *m = model_of(c);
    const NtAllocator *alloc = nt_allocator_arg(&s->allocator);
    const int id = (int)nt_scene_integer(nt_scene_get(a, "id"));
    int slot = -1;
    if (forced_slot >= 0) slot = forced_slot;
    else {
        for (uint32_t i = 0; i < s->options.triggers; i++) if (m->triggers[i].used && m->triggers[i].id == id) { slot = (int)i; break; }
        if (slot < 0) for (uint32_t i = 0; i < s->options.triggers; i++) if (!m->triggers[i].used) { slot = (int)i; break; }
    }
    if (slot < 0) return fail(c, NULL, "Rule capacity reached: the scene holds NtSceneOptions.triggers rules (stock 32)");
    const NtJson *xj = NULL, *wj = NULL, *gj = NULL;
    uint32_t xt = 0, wt = 0, gt = 0;
    const NtJsonToken *expression = token_of(a, "expression", &xj, &xt), *when = token_of(a, "when", &wj, &wt),
                      *guard = token_of(a, "whenExpression", &gj, &gt);
    const bool has_value = nt_scene_present(nt_scene_get(a, "value")), from = nt_scene_present(nt_scene_get(a, "valueFrom"));
    if (expression && (has_value || from)) return fail(c, NULL, "Choose expression OR value OR valueFrom");
    if (from && has_value) return fail(c, NULL, "valueFrom must be intentValue and cannot be combined with value");
    Trigger *old = &m->triggers[slot];
    Trigger t;
    memset(&t, 0, sizeof t);
    t.used = true;
    t.id = id;
    t.source = t.target = -1;
    char target[NT_DATA_PATH_BYTES] = "", source[NT_DATA_PATH_BYTES] = "";
    const bool has_commands = nt_scene_present(nt_scene_get(a, "commands"));
    if (nt_scene_present(nt_scene_get(a, "target")) && !text_of(a, "target", target, sizeof target)) return fail(c, "target", "Trigger target required");
    if (!target[0] && !has_commands) return fail(c, "target", "Trigger target required");
    const bool scalar_fields = nt_scene_present(nt_scene_get(a, "source")) || nt_scene_present(nt_scene_get(a, "comparison")) ||
                               nt_scene_present(nt_scene_get(a, "threshold")) || nt_scene_present(nt_scene_get(a, "hysteresis"));
    if (when && guard) return fail(c, NULL, "Choose condition tree OR typed guard expression");
    NtResult r = NT_RESULT_OK;
    if (guard) {
        if (scalar_fields) return fail(c, NULL, "Choose guard expression OR scalar source");
        if (scene_expression_compile(s, m->store, NT_EXPRESSION_DATA, gj, gt, &t.guard))
            return fail(c, "whenExpression", "Invalid retained guard expression");
    } else if (when) {
        if (scalar_fields) { scene_trigger_clear(&t); return fail(c, NULL, "Choose a condition tree OR scalar source configuration"); }
        if (nt_condition_compile(alloc, m->store, wj, wt, &t.condition)) {
            scene_trigger_clear(&t);
            return fail(c, "when", "Invalid condition tree, references, or capacity");
        }
    } else if (!text_of(a, "source", source, sizeof source) || !source[0]) {
        scene_trigger_clear(&t);
        return fail(c, "source", "Trigger source or condition tree required");
    }
    if (source[0]) { const uint32_t k = nt_store_find(m->store, source); t.source = k == NT_JSON_NONE ? -1 : (int)k; }
    if (target[0]) { const uint32_t k = nt_store_find(m->store, target); t.target = k == NT_JSON_NONE ? -1 : (int)k; }
    if ((!when && !guard && t.source < 0) || (target[0] && t.target < 0) ||
        (t.target >= 0 && (uint32_t)t.target < m->meta_count && m->meta[t.target].readonly) ||
        (!when && !guard && nt_store_kind(m->store, (uint32_t)t.source) != NT_DATA_NUMBER)) {
        scene_trigger_clear(&t);
        return fail(c, NULL, "Trigger references");
    }
    const int comparison = (int)nt_scene_choice(nt_scene_get(a, "comparison"));
    t.action = (int)nt_scene_choice(nt_scene_get(a, "action"));
    const double threshold = nt_scene_number(nt_scene_get(a, "threshold")), hysteresis = nt_scene_number(nt_scene_get(a, "hysteresis"));
    t.value = nt_scene_number(nt_scene_get(a, "value"));
    if ((r = duration_us(c, a, "debounceMs", &t.debounce_us)) || (r = duration_us(c, a, "cooldownMs", &t.cooldown_us))) {
        scene_trigger_clear(&t);
        return r;
    }
    t.edge = (int)nt_scene_choice(nt_scene_get(a, "edge"));
    if (nt_scene_present(nt_scene_get(a, "event")) && !text_of(a, "event", t.event, sizeof t.event)) {
        scene_trigger_clear(&t);
        return fail(c, "event", "Event path length");
    }
    if (t.event[0] && (!scene_event_path(t.event) || t.edge != 0)) {
        scene_trigger_clear(&t);
        return fail(c, "event", "Event filters require a valid path and rising semantics");
    }
    if (from && !t.event[0]) { scene_trigger_clear(&t); return fail(c, "valueFrom", "valueFrom intentValue requires an event path"); }
    /* Reauthoring with the same event keeps the accepted notifications. */
    if (old->used && forced_slot < 0 && t.event[0] && !strcmp(old->event, t.event)) {
        t.last_intent = old->last_intent;
        t.last_fire_us = old->last_fire_us;
        t.fire_count = old->fire_count;
        t.has_fired = old->has_fired;
    }
    if (!when && !guard && comparison == NT_COMPARE_EQUAL && hysteresis != 0) {
        scene_trigger_clear(&t);
        return fail(c, "hysteresis", "Equality comparisons take no hysteresis");
    }
    if (!when && !guard &&
        nt_condition_scalar(alloc, m->store, (uint32_t)t.source, (NtComparison)comparison, threshold, hysteresis, &t.condition)) {
        scene_trigger_clear(&t);
        return NT_RESULT_ALLOCATION_FAILED;
    }
    t.from_intent = from;
    if (t.guard && nt_expression_uses_intent(t.guard) && !t.event[0]) {
        scene_trigger_clear(&t);
        return fail(c, "whenExpression", "Intention guard requires an event path");
    }
    if (t.target >= 0 && nt_store_kind(m->store, (uint32_t)t.target) != NT_DATA_NUMBER) {
        if (!expression || t.action) { scene_trigger_clear(&t); return fail(c, NULL, "Typed trigger requires an expression and set action"); }
        if (scene_expression_compile(s, m->store, NT_EXPRESSION_DATA, xj, xt, &t.data)) {
            scene_trigger_clear(&t);
            return fail(c, "expression", "Invalid retained typed expression");
        }
        if (nt_expression_uses_intent(t.data) && !t.event[0]) { scene_trigger_clear(&t); return fail(c, "expression", "Intention formula requires an event path"); }
    } else if (expression) {
        if (scene_expression_compile(s, m->store, NT_EXPRESSION_NUMERIC, xj, xt, &t.formula)) {
            t.formula = NULL;
            if (scene_expression_compile(s, m->store, NT_EXPRESSION_DATA, xj, xt, &t.data)) {
                scene_trigger_clear(&t);
                return fail(c, "expression", "Invalid retained numeric or conditional expression");
            }
        }
        if ((nt_expression_uses_intent(t.formula) || nt_expression_uses_intent(t.data)) && !t.event[0]) {
            scene_trigger_clear(&t);
            return fail(c, "expression", "Intention formula requires an event path");
        }
    }
    const NtJson *cj;
    uint32_t ct;
    if (token_of(a, "commands", &cj, &ct) && nt_json_parse(alloc, nt_json_span(cj, ct), NULL, &t.commands, NULL)) {
        scene_trigger_clear(&t);
        return NT_RESULT_ALLOCATION_FAILED;
    }
    /* Keep the command as written for snapshots: the normalized arguments. */
    NtJsonWriter *w;
    if ((r = nt_json_writer_create(alloc, 0, &w))) { scene_trigger_clear(&t); return r; }
    nt_json_write_begin(w, '{');
    nt_json_write_key(w, "op");
    nt_json_write_text(w, "trigger");
    for (uint32_t key = nt_json_first(a->json, a->object); key != NT_JSON_NONE; key = nt_json_after(a->json, a->object, key)) {
        char name[96];
        nt_json_string(a->json, key, name, sizeof name, NULL);
        if (!strcmp(name, "op")) continue;
        nt_json_write_key(w, name);
        nt_json_write_raw(w, nt_json_span(a->json, key + 1));
    }
    nt_json_write_end(w);
    r = nt_json_parse(alloc, nt_json_writer_view(w), NULL, &t.command, NULL);
    nt_json_writer_destroy(w);
    if (r) { scene_trigger_clear(&t); return r; }
    scene_trigger_clear(old);
    *old = t;
    return NT_RESULT_OK;
}

static NtResult op_trigger(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    return register_trigger(c, a, c->scene->restore_slot);
}

static NtResult op_remove_trigger(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const int id = (int)nt_scene_integer(nt_scene_get(a, "id"));
    for (uint32_t i = 0; i < c->scene->options.triggers; i++)
        if (c->model->triggers[i].used && c->model->triggers[i].id == id) { scene_trigger_clear(&c->model->triggers[i]); break; }
    return NT_RESULT_OK;
}

static NtResult op_schedule(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtScene *s = c->scene;
    Model *m = model_of(c);
    const int64_t id = nt_scene_integer(nt_scene_get(a, "id")), at = nt_scene_integer(nt_scene_get(a, "atUs"));
    if (!id || (uint64_t)at < m->time) return fail(c, NULL, "Invalid scheduled transaction identity/time");
    int slot = -1;
    for (uint32_t i = 0; i < s->options.schedules; i++) {
        if (m->pending[i].used && m->pending[i].id == (int)id) return fail(c, "id", "Scheduled transaction id already exists");
        if (!m->pending[i].used && slot < 0) slot = (int)i;
    }
    if (slot < 0) return fail(c, NULL, "Scheduled transaction capacity reached");
    const NtJson *j;
    uint32_t token;
    const NtJsonToken *command = token_of(a, "command", &j, &token);
    if (!command || command->type != NT_JSON_OBJECT) return fail(c, "command", "Scheduled command object required");
    const NtByteView text = nt_json_span(j, token);
    if (text.count >= 4096) return fail(c, "command", "Scheduled command exceeds 4095 bytes");
    if (!schedulable(s, j, token)) return fail(c, "command", "Operation is not schedulable");
    /* Validate against the current state, without the earlier queued owners. */
    Model *probe;
    NtResult r = scene_model_clone(s, m, &probe);
    if (r) return r;
    for (uint32_t i = 0; i < s->options.schedules; i++) {
        Pending *p = &probe->pending[i];
        if (p->used && (p->at_us < (uint64_t)at || (p->at_us == (uint64_t)at && p->sequence < m->next_sequence + 1))) {
            nt_heap_free(&s->allocator, p->command);
            memset(p, 0, sizeof *p);
        }
    }
    r = scene_probe(s, probe, j, token, "$.command");
    scene_model_destroy(s, probe);
    if (r) {
        s->error[0] = 0;
        return fail(c, "command", "Scheduled command fails validation against current state");
    }
    Pending *p = &m->pending[slot];
    p->command = nt_heap_strndup(&s->allocator, text.data, text.count);
    if (!p->command) return NT_RESULT_ALLOCATION_FAILED;
    p->used = true;
    p->id = (int)id;
    p->at_us = (uint64_t)at;
    p->sequence = ++m->next_sequence;
    p->length = text.count;
    return NT_RESULT_OK;
}

static NtResult op_cancel(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const int id = (int)nt_scene_integer(nt_scene_get(a, "id"));
    for (uint32_t i = 0; i < c->scene->options.schedules; i++) {
        Pending *p = &c->model->pending[i];
        if (p->used && p->id == id) {
            nt_heap_free(&c->scene->allocator, p->command);
            memset(p, 0, sizeof *p);
            return NT_RESULT_OK;
        }
    }
    return fail(c, "id", "Scheduled transaction not found");
}

static NtResult op_batch(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtScene *s = c->scene;
    Model *m = model_of(c);
    const NtJson *j;
    uint32_t token;
    const NtJsonToken *list = token_of(a, "commands", &j, &token);
    if (!list || list->type != NT_JSON_ARRAY || list->count > 64) return fail(c, "commands", "Batch requires at most 64 commands");
    char unless[SCENE_ID_BYTES + 1];
    if (text_of(a, "unless", unless, sizeof unless) && (scene_element(m, unless) || (s->in_trigger && scene_awaits(m, unless)))) return NT_RESULT_OK;
    const bool deferred = s->deferred, dirty = s->dirty_values;
    s->deferred = true;
    s->dirty_values = false;
    NtResult r = NT_RESULT_OK;
    uint32_t k = 0;
    for (uint32_t item = nt_json_first(j, token); item != NT_JSON_NONE && !r; item = nt_json_after(j, token, item), k++) {
        char at[96];
        snprintf(at, sizeof at, "%s.commands[%u]", c->at, k);
        if (nt_json_token(j, item)->type != NT_JSON_OBJECT) { r = scene_fail(s, at, "Batch entries must be objects"); break; }
        if (!schedulable(s, j, item) || nt_json_string_equal(j, nt_json_field(j, item, "op"), "batch")) {
            r = scene_fail(s, at, "Batch cannot contain clock, routing, reset or nested transactions");
            break;
        }
        r = scene_run(s, m, j, item, at, true);
    }
    const bool fire = s->dirty_values;
    s->deferred = deferred;
    s->dirty_values = dirty;
    if (!r && fire) {
        if (deferred) s->dirty_values = true;
        else if ((r = scene_values_tick(s, m))) scene_fail(s, c->at, "Batch trigger target rejected; transaction rolled back");
    }
    return r;
}

static NtResult op_emit(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    char event[SCENE_EVENT_BYTES];
    if (!text_of(a, "event", event, sizeof event) || !scene_event_path(event)) return fail(c, "event", "Host event path required");
    const double value = nt_scene_number(nt_scene_get(a, "value"));
    const NtJson *pj = NULL;
    uint32_t pt = 0;
    const NtJsonToken *payload = token_of(a, "payload", &pj, &pt);
    if (payload && !payload_ok(pj, pt)) return fail(c, "payload", "Host payload byte/node/depth/Unicode bounds");
    const NtResult r = scene_intent_raise(c->scene, model_of(c), event, value, payload ? pj : NULL, pt);
    return r ? fail(c, NULL, "Host event trigger rejected; transaction rolled back") : NT_RESULT_OK;
}

static NtResult op_ack(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const double id = nt_scene_number(nt_scene_get(a, "id"));
    if (!(id >= 1 && id == (double)(uint64_t)id)) return fail(c, "id", "Intent id required");
    for (uint32_t i = 0; i < c->scene->options.intents; i++) {
        Intent *q = &c->model->intents[i];
        if (q->used && q->id == (uint64_t)id) { nt_json_destroy(q->payload); memset(q, 0, sizeof *q); }
    }
    return NT_RESULT_OK;
}

/* Focus is tree state: it takes effect at the next render, once the
 * element has published geometry, and survives in snapshots as live state.
 * The request is held by the trial model, so a failed transaction drops it. */
static NtResult op_focus(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    char id[SCENE_ID_BYTES + 1];
    if (!text_of(a, "id", id, sizeof id) || !scene_element(c->model, id)) return fail(c, "id", "Unknown element");
    memcpy(c->model->focus, id, strlen(id) + 1);
    return NT_RESULT_OK;
}

/* ---- input and time as commands ---- */

#define IN_MODIFIERS "shift alt control super hyper meta caps-lock num-lock"
#define IN_FLD(n, t, fl, lo, hi, ch, help_) {.name = n, .type = t, .flags = fl, .minimum = lo, .maximum = hi, .choices = ch, .fallback = NULL, .help = help_, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0}
#define IN_MODS {.name = "modifiers", .type = NT_SCENE_CHOICE, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = IN_MODIFIERS, .fallback = NULL, .help = "The modifier keys held with it; absent is none.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 8, .property = 0}
static const NtSceneField pointer_fields[] = {
    IN_FLD("kind", NT_SCENE_CHOICE, NT_SCENE_REQUIRED, 0, 0, "down move up cancel", "A press, a move (a drag while a button is held), a release, or a cancelled gesture."),
    IN_FLD("x", NT_SCENE_INTEGER, NT_SCENE_BOUNDED, -65536, 65536, NULL, "Column, in cells of the last rendered frame."),
    IN_FLD("y", NT_SCENE_INTEGER, NT_SCENE_BOUNDED, -65536, 65536, NULL, "Row."),
    IN_FLD("button", NT_SCENE_CHOICE, 0, 0, 0, "primary middle secondary", "The button pressed or released, and the one held during a drag; absent is primary."),
    IN_FLD("held", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, "A move with the button held is a drag; a down holds it and an up releases it."),
    IN_FLD("id", NT_SCENE_INTEGER, NT_SCENE_BOUNDED, 0, 4294967295.0, NULL, "Pointer identity; zero is one pointer."),
    IN_MODS,
};
static const NtSceneField wheel_fields[] = {
    IN_FLD("x", NT_SCENE_INTEGER, NT_SCENE_BOUNDED, -65536, 65536, NULL, "Column the pointer is over, in cells of the last rendered frame."),
    IN_FLD("y", NT_SCENE_INTEGER, NT_SCENE_BOUNDED, -65536, 65536, NULL, "Row the pointer is over."),
    IN_FLD("dx", NT_SCENE_INTEGER, NT_SCENE_BOUNDED, -65536, 65536, NULL, "Steps turned sideways; positive is right."),
    IN_FLD("dy", NT_SCENE_INTEGER, NT_SCENE_BOUNDED, -65536, 65536, NULL, "Steps turned vertically; positive is down."),
    IN_MODS,
};
static const NtSceneField key_input_fields[] = {
    IN_FLD("key", NT_SCENE_STRING, NT_SCENE_REQUIRED | NT_SCENE_BOUNDED, 1, 16, NULL, "escape enter tab backspace insert delete home end page-up page-down up down left right f1..f12, or one character."),
    IN_MODS, IN_FLD("state", NT_SCENE_CHOICE, 0, 0, 0, "press repeat release", "Whether the key went down, repeats while held, or came up; absent is press."),
    IN_FLD("text", NT_SCENE_STRING, 0, 0, 0, NULL, "The text the key produces, when it produces any."),
};
static const NtSceneField text_input_fields[] = {
    IN_FLD("text", NT_SCENE_STRING, NT_SCENE_REQUIRED, 0, 0, NULL, "UTF-8, at most 512 bytes a command."),
};
static const NtSceneField time_fields[] = {
    IN_FLD("us", NT_SCENE_INTEGER, NT_SCENE_REQUIRED | NT_SCENE_BOUNDED, 0, LIMIT_EXACT, NULL, "The scene time to advance to, in microseconds; never earlier than now."),
    IN_FLD("motion", NT_SCENE_CHOICE, 0, 0, 0, "full reduced", "Whether animations play or show their settled state, for a person who asked for less motion; absent is full."),
};

static NtResult input_slot(NtSceneContext *c, SceneInput **out)
{
    *out = NULL;
    NtScene *s = c->scene;
    if (!s->inputs && !(s->inputs = nt_heap_alloc(&s->allocator, SCENE_INPUTS * sizeof *s->inputs))) return NT_RESULT_ALLOCATION_FAILED;
    if (s->input_count == SCENE_INPUTS) return fail(c, NULL, "Too many input commands in one transaction");
    *out = &s->inputs[s->input_count++];
    memset(*out, 0, sizeof **out);
    return NT_RESULT_OK;
}

static uint32_t input_modifiers(const NtSceneArgs *a)
{
    const NtSceneArg list = nt_scene_get(a, "modifiers");
    uint32_t m = 0;
    for (size_t i = 0; i < nt_scene_items(list); i++) m |= 1u << nt_scene_choice(nt_scene_item(list, i));
    return m;
}

static NtResult input_text(NtSceneContext *c, const NtSceneArgs *a, SceneInput *in)
{
    const NtByteView text = nt_scene_text(nt_scene_get(a, "text"));
    if (text.count > SCENE_INPUT_TEXT) return fail(c, "text", "Longer than 512 bytes; send it in several commands");
    if (text.count) memcpy(in->text, text.data, text.count);
    in->text_bytes = text.count;
    return NT_RESULT_OK;
}

static NtResult op_pointer(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    SceneInput *in;
    NtResult r = input_slot(c, &in);
    if (r) return r;
    static const NtEventKind kinds[] = {NT_EVENT_POINTER_DOWN, NT_EVENT_POINTER_MOVE, NT_EVENT_POINTER_UP, NT_EVENT_POINTER_CANCEL};
    static const uint32_t buttons[] = {NT_BUTTON_PRIMARY, NT_BUTTON_MIDDLE, NT_BUTTON_SECONDARY};
    const NtEventKind kind = kinds[nt_scene_choice(nt_scene_get(a, "kind"))];
    const uint32_t button = buttons[nt_scene_choice(nt_scene_get(a, "button"))], id = (uint32_t)nt_scene_integer(nt_scene_get(a, "id"));
    in->event.kind = kind;
    if (kind == NT_EVENT_POINTER_CANCEL) {
        in->event.data.pointer_cancel = (NtPointerCancel){.id = id ? id : 1, .reason = NT_CANCEL_HOST};
        return NT_RESULT_OK;
    }
    const bool held = kind == NT_EVENT_POINTER_DOWN || (kind == NT_EVENT_POINTER_MOVE && nt_scene_bool(nt_scene_get(a, "held")));
    in->event.data.pointer = (NtPointerInput){.id = id ? id : 1,
        .position = {(int32_t)nt_scene_integer(nt_scene_get(a, "x")), (int32_t)nt_scene_integer(nt_scene_get(a, "y"))}, .has_position = true,
        .button = kind == NT_EVENT_POINTER_MOVE ? 0 : button, .pressed = held ? button : 0, .modifiers = input_modifiers(a)};
    return NT_RESULT_OK;
}

static NtResult op_wheel(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    SceneInput *in;
    NtResult r = input_slot(c, &in);
    if (r) return r;
    in->event.kind = NT_EVENT_WHEEL;
    in->event.data.wheel = (NtWheelInput){.position = {(int32_t)nt_scene_integer(nt_scene_get(a, "x")), (int32_t)nt_scene_integer(nt_scene_get(a, "y"))},
                                          .dx = (int32_t)nt_scene_integer(nt_scene_get(a, "dx")), .dy = (int32_t)nt_scene_integer(nt_scene_get(a, "dy")),
                                          .modifiers = input_modifiers(a)};
    return NT_RESULT_OK;
}

static NtResult op_key(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    SceneInput *in;
    NtResult r = input_slot(c, &in);
    if (r) return r;
    const uint32_t code = scene_key_of(nt_scene_text(nt_scene_get(a, "key")));
    if (!code) return fail(c, "key", "Not a key name or one character");
    in->event.kind = NT_EVENT_KEY;
    in->event.data.key = (NtKeyInput){code, input_modifiers(a), (NtKeyState)nt_scene_choice(nt_scene_get(a, "state"))};
    return input_text(c, a, in);
}

static NtResult op_text(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    SceneInput *in;
    NtResult r = input_slot(c, &in);
    if (r) return r;
    in->event.kind = user ? NT_EVENT_PASTE : NT_EVENT_TEXT;
    return input_text(c, a, in);
}

static NtResult op_time(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    SceneInput *in;
    NtResult r = input_slot(c, &in);
    if (r) return r;
    in->time = true;
    in->now = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "us"));
    in->motion = nt_scene_choice(nt_scene_get(a, "motion")) ? NT_MOTION_REDUCED : NT_MOTION_FULL;
    return NT_RESULT_OK;
}

static NtResult op_remove(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    char id[SCENE_ID_BYTES + 1];
    if (!text_of(a, "id", id, sizeof id) || !scene_element(c->model, id)) return fail(c, "id", "Unknown element");
    return scene_element_remove(c->scene, c->model, id);
}

/* A full initial scene: every element, value,
 * rule, schedule, event and resource goes, the clock returns to zero and
 * the scene realizes into a new tree at commit. */
static NtResult op_reset(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)a;
    (void)user;
    scene_model_reset(c->scene, model_of(c));
    return model_of(c)->fresh_tree ? NT_RESULT_OK : NT_RESULT_ALLOCATION_FAILED;
}

static NtResult op_remove_resource(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    char id[SCENE_ID_BYTES + 1];
    if (!text_of(a, "id", id, sizeof id)) return fail(c, "id", "Resource id required");
    return scene_resource_remove(c->scene, c->model, id, c->at);
}

/* ---- style rules ---- */

void scene_style_clear(StyleRule *r)
{
    nt_json_destroy(r->command);
    nt_json_destroy(r->style);
    nt_condition_destroy(r->when);
    nt_expression_destroy(r->guard);
    memset(r, 0, sizeof *r);
}

NtResult scene_style_clone(const StyleRule *src, StyleRule *out)
{
    *out = *src;
    out->command = out->style = NULL;
    out->when = NULL;
    out->guard = NULL;
    NtResult r = nt_json_parse(NULL, nt_json_text(src->command), NULL, &out->command, NULL);
    if (!r) r = nt_json_parse(NULL, nt_json_text(src->style), NULL, &out->style, NULL);
    if (!r && src->when) r = nt_condition_clone(src->when, &out->when);
    if (!r && src->guard) r = nt_expression_clone(src->guard, &out->guard);
    if (r) scene_style_clear(out);
    return r;
}

bool scene_styles_any(const NtScene *s, const Model *m)
{
    for (uint32_t i = 0; i < s->options.style_rules; i++) if (m->styles[i].used) return true;
    return false;
}

/* Guards read the settled values; they carry no event. */
NtResult scene_styles_tick(NtScene *s, Model *m)
{
    NtJsonWriter *w = NULL;
    NtResult r = NT_RESULT_OK;
    Model *saved = s->eval;
    s->eval = m;
    for (uint32_t i = 0; i < s->options.style_rules && !r; i++) {
        StyleRule *rule = &m->styles[i];
        if (!rule->used) continue;
        if (rule->guard) {
            if (!w && (r = nt_json_writer_create(nt_allocator_arg(&s->allocator), 0, &w))) break;
            nt_json_writer_reset(w);
            const NtByteView v = nt_expression_evaluate(rule->guard, m->store, NULL, scene_host(s), w) ? (NtByteView){0} :
                                 nt_json_writer_view(w);
            if (v.count == 4 && !memcmp(v.data, "true", 4)) rule->truth = true;
            else if (v.count == 5 && !memcmp(v.data, "false", 5)) rule->truth = false;
            else r = scene_fail(s, "style rule", "Appearance guard rejected");
        } else rule->truth = rule->when ? nt_condition_evaluate(rule->when, m->store, NULL) : true;
    }
    s->eval = saved;
    nt_json_writer_destroy(w);
    return r;
}

static int tristate(const NtSceneArg states, const char *name)
{
    const NtSceneArg a = nt_scene_member(states, name);
    return nt_scene_present(a) ? nt_scene_bool(a) : -1;
}

static NtResult op_style_rule(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtScene *s = c->scene;
    Model *m = model_of(c);
    const NtAllocator *alloc = nt_allocator_arg(&s->allocator);
    const int id = (int)nt_scene_integer(nt_scene_get(a, "id"));
    int slot = s->restore_slot;
    if (slot < 0) {
        for (uint32_t i = 0; i < s->options.style_rules; i++) if (m->styles[i].used && m->styles[i].id == id) { slot = (int)i; break; }
        if (slot < 0) for (uint32_t i = 0; i < s->options.style_rules; i++) if (!m->styles[i].used) { slot = (int)i; break; }
    }
    if (slot < 0) return fail(c, NULL, "Style rule capacity reached");
    StyleRule r;
    memset(&r, 0, sizeof r);
    r.used = true;
    r.id = id;
    r.priority = (int)nt_scene_integer(nt_scene_get(a, "priority"));
    r.enabled = !nt_scene_present(nt_scene_get(a, "enabled")) || nt_scene_bool(nt_scene_get(a, "enabled"));
    const NtSceneArg selector = nt_scene_get(a, "selector");
    const NtByteView op = nt_scene_text(nt_scene_member(selector, "op")), element = nt_scene_text(nt_scene_member(selector, "id")),
                     role = nt_scene_text(nt_scene_member(selector, "role"));
    if (!op.count || op.count >= sizeof r.op || element.count >= sizeof r.element || role.count >= sizeof r.role)
        return fail(c, "selector", "Invalid selector op, identity or role");
    memcpy(r.op, op.data, op.count);
    memcpy(r.element, element.data, element.count);
    memcpy(r.role, role.data, role.count);
    const NtSceneArg states = nt_scene_member(selector, "states");
    r.selected = tristate(states, "selected");
    r.checked = tristate(states, "checked");
    r.focused = tristate(states, "focused");
    r.hovered = tristate(states, "hovered");
    r.pressed = tristate(states, "pressed");
    const NtJson *sj;
    uint32_t st;
    const NtJsonToken *style = token_of(a, "style", &sj, &st);
    if (!style || style->type != NT_JSON_OBJECT || !style->count) return fail(c, "style", "Nonempty supported appearance object required");
    for (uint32_t key = nt_json_first(sj, st); key != NT_JSON_NONE; key = nt_json_after(sj, st, key)) {
        char name[96], where[160];
        nt_json_string(sj, key, name, sizeof name, NULL);
        snprintf(where, sizeof where, "%s.style.%s", c->at, name);
        bool numeric;
        if (scene_check_field(s, m, r.op, name, NULL, 0, where, &numeric)) return NT_RESULT_INVALID_ARGUMENT;
        const uint32_t value = key + 1, path = nt_json_field(sj, value, "path");
        if (nt_json_token(sj, value)->type == NT_JSON_OBJECT && path != NT_JSON_NONE) {
            static const char *const keys[] = {"inputMin", "inputMax", "outputMin", "outputMax"};
            char text[NT_DATA_PATH_BYTES];
            double v[4];
            if (!numeric || nt_json_token(sj, value)->count != 5 || nt_json_string(sj, path, text, sizeof text, NULL) ||
                nt_store_find(m->store, text) == NT_JSON_NONE || nt_store_kind(m->store, nt_store_find(m->store, text)) != NT_DATA_NUMBER)
                return scene_fail(s, where, "Mapped style needs a number field and a number value");
            for (int k = 0; k < 4; k++) {
                const NtJsonToken *t = nt_json_token(sj, nt_json_field(sj, value, keys[k]));
                if (!t || t->type != NT_JSON_NUMBER || !(t->number >= -1e6 && t->number <= 1e6)) return scene_fail(s, where, "Invalid mapping");
                v[k] = t->number;
            }
            if (v[0] >= v[1]) return scene_fail(s, where, "inputMin must be below inputMax");
        } else if (scene_check_field(s, m, r.op, name, sj, value, where, NULL)) return NT_RESULT_INVALID_ARGUMENT;
    }
    const NtJson *wj = NULL, *gj = NULL;
    uint32_t wt = 0, gt = 0;
    const bool when = token_of(a, "when", &wj, &wt) != NULL, guard = token_of(a, "whenExpression", &gj, &gt) != NULL;
    if (when && guard) return fail(c, NULL, "Choose condition tree OR typed appearance guard");
    if (when && nt_condition_compile(alloc, m->store, wj, wt, &r.when)) return fail(c, "when", "Invalid appearance condition tree");
    if (guard && (scene_expression_compile(s, m->store, NT_EXPRESSION_DATA, gj, gt, &r.guard) ||
                  nt_expression_uses_intent(r.guard))) {
        scene_style_clear(&r);
        return fail(c, "whenExpression", "Invalid typed appearance guard; event payloads require trigger routing");
    }
    r.truth = !when && !guard;
    NtJsonWriter *w;
    NtResult result = nt_json_writer_create(alloc, 0, &w);
    if (!result) {
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "op");
        nt_json_write_text(w, "style-rule");
        for (uint32_t key = nt_json_first(a->json, a->object); key != NT_JSON_NONE; key = nt_json_after(a->json, a->object, key)) {
            char name[96];
            nt_json_string(a->json, key, name, sizeof name, NULL);
            nt_json_write_key(w, name);
            nt_json_write_raw(w, nt_json_span(a->json, key + 1));
        }
        nt_json_write_end(w);
        result = nt_json_parse(alloc, nt_json_writer_view(w), NULL, &r.command, NULL);
        nt_json_writer_destroy(w);
    }
    if (!result) result = nt_json_parse(alloc, nt_json_span(sj, st), NULL, &r.style, NULL);
    if (result) { scene_style_clear(&r); return result; }
    scene_style_clear(&m->styles[slot]);
    m->styles[slot] = r;
    return NT_RESULT_OK;
}

static NtResult op_remove_style(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const int id = (int)nt_scene_integer(nt_scene_get(a, "id"));
    for (uint32_t i = 0; i < c->scene->options.style_rules; i++)
        if (c->model->styles[i].used && c->model->styles[i].id == id) { scene_style_clear(&c->model->styles[i]); return NT_RESULT_OK; }
    return fail(c, "id", "Style rule not found or invalid removal");
}

void scene_write_styles(NtScene *s, const Model *m, NtJsonWriter *w, bool snapshot)
{
    nt_json_write_begin(w, '[');
    for (uint32_t i = 0; i < s->options.style_rules; i++) {
        const StyleRule *r = &m->styles[i];
        if (!r->used) continue;
        nt_json_write_begin(w, '{');
        if (snapshot) {
            nt_json_write_key(w, "slot"); nt_json_write_integer(w, i);
            nt_json_write_key(w, "command"); nt_json_write_raw(w, nt_json_text(r->command));
            nt_json_write_key(w, "truth"); nt_json_write_bool(w, r->truth);
        } else {
            nt_json_write_key(w, "id"); nt_json_write_integer(w, r->id);
            nt_json_write_key(w, "priority"); nt_json_write_integer(w, r->priority);
            nt_json_write_key(w, "enabled"); nt_json_write_bool(w, r->enabled);
            nt_json_write_key(w, "guard"); nt_json_write_bool(w, r->truth);
            nt_json_write_key(w, "conditionNodes"); nt_json_write_integer(w, r->guard ? 1 : (int64_t)nt_condition_nodes(r->when));
            if (r->guard) { nt_json_write_key(w, "guardExpressionNodes"); nt_json_write_integer(w, (int64_t)nt_expression_nodes(r->guard)); }
        }
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
}

/* ---- trigger snapshots ---- */

void scene_trigger_snapshot(const Trigger *t, NtJsonWriter *w)
{
    nt_json_write_key(w, "command");
    nt_json_write_raw(w, nt_json_text(t->command));
    nt_json_write_key(w, "lastTruth"); nt_json_write_bool(w, t->last_truth);
    nt_json_write_key(w, "pending"); nt_json_write_bool(w, t->pending);
    nt_json_write_key(w, "pendingTruth"); nt_json_write_bool(w, t->pending_truth);
    nt_json_write_key(w, "hasFired"); nt_json_write_bool(w, t->has_fired);
    nt_json_write_key(w, "pendingUs"); nt_json_write_integer(w, (int64_t)t->pending_us);
    nt_json_write_key(w, "lastFireUs"); nt_json_write_integer(w, (int64_t)t->last_fire_us);
    nt_json_write_key(w, "pendingIntent"); nt_json_write_integer(w, (int64_t)t->pending_intent);
    nt_json_write_key(w, "lastIntent"); nt_json_write_integer(w, (int64_t)t->last_intent);
    nt_json_write_key(w, "fireCount"); nt_json_write_integer(w, (int64_t)t->fire_count);
    nt_json_write_key(w, "conditions");
    nt_json_write_begin(w, '[');
    bool states[NT_CONDITION_NODES];
    const size_t n = nt_condition_state(t->condition, states, NT_CONDITION_NODES);
    for (size_t i = 0; i < n && i < NT_CONDITION_NODES; i++) nt_json_write_bool(w, states[i]);
    nt_json_write_end(w);
}

static bool flag(const NtJson *j, uint32_t at, const char *name, bool *out)
{
    const NtJsonToken *t = nt_json_token(j, nt_json_field(j, at, name));
    if (!t || (t->type != NT_JSON_TRUE && t->type != NT_JSON_FALSE)) return false;
    *out = t->type == NT_JSON_TRUE;
    return true;
}

static bool count(const NtJson *j, uint32_t at, const char *name, double max, uint64_t *out)
{
    const NtJsonToken *t = nt_json_token(j, nt_json_field(j, at, name));
    if (!t || t->type != NT_JSON_NUMBER || t->number < 0 || t->number > max || t->number != (double)(uint64_t)t->number) return false;
    *out = (uint64_t)t->number;
    return true;
}

NtResult scene_trigger_restore(NtScene *s, Model *m, const NtJson *j, uint32_t record)
{
    uint64_t slot, pending_us, last_fire, pending_intent, last_intent, fires;
    bool last, pending, pending_truth, fired;
    const uint32_t command = nt_json_field(j, record, "command"), conditions = nt_json_field(j, record, "conditions");
    if (!count(j, record, "slot", s->options.triggers - 1, &slot) || m->triggers[slot].used || command == NT_JSON_NONE ||
        !nt_json_string_equal(j, nt_json_field(j, command, "op"), "trigger") ||
        !flag(j, record, "lastTruth", &last) || !flag(j, record, "pending", &pending) ||
        !flag(j, record, "pendingTruth", &pending_truth) || !flag(j, record, "hasFired", &fired) ||
        !count(j, record, "pendingUs", (double)m->time, &pending_us) || !count(j, record, "lastFireUs", (double)m->time, &last_fire) ||
        !count(j, record, "pendingIntent", LIMIT_EXACT, &pending_intent) || !count(j, record, "lastIntent", LIMIT_EXACT, &last_intent) ||
        !count(j, record, "fireCount", LIMIT_EXACT, &fires) || conditions == NT_JSON_NONE ||
        nt_json_token(j, conditions)->type != NT_JSON_ARRAY)
        return scene_fail(s, "$.triggers", "Invalid trigger record");
    for (uint32_t i = 0; i < s->options.triggers; i++) {
        const uint32_t id_at = nt_json_field(j, command, "id");
        if (m->triggers[i].used && id_at != NT_JSON_NONE && (double)m->triggers[i].id == nt_json_token(j, id_at)->number)
            return scene_fail(s, "$.triggers", "Duplicate trigger id");
    }
    /* Re-register from the authored command into its slot, through the op. */
    s->restore_slot = (int)slot;
    const NtResult r = scene_run(s, m, j, command, "$.triggers", true);
    s->restore_slot = -1;
    if (r) return r;
    if (!m->triggers[slot].used) return scene_fail(s, "$.triggers", "Trigger op did not restore the rule");
    Trigger *t = &m->triggers[slot];
    bool states[NT_CONDITION_NODES];
    size_t n = 0;
    for (uint32_t item = nt_json_first(j, conditions); item != NT_JSON_NONE; item = nt_json_after(j, conditions, item)) {
        const NtJsonToken *b = nt_json_token(j, item);
        if (n >= NT_CONDITION_NODES || (b->type != NT_JSON_TRUE && b->type != NT_JSON_FALSE)) return scene_fail(s, "$.triggers", "Invalid trigger record");
        states[n++] = b->type == NT_JSON_TRUE;
    }
    if (nt_condition_restore(t->condition, states, n) && (t->condition || n)) return scene_fail(s, "$.triggers", "Invalid trigger record");
    t->last_truth = last;
    t->pending = pending;
    t->pending_truth = pending_truth;
    t->has_fired = fired;
    t->pending_us = pending_us;
    t->last_fire_us = last_fire;
    t->pending_intent = pending_intent;
    t->last_intent = last_intent;
    t->fire_count = fires;
    return NT_RESULT_OK;
}

void scene_write_triggers(NtScene *s, const Model *m, NtJsonWriter *w)
{
    nt_json_write_begin(w, '[');
    for (uint32_t i = 0; i < s->options.triggers; i++) {
        const Trigger *t = &m->triggers[i];
        if (!t->used) continue;
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "id"); nt_json_write_integer(w, t->id);
        nt_json_write_key(w, "conditionNodes"); nt_json_write_integer(w, t->guard ? 1 : (int64_t)nt_condition_nodes(t->condition));
        nt_json_write_key(w, "truth"); nt_json_write_bool(w, t->last_truth);
        nt_json_write_key(w, "pending"); nt_json_write_bool(w, t->pending);
        nt_json_write_key(w, "fireCount"); nt_json_write_integer(w, (int64_t)t->fire_count);
        nt_json_write_key(w, "lastFireUs"); nt_json_write_integer(w, (int64_t)t->last_fire_us);
        nt_json_write_key(w, "event"); nt_json_write_text(w, t->event);
        nt_json_write_key(w, "lastIntent"); nt_json_write_integer(w, (int64_t)t->last_intent);
        nt_json_write_key(w, "pendingIntent"); nt_json_write_integer(w, (int64_t)t->pending_intent);
        nt_json_write_key(w, "valueSource");
        nt_json_write_text(w, t->formula || t->data ? "expression" : t->from_intent ? "intentValue" : "constant");
        nt_json_write_key(w, "expressionNodes");
        nt_json_write_integer(w, (int64_t)(nt_expression_nodes(t->formula) + nt_expression_nodes(t->data)));
        if (t->guard) { nt_json_write_key(w, "guardExpressionNodes"); nt_json_write_integer(w, (int64_t)nt_expression_nodes(t->guard)); }
        nt_json_write_key(w, "commands"); nt_json_write_integer(w, t->commands ? (int64_t)nt_json_token(t->commands, 0)->count : 0);
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
}

/* ---- vocabulary ---- */

#define F(name_, type_, flags_, lo, hi, choices_, help_) {.name = name_, .type = type_, .flags = flags_, .minimum = lo, .maximum = hi, .choices = choices_, .fallback = NULL, .help = help_, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0}
enum { R = NT_SCENE_REQUIRED, B = NT_SCENE_BOUNDED };

static const NtSceneField define_fields[] = {
    F("path", NT_SCENE_PATH, R | B, 1, 127, NULL, "Absolute value identity beginning with /, at most 127 bytes; unique."),
    F("value", NT_SCENE_JSON, 0, 0, 0, NULL, "Initial value. A number within +-1e12 (0 when absent); other kinds require one of their type."),
    F("type", NT_SCENE_CHOICE, 0, 0, 0, "number boolean string json", "Value kind; inferred from value when absent, number without one."),
    F("readonly", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, "Reject set and trigger writes."),
    F("binding", NT_SCENE_JSON, 0, 0, 0, NULL, "{\"element\":id,\"field\":name}: writes of the value set that element field."),
};
static const NtSceneField set_fields[] = {
    F("path", NT_SCENE_PATH, R | B, 1, 127, NULL, "An existing, writable value."),
    F("value", NT_SCENE_JSON, 0, 0, 0, NULL, "A literal of the value's kind."),
    F("expression", NT_SCENE_JSON, 0, 0, 0, NULL, "Numeric formula, or data expression, evaluated once now."),
    F("intentId", NT_SCENE_NUMBER, 0, 0, 0, NULL, "A retained event the expression may read."),
};
static const NtSceneField bind_fields[] = {
    F("path", NT_SCENE_PATH, R | B, 1, 127, NULL, "An existing value."),
    F("binding", NT_SCENE_JSON, R, 0, 0, NULL, "{\"element\":id,\"field\":name} or null to unbind."),
};
static const NtSceneField path_fields[] = {
    F("path", NT_SCENE_PATH, R | B, 1, 127, NULL, "The value to remove; refused while referenced."),
};
static const NtSceneField trigger_fields[] = {
    F("id", NT_SCENE_INTEGER, R | B, 1, 65535, NULL, "Stable rule identity; reauthoring replaces the rule in its slot."),
    F("source", NT_SCENE_PATH, B, 1, 127, NULL, "Scalar form: the number value compared with threshold."),
    F("target", NT_SCENE_PATH, B, 1, 127, NULL, "The value written when the rule fires. Required unless commands are given."),
    F("comparison", NT_SCENE_CHOICE, 0, 0, 0, "above below equal", "Scalar form comparison (above when absent)."),
    F("threshold", NT_SCENE_NUMBER, B, -1000000, 1000000, NULL, "Scalar form threshold."),
    F("hysteresis", NT_SCENE_NUMBER, B, 0, 1000000, NULL, "Scalar form Schmitt band while true."),
    F("value", NT_SCENE_NUMBER, B, -1000000, 1000000, NULL, "Constant operand of the action (0 when absent)."),
    F("valueFrom", NT_SCENE_CHOICE, 0, 0, 0, "intentValue", "Take the operand from the triggering event's value."),
    F("expression", NT_SCENE_JSON, 0, 0, 0, NULL, "Operand formula (numeric, else data); required for typed targets."),
    F("action", NT_SCENE_CHOICE, 0, 0, 0, "set increment", "Write the operand, or add it (set when absent)."),
    F("debounceMs", NT_SCENE_NUMBER, B, 0, 86400000, NULL, "Truth must hold this long before firing."),
    F("cooldownMs", NT_SCENE_NUMBER, B, 0, 86400000, NULL, "Minimum time between firings."),
    F("when", NT_SCENE_JSON, 0, 0, 0, NULL, "Condition tree instead of the scalar form."),
    F("whenExpression", NT_SCENE_JSON, 0, 0, 0, NULL, "Boolean data expression instead of the scalar form."),
    F("edge", NT_SCENE_CHOICE, 0, 0, 0, "rising falling change level", "When truth arms the rule (rising when absent)."),
    F("event", NT_SCENE_STRING, B, 0, 127, NULL, "Fire once per matching event path; requires rising."),
    {.name = "commands", .type = NT_SCENE_COMMAND, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL,
     .help = "Commands run when the rule fires, after its write, without a nested tick.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 16, .property = 0},
};
static const NtSceneField id_fields[] = {
    F("id", NT_SCENE_INTEGER, R | B, 1, 65535, NULL, "The rule identity."),
};
static const NtSceneField schedule_fields[] = {
    F("id", NT_SCENE_INTEGER, R | B, 0, 65535, NULL, "Nonzero schedule identity, unique among pending ones."),
    F("atUs", NT_SCENE_INTEGER, R | B, 0, LIMIT_EXACT, NULL, "Absolute scene time, not before now; runs at the first step at or after it."),
    F("command", NT_SCENE_JSON, R, 0, 0, NULL, "One command object (batch allowed), validated against the current state now."),
};
static const NtSceneField cancel_fields[] = {
    F("id", NT_SCENE_INTEGER, R | B, 0, 65535, NULL, "A pending schedule."),
};
static const NtSceneField batch_fields[] = {
    F("commands", NT_SCENE_JSON, R, 0, 0, NULL, "At most 64 command objects, run with one value tick at the end."),
    F("unless", NT_SCENE_STRING, B, 1, 63, NULL, "An element id: nothing runs while the scene has that element."),
};
static const NtSceneField emit_fields[] = {
    F("event", NT_SCENE_STRING, R | B, 1, 127, NULL, "Event path: /segment/... of A-Z a-z 0-9 _ - . ."),
    F("value", NT_SCENE_NUMBER, B, -1000000, 1000000, NULL, "Numeric value (0 when absent)."),
    F("payload", NT_SCENE_JSON, 0, 0, 0, NULL, "Bounded JSON payload: 4095 bytes, 128 tokens, 8 levels."),
};
static const NtSceneField ack_fields[] = {
    F("id", NT_SCENE_NUMBER, R | B, 1, LIMIT_EXACT, NULL, "Delivered event to retire."),
};
static const NtSceneField state_fields[] = {
    F("selected", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, "Match the node's selected property."),
    F("checked", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, "Match the node's checked property."),
    F("focused", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, "Match tree focus."),
    F("hovered", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, "Match the element under the latest positioned pointer event."),
    F("pressed", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, "Match the element a held pointer press went down on."),
};
static const NtSceneField selector_fields[] = {
    F("op", NT_SCENE_STRING, R | B, 1, 95, NULL, "The element op the rule styles."),
    F("id", NT_SCENE_STRING, B, 0, 63, NULL, "One element."),
    F("role", NT_SCENE_STRING, B, 0, 63, NULL, "Elements with this role."),
    {.name = "states", .type = NT_SCENE_OBJECT, .flags = 0, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "Required states; absent ones match either.", .fields = state_fields, .field_count = 5, .min_items = 0, .max_items = 0, .property = 0},
};
static const NtSceneField style_rule_fields[] = {
    F("id", NT_SCENE_INTEGER, R | B, 1, 65535, NULL, "Stable rule identity; reauthoring replaces it in its slot."),
    {.name = "selector", .type = NT_SCENE_OBJECT, .flags = R, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "Which elements the rule styles.", .fields = selector_fields, .field_count = 4, .min_items = 0, .max_items = 0, .property = 0},
    F("style", NT_SCENE_JSON, R, 0, 0, NULL,
      "Field values: a literal of the field's type, or {path,inputMin,inputMax,outputMin,outputMax} mapping a number value."),
    F("priority", NT_SCENE_INTEGER, B, -32768, 32767, NULL, "Higher wins per field; later slots win ties."),
    F("enabled", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, "Active (true when absent)."),
    F("when", NT_SCENE_JSON, 0, 0, 0, NULL, "Condition tree guard."),
    F("whenExpression", NT_SCENE_JSON, 0, 0, 0, NULL, "Boolean data expression guard."),
};
static const NtSceneField remove_fields[] = {
    F("id", NT_SCENE_ELEMENT, R, 0, 0, NULL, "Element to remove with its descendants. In a rule's commands, one that is gone already changes nothing."),
};
static const NtSceneField focus_fields[] = {
    F("id", NT_SCENE_ELEMENT, R, 0, 0, NULL, "Element to focus at the next render. In a rule's commands, one that is gone changes nothing."),
};
static const NtSceneField remove_resource_fields[] = {
    F("id", NT_SCENE_STRING, R, 0, 0, NULL, "Resource to remove; no element or resource may still name it."),
};

NtResult scene_register_values(NtScene *s)
{
    const NtSceneOp ops[] = {
        {.name = "define", .help = "Create a typed value.", .kind = NT_SCENE_OP_COMMAND, .fields = define_fields, .field_count = 5, .check = NULL, .apply = op_define, .user = NULL, .flags = 0, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
        {.name = "set", .help = "Write a value and run one value tick.", .kind = NT_SCENE_OP_COMMAND, .fields = set_fields, .field_count = 4, .check = NULL, .apply = op_set, .user = NULL, .flags = 0, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
        {.name = "bind", .help = "Bind a value to an element field, or unbind.", .kind = NT_SCENE_OP_COMMAND, .fields = bind_fields, .field_count = 2, .check = NULL, .apply = op_bind, .user = NULL, .flags = 0, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
        {.name = "remove-value", .help = "Remove an unreferenced value.", .kind = NT_SCENE_OP_COMMAND, .fields = path_fields, .field_count = 1, .check = NULL, .apply = op_remove_value, .user = NULL, .flags = 0, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
        {.name = "trigger", .help = "Register a rule that writes a value or runs commands when its condition holds.", .kind = NT_SCENE_OP_COMMAND,
         .fields = trigger_fields, .field_count = sizeof trigger_fields / sizeof *trigger_fields, .check = NULL, .apply = op_trigger, .user = NULL, .flags = 0, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
        {.name = "remove-trigger", .help = "Remove a rule.", .kind = NT_SCENE_OP_COMMAND, .fields = id_fields, .field_count = 1, .check = NULL, .apply = op_remove_trigger, .user = NULL, .flags = 0, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
        {.name = "schedule", .help = "Run one command at a future time.", .kind = NT_SCENE_OP_COMMAND, .fields = schedule_fields, .field_count = 3, .check = NULL, .apply = op_schedule, .user = NULL,
         .flags = NT_SCENE_OP_TOP_LEVEL, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
        {.name = "cancel-schedule", .help = "Cancel a pending command.", .kind = NT_SCENE_OP_COMMAND, .fields = cancel_fields, .field_count = 1, .check = NULL, .apply = op_cancel, .user = NULL,
         .flags = NT_SCENE_OP_TOP_LEVEL, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
        {.name = "batch", .help = "Run commands with one deferred value tick.", .kind = NT_SCENE_OP_COMMAND, .fields = batch_fields, .field_count = 2, .check = NULL, .apply = op_batch, .user = NULL, .flags = 0, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
        {.name = "emit-intent", .help = "Deliver a host event to event rules, then run one value tick.", .kind = NT_SCENE_OP_COMMAND, .fields = emit_fields, .field_count = 3,
         .check = NULL, .apply = op_emit, .user = NULL, .flags = 0, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
        {.name = "ack-intent", .help = "Retire a delivered event.", .kind = NT_SCENE_OP_COMMAND, .fields = ack_fields, .field_count = 1, .check = NULL, .apply = op_ack, .user = NULL, .flags = 0, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
        {.name = "style-rule", .help = "Override element fields while a guard holds, by selector and priority.", .kind = NT_SCENE_OP_COMMAND,
         .fields = style_rule_fields, .field_count = 7, .check = NULL, .apply = op_style_rule, .user = NULL, .flags = 0, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
        {.name = "remove-style-rule", .help = "Remove a style rule.", .kind = NT_SCENE_OP_COMMAND, .fields = id_fields, .field_count = 1, .check = NULL, .apply = op_remove_style, .user = NULL, .flags = 0, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
        {.name = "remove", .help = "Remove an element and its descendants.", .kind = NT_SCENE_OP_COMMAND, .fields = remove_fields, .field_count = 1, .check = NULL, .apply = op_remove, .user = NULL, .flags = 0, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
        {.name = "focus", .help = "Move focus to an element at the next render.", .kind = NT_SCENE_OP_COMMAND, .fields = focus_fields, .field_count = 1, .check = NULL, .apply = op_focus, .user = NULL, .flags = 0,
         .realizes = "nt_tree_set_focus", .save = NULL, .load = NULL, .collect = NULL},
#define INPUT_OP(name_, help_, fields_, apply_, user_) {.name = name_, .help = help_, .kind = NT_SCENE_OP_COMMAND, .fields = fields_, .field_count = sizeof fields_ / sizeof *fields_, .check = NULL, .apply = apply_, .user = user_, .flags = NT_SCENE_OP_TOP_LEVEL, .realizes = "nt_scene_dispatch", .save = NULL, .load = NULL, .collect = NULL}
        INPUT_OP("pointer", "Pointer input, routed through the last rendered frame once the transaction commits.", pointer_fields, op_pointer, NULL),
        INPUT_OP("wheel", "Wheel input at a cell.", wheel_fields, op_wheel, NULL),
        INPUT_OP("key", "A key press, repeat or release, with the text it produces.", key_input_fields, op_key, NULL),
        INPUT_OP("text", "Typed text for the focused element.", text_input_fields, op_text, NULL),
        INPUT_OP("paste", "Pasted text for the focused element.", text_input_fields, op_text, (void *)1),
        INPUT_OP("time", "Advance the scene clock to a time, as nt_scene_advance does.", time_fields, op_time, NULL),
        {.name = "remove-resource", .help = "Remove a resource no element or resource names.", .kind = NT_SCENE_OP_COMMAND, .fields = remove_resource_fields, .field_count = 1,
         .check = NULL, .apply = op_remove_resource, .user = NULL, .flags = 0, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
        {.name = "reset", .help = "Return to a full initial scene: no elements, values, rules, schedules, events or resources, time zero, a new tree.",
         .kind = NT_SCENE_OP_COMMAND, .fields = NULL, .field_count = 0, .check = NULL, .apply = op_reset, .user = NULL, .flags = NT_SCENE_OP_TOP_LEVEL, .realizes = NULL, .save = NULL, .load = NULL, .collect = NULL},
    };
    for (size_t i = 0; i < sizeof ops / sizeof *ops; i++) {
        const NtResult r = nt_scene_register(s, &ops[i]);
        if (r) return r;
    }
    return NT_RESULT_OK;
}
