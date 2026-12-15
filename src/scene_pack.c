/* Component packs: named, versioned sets of ready components in the scene
 * vocabulary (docs/PACKS.md, format nocturne.pack.v1). A pack is
 * vocabulary, like an op or a callback: it lives beside the model, never in
 * it, so snapshots, reset and restore leave packs alone. The place op
 * expands one component into ordinary commands inside its transaction. */
#include "scene_internal.h"

#include <nocturne/page_palette.h>

#include <stdio.h>
#include <string.h>

enum { PACK_NAME_BYTES = 64, PACK_COMPONENTS_MAX = 1024, PACK_SIZE_MAX = 1000, PACK_RULE_ID_TOP = 65535 };

static const NtJsonLimits pack_limits = {.bytes = 16u << 20, .tokens = 1u << 21, .depth = 40};

/* ---- names and tokens ---- */

static bool pack_name_valid(const char *name)
{
    const size_t n = strlen(name);
    if (!n || n >= PACK_NAME_BYTES) return false;
    for (size_t i = 0; i < n; i++) {
        const char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    }
    return true;
}

static bool param_name_valid(const char *name, size_t n)
{
    if (!n || n >= PACK_NAME_BYTES) return false;
    for (size_t i = 0; i < n; i++) {
        const char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) return false;
    }
    return true;
}

typedef enum TokenKind { TOKEN_NONE, TOKEN_ID, TOKEN_ROLE, TOKEN_PARAM, TOKEN_DOLLAR, TOKEN_BAD } TokenKind;

typedef struct Token {
    TokenKind kind;
    const char *rest;           /* TOKEN_ID: what follows "$id"; TOKEN_DOLLAR: the text after the first $ */
    int role, alpha;            /* TOKEN_ROLE: the NtPageRole and alpha (0..255), or -1 for none */
    const char *param;          /* TOKEN_PARAM: the name, param_length bytes */
    size_t param_length;
} Token;

static int hex_digit(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* What a string that may begin with $ is. Strings are compared whole: a
 * token is never found inside text. */
static Token token_of(const char *text)
{
    Token t = {TOKEN_NONE, NULL, -1, -1, NULL, 0};
    if (text[0] != '$') return t;
    if (text[1] == '$') { t.kind = TOKEN_DOLLAR; t.rest = text + 1; return t; }
    if (!strncmp(text, "$id", 3) && (text[3] == 0 || text[3] == '-')) { t.kind = TOKEN_ID; t.rest = text + 3; return t; }
    if (text[1] == '(') {
        const char *close = strchr(text + 2, ')');
        if (close && close[1] == 0 && param_name_valid(text + 2, (size_t)(close - text - 2))) {
            t.kind = TOKEN_PARAM;
            t.param = text + 2;
            t.param_length = (size_t)(close - text - 2);
            return t;
        }
        t.kind = TOKEN_BAD;
        return t;
    }
    const char *slash = strchr(text, '/');
    const size_t n = slash ? (size_t)(slash - text - 1) : strlen(text + 1);
    for (int role = 0; role < NT_PAGE_ROLES; role++) {
        const char *name = nt_page_role_name((NtPageRole)role);
        if (strlen(name) != n || strncmp(text + 1, name, n)) continue;
        if (slash) {
            const int high = hex_digit(slash[1]), low = high < 0 ? -1 : hex_digit(slash[2]);
            if (high < 0 || low < 0 || slash[3]) break;
            t.alpha = high * 16 + low;
        }
        t.kind = TOKEN_ROLE;
        t.role = role;
        return t;
    }
    t.kind = TOKEN_BAD;
    return t;
}

/* ---- reading the pack document ---- */

static bool text_of(const NtJson *j, uint32_t token, char *out, size_t capacity)
{
    out[0] = 0;
    return token != NT_JSON_NONE && nt_json_token(j, token)->type == NT_JSON_STRING && !nt_json_string(j, token, out, capacity, NULL);
}

static bool is_type(const NtJson *j, uint32_t token, NtJsonType type)
{
    return token != NT_JSON_NONE && nt_json_token(j, token)->type == type;
}

/* A string token decoded into memory of the scene's allocator; NULL when it is not one. */
static char *decoded(NtScene *s, const NtJson *j, uint32_t token)
{
    if (!is_type(j, token, NT_JSON_STRING)) return NULL;
    const NtByteView span = nt_json_span(j, token);
    char *out = (char *)nt_heap_alloc(&s->allocator, span.count + 1);
    if (out && nt_json_string(j, token, out, span.count + 1, NULL)) { nt_heap_free(&s->allocator, out); out = NULL; }
    return out;
}

static uint32_t component_named(const NtJson *j, const char *name)
{
    const uint32_t list = nt_json_field(j, 0, "components");
    for (uint32_t c = nt_json_first(j, list); c != NT_JSON_NONE; c = nt_json_after(j, list, c))
        if (nt_json_string_equal(j, nt_json_field(j, c, "name"), name)) return c;
    return NT_JSON_NONE;
}

/* ---- validation at registration ---- */

typedef struct Check {
    NtScene *s;
    const NtJson *j;
    uint32_t component;         /* the component being read */
    char at[SCENE_ERROR_BYTES];
} Check;

static NtResult check_fail(Check *k, const char *where, const char *message)
{
    char at[SCENE_ERROR_BYTES];
    const size_t prefix = strlen(k->at);
    memcpy(at, k->at, prefix);
    const size_t room = sizeof at - prefix - 1;
    snprintf(at + prefix, room + 1, "%.*s", (int)room, where ? where : "");
    return scene_fail(k->s, at, message);
}

/* Only the members a table names. */
static NtResult check_members(Check *k, uint32_t object, const char *const *names, size_t count, const char *where)
{
    for (uint32_t key = nt_json_first(k->j, object); key != NT_JSON_NONE; key = nt_json_after(k->j, object, key)) {
        bool known = false;
        for (size_t i = 0; i < count && !known; i++) known = nt_json_string_equal(k->j, key, names[i]);
        if (!known) {
            char name[96], at[SCENE_ERROR_BYTES];
            if (!text_of(k->j, key, name, sizeof name)) snprintf(name, sizeof name, "?");
            snprintf(at, sizeof at, "%s.%s", where, name);
            return check_fail(k, at, "Unknown member");
        }
    }
    return NT_RESULT_OK;
}

static NtResult check_text(Check *k, uint32_t object, const char *name, bool required)
{
    const uint32_t at = nt_json_field(k->j, object, name);
    char where[96];
    snprintf(where, sizeof where, ".%s", name);
    if (at == NT_JSON_NONE) return required ? check_fail(k, where, "Required") : NT_RESULT_OK;
    if (!is_type(k->j, at, NT_JSON_STRING) || nt_json_token(k->j, at)->end == nt_json_token(k->j, at)->start + 2)
        return check_fail(k, where, "Text required");
    return NT_RESULT_OK;
}

static NtResult check_size(Check *k, uint32_t object, const char *name, bool required)
{
    const uint32_t at = nt_json_field(k->j, object, name);
    char where[96];
    snprintf(where, sizeof where, ".%s", name);
    if (at == NT_JSON_NONE) return required ? check_fail(k, where, "Required") : NT_RESULT_OK;
    if (!is_type(k->j, at, NT_JSON_ARRAY) || nt_json_token(k->j, at)->count != 2) return check_fail(k, where, "[columns, rows] required");
    for (uint32_t c = nt_json_first(k->j, at); c != NT_JSON_NONE; c = nt_json_after(k->j, at, c)) {
        const NtJsonToken *t = nt_json_token(k->j, c);
        if (t->type != NT_JSON_NUMBER || t->number < 1 || t->number > PACK_SIZE_MAX || t->number != (double)(int)t->number)
            return check_fail(k, where, "Columns and rows are whole numbers from 1 to 1000");
    }
    return NT_RESULT_OK;
}

/* Every string that begins with $ is a token, and a parameter it names is declared. */
static NtResult check_tokens(Check *k, uint32_t token, const char *where)
{
    const NtJsonToken *t = nt_json_token(k->j, token);
    if (t->type == NT_JSON_STRING) {
        char *text = decoded(k->s, k->j, token);
        if (!text) return check_fail(k, where, "Text could not be read");
        const Token found = token_of(text);
        NtResult r = NT_RESULT_OK;
        if (found.kind == TOKEN_BAD) r = check_fail(k, where, "Unknown token: a string beginning with $ is $id, $id-..., a palette role, $(parameter) or $$...");
        else if (found.kind == TOKEN_PARAM) {
            char name[PACK_NAME_BYTES];
            snprintf(name, sizeof name, "%.*s", (int)found.param_length, found.param);
            const uint32_t params = nt_json_field(k->j, k->component, "params");
            if (nt_json_field(k->j, params, name) == NT_JSON_NONE) r = check_fail(k, where, "The component declares no such parameter");
        }
        nt_heap_free(&k->s->allocator, text);
        return r;
    }
    if (t->type != NT_JSON_OBJECT && t->type != NT_JSON_ARRAY) return NT_RESULT_OK;
    size_t index = 0;
    for (uint32_t c = nt_json_first(k->j, token); c != NT_JSON_NONE; c = nt_json_after(k->j, token, c), index++) {
        char here[SCENE_ERROR_BYTES];
        if (t->type == NT_JSON_OBJECT) {
            char name[64];
            if (!text_of(k->j, c, name, sizeof name)) snprintf(name, sizeof name, "?");
            snprintf(here, sizeof here, "%s.%s", where, name);
            const NtResult r = check_tokens(k, c + 1, here);
            if (r) return r;
        } else {
            snprintf(here, sizeof here, "%s[%zu]", where, index);
            const NtResult r = check_tokens(k, c, here);
            if (r) return r;
        }
    }
    return NT_RESULT_OK;
}

/* The command among a component's commands with this id (as written), or NONE. */
static uint32_t command_with_id(const NtJson *j, uint32_t component, const char *id)
{
    const uint32_t list = nt_json_field(j, component, "commands");
    for (uint32_t c = nt_json_first(j, list); c != NT_JSON_NONE; c = nt_json_after(j, list, c))
        if (nt_json_string_equal(j, nt_json_field(j, c, "id"), id)) return c;
    return NT_JSON_NONE;
}

static bool part_id(const char *id) { return !strcmp(id, "$id") || !strncmp(id, "$id-", 4); }

static NtResult check_component(Check *k, uint32_t c)
{
    static const char *const members[] = {"name", "title", "description", "size", "params", "commands", "targets", "rules", "hidden", "preview"};
    const NtJson *j = k->j;
    if (!is_type(j, c, NT_JSON_OBJECT)) return check_fail(k, "", "Component object required");
    NtResult r = check_members(k, c, members, sizeof members / sizeof *members, "");
    char name[PACK_NAME_BYTES];
    if (!r && (!text_of(j, nt_json_field(j, c, "name"), name, sizeof name) || !pack_name_valid(name)))
        r = check_fail(k, ".name", "1 to 63 of a-z, 0-9 and - required");
    if (!r) r = check_text(k, c, "title", true);
    if (!r) r = check_text(k, c, "description", true);
    if (!r) r = check_size(k, c, "size", true);
    const uint32_t params = nt_json_field(j, c, "params");
    if (!r && params != NT_JSON_NONE) {
        if (!is_type(j, params, NT_JSON_OBJECT)) r = check_fail(k, ".params", "Object required");
        for (uint32_t key = r ? NT_JSON_NONE : nt_json_first(j, params); key != NT_JSON_NONE && !r; key = nt_json_after(j, params, key)) {
            char param[PACK_NAME_BYTES + 8], where[96];
            const bool named = text_of(j, key, param, sizeof param);
            snprintf(where, sizeof where, ".params.%s", named ? param : "?");
            static const char *const param_members[] = {"default", "help"};
            if (!named || !param_name_valid(param, strlen(param))) r = check_fail(k, where, "1 to 63 of a-z, A-Z, 0-9 and - required");
            else if (!is_type(j, key + 1, NT_JSON_OBJECT)) r = check_fail(k, where, "Object required");
            else if (!(r = check_members(k, key + 1, param_members, 2, where))) {
                if (nt_json_field(j, key + 1, "default") == NT_JSON_NONE) {
                    char at[128];
                    snprintf(at, sizeof at, "%s.default", where);
                    r = check_fail(k, at, "Required");
                } else {
                    const uint32_t help = nt_json_field(j, key + 1, "help");
                    if (help != NT_JSON_NONE && !is_type(j, help, NT_JSON_STRING)) {
                        char at[128];
                        snprintf(at, sizeof at, "%s.help", where);
                        r = check_fail(k, at, "Text required");
                    }
                }
            }
        }
    }
    const uint32_t commands = nt_json_field(j, c, "commands"), targets = nt_json_field(j, c, "targets");
    if (!r && commands == NT_JSON_NONE && targets == NT_JSON_NONE) r = check_fail(k, "", "commands or targets required");
    if (!r && commands != NT_JSON_NONE) {
        if (!is_type(j, commands, NT_JSON_ARRAY) || !nt_json_token(j, commands)->count) r = check_fail(k, ".commands", "A list of commands required");
        size_t roots = 0, index = 0;
        for (uint32_t cmd = r ? NT_JSON_NONE : nt_json_first(j, commands); cmd != NT_JSON_NONE && !r; cmd = nt_json_after(j, commands, cmd), index++) {
            char where[64], id[SCENE_ID_BYTES + 8], parent[SCENE_ID_BYTES + 8], op[64];
            snprintf(where, sizeof where, ".commands[%zu]", index);
            if (!is_type(j, cmd, NT_JSON_OBJECT)) { r = check_fail(k, where, "Command object required"); break; }
            if (!text_of(j, nt_json_field(j, cmd, "op"), op, sizeof op)) { r = check_fail(k, where, "op required"); break; }
            if (!text_of(j, nt_json_field(j, cmd, "id"), id, sizeof id) || !part_id(id)) {
                char at[96];
                snprintf(at, sizeof at, "%s.id", where);
                r = check_fail(k, at, "An id of $id or $id-... required");
                break;
            }
            if (command_with_id(j, c, id) != cmd) {
                char at[96];
                snprintf(at, sizeof at, "%s.id", where);
                r = check_fail(k, at, "Another command of the component has this id");
                break;
            }
            const uint32_t parent_at = nt_json_field(j, cmd, "parent");
            if (!strcmp(id, "$id")) {
                ++roots;
                if (parent_at != NT_JSON_NONE) {
                    char at[96];
                    snprintf(at, sizeof at, "%s.parent", where);
                    r = check_fail(k, at, "The root takes its parent from place");
                }
            } else if (parent_at != NT_JSON_NONE && (!text_of(j, parent_at, parent, sizeof parent) || !part_id(parent) ||
                                                     command_with_id(j, c, parent) == NT_JSON_NONE)) {
                char at[96];
                snprintf(at, sizeof at, "%s.parent", where);
                r = check_fail(k, at, "A parent of the component ($id or one of its parts) required");
            }
            if (!r) r = check_tokens(k, cmd, where);
        }
        if (!r && roots != 1) r = check_fail(k, ".commands", "Exactly one command with id $id (the root) required");
    }
    if (!r && targets != NT_JSON_NONE) {
        if (!is_type(j, targets, NT_JSON_OBJECT) || !nt_json_token(j, targets)->count) r = check_fail(k, ".targets", "An object of element ops required");
        for (uint32_t key = r ? NT_JSON_NONE : nt_json_first(j, targets); key != NT_JSON_NONE && !r; key = nt_json_after(j, targets, key)) {
            char op[64], where[96];
            text_of(j, key, op, sizeof op);
            snprintf(where, sizeof where, ".targets.%s", op);
            if (!is_type(j, key + 1, NT_JSON_OBJECT)) r = check_fail(k, where, "Fields object required");
            else r = check_tokens(k, key + 1, where);
        }
    }
    const uint32_t hidden = nt_json_field(j, c, "hidden");
    if (!r && hidden != NT_JSON_NONE) {
        if (!is_type(j, hidden, NT_JSON_ARRAY)) r = check_fail(k, ".hidden", "A list of part ids required");
        size_t index = 0;
        for (uint32_t h = r ? NT_JSON_NONE : nt_json_first(j, hidden); h != NT_JSON_NONE && !r; h = nt_json_after(j, hidden, h), index++) {
            char id[SCENE_ID_BYTES + 8], where[64];
            snprintf(where, sizeof where, ".hidden[%zu]", index);
            if (!text_of(j, h, id, sizeof id) || strncmp(id, "$id-", 4) || command_with_id(j, c, id) == NT_JSON_NONE)
                r = check_fail(k, where, "The id of one of the component's parts required");
        }
    }
    const uint32_t rules = nt_json_field(j, c, "rules");
    if (!r && rules != NT_JSON_NONE) {
        if (!is_type(j, rules, NT_JSON_ARRAY)) r = check_fail(k, ".rules", "A list of rules required");
        if (!r && commands == NT_JSON_NONE && nt_json_token(j, rules)->count) r = check_fail(k, ".rules", "Rules need commands to act on");
        size_t index = 0;
        for (uint32_t rule = r ? NT_JSON_NONE : nt_json_first(j, rules); rule != NT_JSON_NONE && !r; rule = nt_json_after(j, rules, rule), index++) {
            static const char *const rule_members[] = {"when", "source", "do", "target", "field", "value", "from"};
            char where[64], text[SCENE_ID_BYTES + 8], at[96];
            snprintf(where, sizeof where, ".rules[%zu]", index);
            if (!is_type(j, rule, NT_JSON_OBJECT)) { r = check_fail(k, where, "Rule object required"); break; }
            if ((r = check_members(k, rule, rule_members, sizeof rule_members / sizeof *rule_members, where))) break;
            snprintf(at, sizeof at, "%s.when", where);
            if (!text_of(j, nt_json_field(j, rule, "when"), text, sizeof text) || !text[0]) { r = check_fail(k, at, "The event's name required"); break; }
            static const char *const ends[] = {"source", "target"};
            for (int e = 0; e < 2 && !r; e++) {
                const uint32_t end = nt_json_field(j, rule, ends[e]);
                snprintf(at, sizeof at, "%s.%s", where, ends[e]);
                if (end != NT_JSON_NONE && (!text_of(j, end, text, sizeof text) || !part_id(text) || command_with_id(j, c, text) == NT_JSON_NONE))
                    r = check_fail(k, at, "An element of the component ($id or $id-...) required");
            }
            if (r) break;
            snprintf(at, sizeof at, "%s.do", where);
            char action[16];
            if (!text_of(j, nt_json_field(j, rule, "do"), action, sizeof action) ||
                (strcmp(action, "set") && strcmp(action, "show") && strcmp(action, "hide") && strcmp(action, "focus"))) {
                r = check_fail(k, at, "set, show, hide or focus required");
                break;
            }
            const uint32_t field = nt_json_field(j, rule, "field"), value = nt_json_field(j, rule, "value"), from = nt_json_field(j, rule, "from");
            if (!strcmp(action, "set")) {
                char name[128];
                snprintf(at, sizeof at, "%s.field", where);
                if (!text_of(j, field, name, sizeof name) || !name[0]) { r = check_fail(k, at, "The field to set required"); break; }
                snprintf(at, sizeof at, "%s.value", where);
                if (value == NT_JSON_NONE && from == NT_JSON_NONE) { r = check_fail(k, at, "value or from required"); break; }
                if (value != NT_JSON_NONE && !is_type(j, value, NT_JSON_STRING) && !is_type(j, value, NT_JSON_NUMBER) &&
                    !is_type(j, value, NT_JSON_TRUE) && !is_type(j, value, NT_JSON_FALSE)) { r = check_fail(k, at, "Text, a number or a boolean required"); break; }
                snprintf(at, sizeof at, "%s.from", where);
                if (from != NT_JSON_NONE && !nt_json_string_equal(j, from, "event-value") && !nt_json_string_equal(j, from, "event-time")) {
                    r = check_fail(k, at, "event-value or event-time required");
                    break;
                }
            } else if (field != NT_JSON_NONE || value != NT_JSON_NONE || from != NT_JSON_NONE) {
                snprintf(at, sizeof at, "%s", where);
                r = check_fail(k, at, "field, value and from belong to set");
                break;
            }
            if (!strcmp(action, "show")) {
                const uint32_t target = nt_json_field(j, rule, "target");
                bool listed = false;
                for (uint32_t h = nt_json_first(j, hidden); h != NT_JSON_NONE && target != NT_JSON_NONE && !listed; h = nt_json_after(j, hidden, h))
                    listed = nt_json_equal(j, h, j, target);
                snprintf(at, sizeof at, "%s.target", where);
                if (!listed) { r = check_fail(k, at, "show makes a hidden part: name one listed in hidden"); break; }
            }
            r = check_tokens(k, rule, where);
        }
    }
    const uint32_t preview = nt_json_field(j, c, "preview");
    if (!r && preview != NT_JSON_NONE) {
        static const char *const preview_members[] = {"size", "atUs"};
        if (!is_type(j, preview, NT_JSON_OBJECT)) r = check_fail(k, ".preview", "Object required");
        if (!r) r = check_members(k, preview, preview_members, 2, ".preview");
        if (!r) {
            const size_t keep = strlen(k->at);
            snprintf(k->at + keep, sizeof k->at - keep, ".preview");
            r = check_size(k, preview, "size", false);
            k->at[keep] = 0;
        }
        const uint32_t at_us = nt_json_field(j, preview, "atUs");
        if (!r && at_us != NT_JSON_NONE) {
            const NtJsonToken *t = nt_json_token(j, at_us);
            if (t->type != NT_JSON_NUMBER || t->number < 0 || t->number > 86400e6 || t->number != (double)(int64_t)t->number)
                r = check_fail(k, ".preview.atUs", "A time in microseconds, 0 to a day, required");
        }
    }
    return r;
}

static NtResult check_pack(NtScene *s, const NtJson *j)
{
    Check k = {s, j, NT_JSON_NONE, "$"};
    static const char *const members[] = {"format", "name", "title", "version", "description", "components"};
    if (!is_type(j, 0, NT_JSON_OBJECT)) return scene_fail(s, "$", "Pack object required");
    NtResult r = check_members(&k, 0, members, sizeof members / sizeof *members, "");
    if (!r && !nt_json_string_equal(j, nt_json_field(j, 0, "format"), "nocturne.pack.v1")) r = check_fail(&k, ".format", "\"nocturne.pack.v1\" required");
    char name[PACK_NAME_BYTES];
    if (!r && (!text_of(j, nt_json_field(j, 0, "name"), name, sizeof name) || !pack_name_valid(name)))
        r = check_fail(&k, ".name", "1 to 63 of a-z, 0-9 and - required");
    if (!r) r = check_text(&k, 0, "title", true);
    if (!r) r = check_text(&k, 0, "version", true);
    if (!r) r = check_text(&k, 0, "description", true);
    const uint32_t list = nt_json_field(j, 0, "components");
    if (!r && (!is_type(j, list, NT_JSON_ARRAY) || !nt_json_token(j, list)->count || nt_json_token(j, list)->count > PACK_COMPONENTS_MAX))
        r = check_fail(&k, ".components", "1 to 1024 components required");
    size_t index = 0;
    for (uint32_t c = r ? NT_JSON_NONE : nt_json_first(j, list); c != NT_JSON_NONE && !r; c = nt_json_after(j, list, c), index++) {
        snprintf(k.at, sizeof k.at, "$.components[%zu]", index);
        k.component = c;
        r = check_component(&k, c);
        char named[PACK_NAME_BYTES];
        if (!r && text_of(j, nt_json_field(j, c, "name"), named, sizeof named) && component_named(j, named) != c)
            r = check_fail(&k, ".name", "Another component of the pack has this name");
    }
    return r;
}

/* ---- the registry ---- */

static ScenePack *find_pack(const NtScene *s, const char *name)
{
    for (size_t i = 0; i < s->pack_count; i++)
        if (!strcmp(s->packs[i].name, name)) return &s->packs[i];
    return NULL;
}

NtResult nt_scene_register_pack(NtScene *scene, NtByteView json)
{
    if (!scene || (!json.data && json.count)) return NT_RESULT_INVALID_ARGUMENT;
    if (scene->trial) return NT_RESULT_WRONG_PHASE;
    scene->error[0] = 0;
    NtJson *j;
    NtJsonError error;
    if (nt_json_parse(nt_allocator_arg(&scene->allocator), json, &pack_limits, &j, &error)) {
        char message[160];
        snprintf(message, sizeof message, "%s at byte %zu", error.message, error.offset);
        return scene_fail(scene, "$", message);
    }
    NtResult r = check_pack(scene, j);
    char name[PACK_NAME_BYTES];
    if (!r) text_of(j, nt_json_field(j, 0, "name"), name, sizeof name);
    ScenePack *found = r ? NULL : find_pack(scene, name);
    if (!r && !found) {
        if (scene->pack_count == scene->pack_capacity) {
            const size_t next = scene->pack_capacity ? scene->pack_capacity * 2 : 8;
            ScenePack *grown = (ScenePack *)nt_heap_resize(&scene->allocator, scene->packs, next * sizeof *grown);
            if (!grown) r = NT_RESULT_ALLOCATION_FAILED;
            else { scene->packs = grown; scene->pack_capacity = next; }
        }
        if (!r) {
            found = &scene->packs[scene->pack_count];
            found->name = nt_heap_strndup(&scene->allocator, name, strlen(name));
            found->json = NULL;
            if (!found->name) r = NT_RESULT_ALLOCATION_FAILED;
            else scene->pack_count++;
        }
    }
    if (r) { nt_json_destroy(j); return r; }
    nt_json_destroy(found->json);
    found->json = j;
    return NT_RESULT_OK;
}

NtResult nt_scene_unregister_pack(NtScene *scene, const char *name)
{
    if (!scene || !name) return NT_RESULT_INVALID_ARGUMENT;
    if (scene->trial) return NT_RESULT_WRONG_PHASE;
    ScenePack *p = find_pack(scene, name);
    if (!p) return NT_RESULT_INVALID_ARGUMENT;
    nt_heap_free(&scene->allocator, p->name);
    nt_json_destroy(p->json);
    const size_t index = (size_t)(p - scene->packs);
    memmove(p, p + 1, (scene->pack_count - index - 1) * sizeof *p);
    scene->pack_count--;
    return NT_RESULT_OK;
}

void scene_packs_free(NtScene *scene)
{
    for (size_t i = 0; i < scene->pack_count; i++) {
        nt_heap_free(&scene->allocator, scene->packs[i].name);
        nt_json_destroy(scene->packs[i].json);
    }
    nt_heap_free(&scene->allocator, scene->packs);
    scene->packs = NULL;
    scene->pack_count = scene->pack_capacity = 0;
}

/* help: what each pack holds, for a host that browses them. */
void scene_write_packs(const NtScene *scene, NtJsonWriter *w)
{
    if (!scene->pack_count) return;
    nt_json_write_key(w, "packs");
    nt_json_write_begin(w, '[');
    for (size_t i = 0; i < scene->pack_count; i++) {
        const NtJson *j = scene->packs[i].json;
        nt_json_write_begin(w, '{');
        static const char *const pack_members[] = {"name", "title", "version", "description"};
        for (size_t m = 0; m < 4; m++) {
            nt_json_write_key(w, pack_members[m]);
            nt_json_write_raw(w, nt_json_span(j, nt_json_field(j, 0, pack_members[m])));
        }
        nt_json_write_key(w, "components");
        nt_json_write_begin(w, '[');
        const uint32_t list = nt_json_field(j, 0, "components");
        for (uint32_t c = nt_json_first(j, list); c != NT_JSON_NONE; c = nt_json_after(j, list, c)) {
            nt_json_write_begin(w, '{');
            static const char *const members[] = {"name", "title", "description", "size", "params", "preview"};
            for (size_t m = 0; m < sizeof members / sizeof *members; m++) {
                const uint32_t at = nt_json_field(j, c, members[m]);
                if (at == NT_JSON_NONE) continue;
                nt_json_write_key(w, members[m]);
                nt_json_write_raw(w, nt_json_span(j, at));
            }
            nt_json_write_key(w, "standalone");
            nt_json_write_bool(w, nt_json_field(j, c, "commands") != NT_JSON_NONE);
            nt_json_write_key(w, "targets");
            nt_json_write_begin(w, '[');
            const uint32_t targets = nt_json_field(j, c, "targets");
            for (uint32_t key = nt_json_first(j, targets); key != NT_JSON_NONE; key = nt_json_after(j, targets, key))
                nt_json_write_raw(w, nt_json_span(j, key));
            nt_json_write_end(w);
            const uint32_t rules = nt_json_field(j, c, "rules");
            nt_json_write_key(w, "rules");
            nt_json_write_integer(w, rules == NT_JSON_NONE ? 0 : (int64_t)nt_json_token(j, rules)->count);
            nt_json_write_end(w);
        }
        nt_json_write_end(w);
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
}

/* ---- expansion ---- */

typedef struct Expansion {
    NtScene *s;
    const NtJson *j;            /* the pack */
    uint32_t component;
    const NtJson *request;      /* where the given parameters are, or NULL */
    uint32_t params;            /* the given parameters (an object), or NONE */
    const char *id;             /* what $id becomes */
    NtRgba roles[NT_PAGE_ROLES];
} Expansion;

static NtResult write_value(Expansion *x, NtJsonWriter *w, const NtJson *j, uint32_t token);

static NtResult write_key_of(Expansion *x, NtJsonWriter *w, const NtJson *j, uint32_t key)
{
    char *name = decoded(x->s, j, key);
    if (!name) return NT_RESULT_ALLOCATION_FAILED;
    nt_json_write_key(w, name);
    nt_heap_free(&x->s->allocator, name);
    return NT_RESULT_OK;
}

/* A string with its token replaced. */
static NtResult write_string(Expansion *x, NtJsonWriter *w, const NtJson *j, uint32_t token)
{
    char *text = decoded(x->s, j, token);
    if (!text) return NT_RESULT_ALLOCATION_FAILED;
    const Token t = token_of(text);
    NtResult r = NT_RESULT_OK;
    switch (t.kind) {
    case TOKEN_NONE: nt_json_write_raw(w, nt_json_span(j, token)); break;
    case TOKEN_DOLLAR: nt_json_write_text(w, t.rest); break;
    case TOKEN_ID: {
        char id[SCENE_ID_BYTES * 2 + 8];
        snprintf(id, sizeof id, "%s%s", x->id, t.rest);
        nt_json_write_text(w, id);
        break;
    }
    case TOKEN_ROLE: {
        const NtRgba c = x->roles[t.role];
        char hex[12];
        if (t.alpha >= 0) snprintf(hex, sizeof hex, "#%02x%02x%02x%02x", c.red, c.green, c.blue, (unsigned)(uint8_t)t.alpha);
        else snprintf(hex, sizeof hex, "#%02x%02x%02x", c.red, c.green, c.blue);
        nt_json_write_text(w, hex);
        break;
    }
    case TOKEN_PARAM: {
        char name[PACK_NAME_BYTES];
        snprintf(name, sizeof name, "%.*s", (int)t.param_length, t.param);
        const uint32_t given = x->request ? nt_json_field(x->request, x->params, name) : NT_JSON_NONE;
        if (given != NT_JSON_NONE) nt_json_write_raw(w, nt_json_span(x->request, given));
        else {
            const uint32_t declared = nt_json_field(x->j, nt_json_field(x->j, x->component, "params"), name);
            nt_json_write_raw(w, nt_json_span(x->j, nt_json_field(x->j, declared, "default")));
        }
        break;
    }
    case TOKEN_BAD: r = NT_RESULT_INVALID_ARGUMENT; break;
    }
    nt_heap_free(&x->s->allocator, text);
    return r;
}

static NtResult write_value(Expansion *x, NtJsonWriter *w, const NtJson *j, uint32_t token)
{
    const NtJsonToken *t = nt_json_token(j, token);
    if (t->type == NT_JSON_STRING) return write_string(x, w, j, token);
    if (t->type != NT_JSON_OBJECT && t->type != NT_JSON_ARRAY) { nt_json_write_raw(w, nt_json_span(j, token)); return NT_RESULT_OK; }
    nt_json_write_begin(w, t->type == NT_JSON_OBJECT ? '{' : '[');
    NtResult r = NT_RESULT_OK;
    for (uint32_t c = nt_json_first(j, token); c != NT_JSON_NONE && !r; c = nt_json_after(j, token, c)) {
        if (t->type == NT_JSON_OBJECT) {
            r = write_key_of(x, w, j, c);
            if (!r) r = write_value(x, w, j, c + 1);
        } else r = write_value(x, w, j, c);
    }
    nt_json_write_end(w);
    return r;
}

/* An authored value with the component's merged over it: objects member by
 * member, anything else replaced. An expression ({"expression": E}) is a
 * value, not an object of members: it replaces, and is replaced, whole. */
static NtResult write_merged(Expansion *x, NtJsonWriter *w, const NtJson *a, uint32_t at, const NtJson *b, uint32_t bt)
{
    if (at == NT_JSON_NONE || !is_type(a, at, NT_JSON_OBJECT) || !is_type(b, bt, NT_JSON_OBJECT) ||
        nt_json_field(a, at, "expression") != NT_JSON_NONE || nt_json_field(b, bt, "expression") != NT_JSON_NONE)
        return write_value(x, w, b, bt);
    nt_json_write_begin(w, '{');
    NtResult r = NT_RESULT_OK;
    for (uint32_t key = nt_json_first(a, at); key != NT_JSON_NONE && !r; key = nt_json_after(a, at, key)) {
        char *name = decoded(x->s, a, key);
        if (!name) return NT_RESULT_ALLOCATION_FAILED;
        const uint32_t over = nt_json_field(b, bt, name);
        nt_json_write_key(w, name);
        nt_heap_free(&x->s->allocator, name);
        if (over != NT_JSON_NONE) r = write_merged(x, w, a, key + 1, b, over);
        else nt_json_write_raw(w, nt_json_span(a, key + 1));
    }
    for (uint32_t key = nt_json_first(b, bt); key != NT_JSON_NONE && !r; key = nt_json_after(b, bt, key)) {
        char *name = decoded(x->s, b, key);
        if (!name) return NT_RESULT_ALLOCATION_FAILED;
        const bool authored = nt_json_field(a, at, name) != NT_JSON_NONE;
        nt_heap_free(&x->s->allocator, name);
        if (authored) continue;
        r = write_key_of(x, w, b, key);
        if (!r) r = write_value(x, w, b, key + 1);
    }
    nt_json_write_end(w);
    return r;
}

/* base (an object of the template, or NONE) with the member at a dotted path set to what write_leaf writes. */
typedef NtResult (*LeafWriter)(Expansion *x, NtJsonWriter *w, void *user);
static NtResult write_at_path(Expansion *x, NtJsonWriter *w, uint32_t base, const char *path, LeafWriter leaf, void *user)
{
    const char *dot = strchr(path, '.');
    if (!dot) return leaf(x, w, user);
    const char *rest = dot + 1;
    const char *next = strchr(rest, '.');
    char member[128];
    snprintf(member, sizeof member, "%.*s", (int)(next ? next - rest : (ptrdiff_t)strlen(rest)), rest);
    const bool object = base != NT_JSON_NONE && is_type(x->j, base, NT_JSON_OBJECT);
    nt_json_write_begin(w, '{');
    NtResult r = NT_RESULT_OK;
    for (uint32_t key = object ? nt_json_first(x->j, base) : NT_JSON_NONE; key != NT_JSON_NONE && !r; key = nt_json_after(x->j, base, key)) {
        if (nt_json_string_equal(x->j, key, member)) continue;
        r = write_key_of(x, w, x->j, key);
        if (!r) r = write_value(x, w, x->j, key + 1);
    }
    nt_json_write_key(w, member);
    if (!r) r = write_at_path(x, w, object ? nt_json_field(x->j, base, member) : NT_JSON_NONE, rest, leaf, user);
    nt_json_write_end(w);
    return r;
}

static bool palette_roles(const char *name, NtRgba roles[NT_PAGE_ROLES])
{
    size_t index;
    NtPagePalette p;
    if (nt_page_palette_find(name, &index) || nt_page_palette_get(index, &p)) return false;
    memcpy(roles, p.roles, sizeof p.roles);
    return true;
}

/* Whether the command (of the component) is hidden: listed, or inside a listed part. */
static bool command_hidden(const NtJson *j, uint32_t component, uint32_t command)
{
    const uint32_t hidden = nt_json_field(j, component, "hidden");
    for (int depth = 0; command != NT_JSON_NONE && depth < 64; depth++) {
        const uint32_t id = nt_json_field(j, command, "id");
        for (uint32_t h = nt_json_first(j, hidden); h != NT_JSON_NONE; h = nt_json_after(j, hidden, h))
            if (nt_json_equal(j, h, j, id)) return true;
        char parent[SCENE_ID_BYTES + 8];
        if (!text_of(j, nt_json_field(j, command, "parent"), parent, sizeof parent)) return false;
        command = command_with_id(j, component, parent);
    }
    return false;
}

/* Whether a command lies inside (or is) the part with this id. */
static bool command_within(const NtJson *j, uint32_t component, uint32_t command, const char *id)
{
    for (int depth = 0; command != NT_JSON_NONE && depth < 64; depth++) {
        if (nt_json_string_equal(j, nt_json_field(j, command, "id"), id)) return true;
        char parent[SCENE_ID_BYTES + 8];
        if (!text_of(j, nt_json_field(j, command, "parent"), parent, sizeof parent)) return false;
        command = command_with_id(j, component, parent);
    }
    return false;
}

/* One command with its tokens replaced; the root takes parent when one is given. */
static NtResult write_command(Expansion *x, NtJsonWriter *w, uint32_t command, const char *parent)
{
    const bool root = nt_json_string_equal(x->j, nt_json_field(x->j, command, "id"), "$id");
    if (!root || !parent) return write_value(x, w, x->j, command);
    nt_json_write_begin(w, '{');
    NtResult r = NT_RESULT_OK;
    for (uint32_t key = nt_json_first(x->j, command); key != NT_JSON_NONE && !r; key = nt_json_after(x->j, command, key)) {
        r = write_key_of(x, w, x->j, key);
        if (!r) r = write_value(x, w, x->j, key + 1);
    }
    nt_json_write_key(w, "parent");
    nt_json_write_text(w, parent);
    nt_json_write_end(w);
    return r;
}

/* What a request names: the pack, the component and the expansion to make. */
static NtResult expansion_begin(NtScene *s, Expansion *x, const char *pack, const char *component, const char *palette,
                                const NtJson *request, uint32_t params, const char *id, const char *at)
{
    char where[SCENE_ERROR_BYTES];
    *x = (Expansion){s, NULL, NT_JSON_NONE, request, params, id, {{0}}};
    const ScenePack *p = find_pack(s, pack);
    snprintf(where, sizeof where, "%s.pack", at);
    if (!p) return scene_fail(s, where, "No pack of that name is registered");
    x->j = p->json;
    x->component = component_named(p->json, component);
    snprintf(where, sizeof where, "%s.component", at);
    if (x->component == NT_JSON_NONE) return scene_fail(s, where, "The pack has no component of that name");
    snprintf(where, sizeof where, "%s.palette", at);
    if (!palette_roles(palette && palette[0] ? palette : "velvet", x->roles)) return scene_fail(s, where, "Unknown page palette");
    if (params != NT_JSON_NONE) {
        snprintf(where, sizeof where, "%s.params", at);
        if (!is_type(request, params, NT_JSON_OBJECT)) return scene_fail(s, where, "Object required");
        const uint32_t declared = nt_json_field(x->j, x->component, "params");
        for (uint32_t key = nt_json_first(request, params); key != NT_JSON_NONE; key = nt_json_after(request, params, key)) {
            char name[PACK_NAME_BYTES + 8];
            if (!text_of(request, key, name, sizeof name) || nt_json_field(x->j, declared, name) == NT_JSON_NONE) {
                snprintf(where, sizeof where, "%s.params.%s", at, name);
                return scene_fail(s, where, "The component has no such parameter");
            }
        }
    }
    return NT_RESULT_OK;
}

/* ---- expand: what place would run, without running it ---- */

static NtResult write_rule(Expansion *x, NtJsonWriter *w, uint32_t rule)
{
    nt_json_write_begin(w, '{');
    NtResult r = NT_RESULT_OK;
    static const char *const ends[] = {"source", "target"};
    for (int e = 0; e < 2; e++)
        if (nt_json_field(x->j, rule, ends[e]) == NT_JSON_NONE) { nt_json_write_key(w, ends[e]); nt_json_write_text(w, x->id); }
    for (uint32_t key = nt_json_first(x->j, rule); key != NT_JSON_NONE && !r; key = nt_json_after(x->j, rule, key)) {
        r = write_key_of(x, w, x->j, key);
        if (!r) r = write_value(x, w, x->j, key + 1);
    }
    nt_json_write_end(w);
    return r;
}

NtResult nt_scene_expand(NtScene *scene, NtByteView request, NtJsonWriter *out)
{
    if (!scene || !out || (!request.data && request.count)) return NT_RESULT_INVALID_ARGUMENT;
    if (scene->trial) return NT_RESULT_WRONG_PHASE;
    scene->error[0] = 0;
    NtJson *q;
    NtJsonError error;
    if (nt_json_parse(nt_allocator_arg(&scene->allocator), request, &scene->options.json, &q, &error)) {
        char message[160];
        snprintf(message, sizeof message, "%s at byte %zu", error.message, error.offset);
        return scene_fail(scene, "$", message);
    }
    static const char *const members[] = {"op", "pack", "component", "id", "parent", "palette", "params", "targetOp"};
    Check k = {scene, q, NT_JSON_NONE, "$"};
    NtResult r = is_type(q, 0, NT_JSON_OBJECT) ? check_members(&k, 0, members, sizeof members / sizeof *members, "") : scene_fail(scene, "$", "Request object required");
    char pack[PACK_NAME_BYTES] = "", component[PACK_NAME_BYTES] = "", id[SCENE_ID_BYTES + 1] = "", parent[SCENE_ID_BYTES + 1] = "";
    char palette[32] = "", target_op[96] = "";
    const uint32_t op = nt_json_field(q, 0, "op");
    if (!r && op != NT_JSON_NONE && !nt_json_string_equal(q, op, "place")) r = scene_fail(scene, "$.op", "place or nothing required");
    if (!r && !text_of(q, nt_json_field(q, 0, "pack"), pack, sizeof pack)) r = scene_fail(scene, "$.pack", "The pack's name required");
    if (!r && !text_of(q, nt_json_field(q, 0, "component"), component, sizeof component)) r = scene_fail(scene, "$.component", "The component's name required");
    const uint32_t target_at = nt_json_field(q, 0, "targetOp");
    if (!r && target_at != NT_JSON_NONE && !text_of(q, target_at, target_op, sizeof target_op)) r = scene_fail(scene, "$.targetOp", "An op name required");
    const uint32_t id_at = nt_json_field(q, 0, "id");
    if (!r && ((id_at == NT_JSON_NONE && !target_op[0]) || (id_at != NT_JSON_NONE && (!text_of(q, id_at, id, sizeof id) || !scene_text_valid_id(id)))))
        r = scene_fail(scene, "$.id", "An element id required");
    const uint32_t parent_at = nt_json_field(q, 0, "parent");
    if (!r && parent_at != NT_JSON_NONE && (!text_of(q, parent_at, parent, sizeof parent) || !scene_text_valid_id(parent)))
        r = scene_fail(scene, "$.parent", "An element id required");
    const uint32_t palette_at = nt_json_field(q, 0, "palette");
    if (!r && palette_at != NT_JSON_NONE && !text_of(q, palette_at, palette, sizeof palette)) r = scene_fail(scene, "$.palette", "A palette's name required");
    Expansion x;
    if (!r) r = expansion_begin(scene, &x, pack, component, palette, q, nt_json_field(q, 0, "params"), id, "$");
    const NtJson *j = r ? NULL : x.j;
    const uint32_t targets = j ? nt_json_field(j, x.component, "targets") : NT_JSON_NONE;
    const uint32_t fields = target_op[0] && j ? nt_json_field(j, targets, target_op) : NT_JSON_NONE;
    if (!r && target_op[0] && fields == NT_JSON_NONE) r = scene_fail(scene, "$.targetOp", "The component does not apply to an element of that kind");
    if (r) { nt_json_destroy(q); return r; }
    nt_json_writer_reset(out);
    nt_json_write_begin(out, '{');
    nt_json_write_key(out, "pack"); nt_json_write_text(out, pack);
    nt_json_write_key(out, "component"); nt_json_write_text(out, component);
    nt_json_write_key(out, "root");
    const uint32_t commands = nt_json_field(j, x.component, "commands");
    if (commands != NT_JSON_NONE && id[0]) nt_json_write_text(out, id);
    else nt_json_write_null(out);
    nt_json_write_key(out, "size"); nt_json_write_raw(out, nt_json_span(j, nt_json_field(j, x.component, "size")));
    nt_json_write_key(out, "commands");
    nt_json_write_begin(out, '[');
    for (uint32_t c = id[0] ? nt_json_first(j, commands) : NT_JSON_NONE; c != NT_JSON_NONE && !r; c = nt_json_after(j, commands, c))
        r = write_command(&x, out, c, parent[0] ? parent : NULL);
    nt_json_write_end(out);
    nt_json_write_key(out, "hidden");
    nt_json_write_begin(out, '[');
    const uint32_t hidden = nt_json_field(j, x.component, "hidden");
    for (uint32_t h = id[0] ? nt_json_first(j, hidden) : NT_JSON_NONE; h != NT_JSON_NONE && !r; h = nt_json_after(j, hidden, h)) r = write_value(&x, out, j, h);
    nt_json_write_end(out);
    nt_json_write_key(out, "rules");
    nt_json_write_begin(out, '[');
    const uint32_t rules = nt_json_field(j, x.component, "rules");
    for (uint32_t rule = id[0] ? nt_json_first(j, rules) : NT_JSON_NONE; rule != NT_JSON_NONE && !r; rule = nt_json_after(j, rules, rule)) r = write_rule(&x, out, rule);
    nt_json_write_end(out);
    if (fields != NT_JSON_NONE) {
        nt_json_write_key(out, "fields");
        if (!r) r = write_value(&x, out, j, fields);
    }
    nt_json_write_end(out);
    nt_json_destroy(q);
    if (!r) r = nt_json_writer_status(out);
    return r;
}

/* ---- the place op ---- */

typedef struct RuleValue { const NtJson *j; uint32_t value; int live; const char *id; } RuleValue;

static NtResult write_rule_value(Expansion *x, NtJsonWriter *w, void *user)
{
    const RuleValue *v = (const RuleValue *)user;
    if (v->live) {
        char path[160];
        snprintf(path, sizeof path, "/pack/%s/rule/%d", v->id, v->live);
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "expression");
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "path");
        nt_json_write_text(w, path);
        nt_json_write_end(w);
        nt_json_write_end(w);
        return NT_RESULT_OK;
    }
    return write_value(x, w, v->j, v->value);
}

static bool trigger_id_used(const NtScene *s, const Model *m, int id)
{
    for (uint32_t i = 0; i < s->options.triggers; i++)
        if (m->triggers[i].used && m->triggers[i].id == id) return true;
    return false;
}

static NtResult run_written(NtScene *s, Model *m, NtJsonWriter *w, const char *at)
{
    const NtResult status = nt_json_writer_status(w);
    if (status) return status;
    return scene_run_text(s, m, nt_json_writer_view(w), at);
}

/* A rule as a scene trigger: the event it waits for, and the commands it runs. */
static NtResult place_rule(NtSceneContext *c, Expansion *x, uint32_t rule, int number, const char *at)
{
    NtScene *s = c->scene;
    const NtJson *j = x->j;
    char when[96], action[16], source[SCENE_ID_BYTES + 8] = "$id", target[SCENE_ID_BYTES + 8] = "$id", field[128] = "";
    text_of(j, nt_json_field(j, rule, "when"), when, sizeof when);
    text_of(j, nt_json_field(j, rule, "do"), action, sizeof action);
    if (nt_json_field(j, rule, "source") != NT_JSON_NONE) text_of(j, nt_json_field(j, rule, "source"), source, sizeof source);
    if (nt_json_field(j, rule, "target") != NT_JSON_NONE) text_of(j, nt_json_field(j, rule, "target"), target, sizeof target);
    text_of(j, nt_json_field(j, rule, "field"), field, sizeof field);
    char from[16] = "";
    text_of(j, nt_json_field(j, rule, "from"), from, sizeof from);
    char source_id[SCENE_ID_BYTES * 2], target_id[SCENE_ID_BYTES * 2];
    snprintf(source_id, sizeof source_id, "%s%s", x->id, source + 3);
    snprintf(target_id, sizeof target_id, "%s%s", x->id, target + 3);
    /* The free trigger id nearest the top. */
    int trigger = PACK_RULE_ID_TOP;
    while (trigger > 0 && trigger_id_used(s, c->model, trigger)) trigger--;
    if (!trigger) return scene_fail(s, at, "No free rule id");
    NtJsonWriter *w;
    NtResult r = nt_json_writer_create(nt_allocator_arg(&s->allocator), 0, &w);
    if (r) return r;
    const int live = !strcmp(from, "event-value") || !strcmp(from, "event-time") ? number : 0;
    if (live) {
        char path[160];
        snprintf(path, sizeof path, "/pack/%s/rule/%d", x->id, number);
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "op"); nt_json_write_text(w, "define");
        nt_json_write_key(w, "path"); nt_json_write_text(w, path);
        nt_json_write_key(w, "value"); nt_json_write_integer(w, 0);
        nt_json_write_end(w);
        r = run_written(s, c->model, w, at);
        nt_json_writer_reset(w);
    }
    char on[160], event[SCENE_ID_BYTES * 2 + 128];
    snprintf(on, sizeof on, "/pack/%s/on", x->id);
    snprintf(event, sizeof event, "/element/%s/%s", source_id, when);
    nt_json_write_begin(w, '{');
    nt_json_write_key(w, "op"); nt_json_write_text(w, "trigger");
    nt_json_write_key(w, "id"); nt_json_write_integer(w, trigger);
    nt_json_write_key(w, "source"); nt_json_write_text(w, on);
    nt_json_write_key(w, "threshold"); nt_json_write_integer(w, 0);
    nt_json_write_key(w, "event"); nt_json_write_text(w, event);
    if (live) {
        char path[160];
        snprintf(path, sizeof path, "/pack/%s/rule/%d", x->id, number);
        nt_json_write_key(w, "target"); nt_json_write_text(w, path);
        if (!strcmp(from, "event-value")) { nt_json_write_key(w, "valueFrom"); nt_json_write_text(w, "intentValue"); }
        else {
            nt_json_write_key(w, "expression");
            nt_json_write_begin(w, '{');
            nt_json_write_key(w, "time"); nt_json_write_text(w, "us");
            nt_json_write_end(w);
        }
    }
    nt_json_write_key(w, "commands");
    nt_json_write_begin(w, '[');
    const uint32_t commands = nt_json_field(j, x->component, "commands");
    const uint32_t target_command = command_with_id(j, x->component, target);
    if (!strcmp(action, "hide") || !strcmp(action, "focus")) {
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "op"); nt_json_write_text(w, !strcmp(action, "hide") ? "remove" : "focus");
        nt_json_write_key(w, "id"); nt_json_write_text(w, target_id);
        nt_json_write_end(w);
    } else if (!strcmp(action, "show")) {
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "op"); nt_json_write_text(w, "batch");
        nt_json_write_key(w, "unless"); nt_json_write_text(w, target_id);
        nt_json_write_key(w, "commands");
        nt_json_write_begin(w, '[');
        for (uint32_t cmd = nt_json_first(j, commands); cmd != NT_JSON_NONE && !r; cmd = nt_json_after(j, commands, cmd))
            if (command_within(j, x->component, cmd, target)) r = write_command(x, w, cmd, NULL);
        nt_json_write_end(w);
        nt_json_write_end(w);
    } else {
        /* set: the target's command with the field (a member of its top-level option, for a dotted path) replaced. */
        char top[128];
        snprintf(top, sizeof top, "%s", field);
        char *dot = strchr(top, '.');
        if (dot) *dot = 0;
        RuleValue value = {j, nt_json_field(j, rule, "value"), live, x->id};
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "op");
        nt_json_write_raw(w, nt_json_span(j, nt_json_field(j, target_command, "op")));
        nt_json_write_key(w, "id"); nt_json_write_text(w, target_id);
        nt_json_write_key(w, top);
        if (dot) r = write_at_path(x, w, nt_json_field(j, target_command, top), field, write_rule_value, &value);
        else r = write_rule_value(x, w, &value);
        nt_json_write_end(w);
    }
    nt_json_write_end(w);
    nt_json_write_end(w);
    if (!r) r = run_written(s, c->model, w, at);
    nt_json_writer_destroy(w);
    return r;
}

static void arg_text(NtSceneArg arg, char *out, size_t capacity)
{
    const NtByteView text = nt_scene_text(arg);
    snprintf(out, capacity, "%.*s", (int)text.count, text.data ? text.data : "");
}

static NtResult op_place(NtSceneContext *c, const NtSceneArgs *args, void *user)
{
    (void)user;
    NtScene *s = c->scene;
    char pack[PACK_NAME_BYTES], component[PACK_NAME_BYTES], id[SCENE_ID_BYTES + 1], parent[SCENE_ID_BYTES + 1], target[SCENE_ID_BYTES + 1], palette[32];
    arg_text(nt_scene_get(args, "pack"), pack, sizeof pack);
    arg_text(nt_scene_get(args, "component"), component, sizeof component);
    arg_text(nt_scene_get(args, "id"), id, sizeof id);
    arg_text(nt_scene_get(args, "parent"), parent, sizeof parent);
    arg_text(nt_scene_get(args, "target"), target, sizeof target);
    arg_text(nt_scene_get(args, "palette"), palette, sizeof palette);
    uint32_t params = NT_JSON_NONE;
    const NtJson *request = nt_scene_json(nt_scene_get(args, "params"), &params);
    char where[SCENE_ERROR_BYTES];
    const char *at = c->at ? c->at : "$";
    Expansion x;
    NtResult r = expansion_begin(s, &x, pack, component, palette, request, request ? params : NT_JSON_NONE, target[0] ? target : id, at);
    if (r) return r;
    const NtJson *j = x.j;
    NtJsonWriter *w;
    if ((r = nt_json_writer_create(nt_allocator_arg(&s->allocator), 0, &w))) return r;
    if (target[0]) {
        /* Applied to an element that is there: merge into its authored fields. */
        const Element *e = scene_element(c->model, target);
        const uint32_t fields = e ? nt_json_field(j, nt_json_field(j, x.component, "targets"), e->op) : NT_JSON_NONE;
        snprintf(where, sizeof where, "%s.target", at);
        if (!e) r = scene_fail(s, where, "Unknown element");
        else if (fields == NT_JSON_NONE) r = scene_fail(s, where, "The component does not apply to an element of that kind");
        if (!r) {
            nt_json_write_begin(w, '{');
            nt_json_write_key(w, "op"); nt_json_write_text(w, e->op);
            nt_json_write_key(w, "id"); nt_json_write_text(w, target);
            for (uint32_t member = nt_json_first(j, fields); member != NT_JSON_NONE && !r; member = nt_json_after(j, fields, member)) {
                char *name = decoded(s, j, member);
                if (!name) { r = NT_RESULT_ALLOCATION_FAILED; break; }
                nt_json_write_key(w, name);
                r = write_merged(&x, w, e->args, nt_json_field(e->args, 0, name), j, member + 1);
                nt_heap_free(&s->allocator, name);
            }
            nt_json_write_end(w);
            if (!r) r = run_written(s, c->model, w, at);
        }
        nt_json_writer_destroy(w);
        return r;
    }
    const uint32_t commands = nt_json_field(j, x.component, "commands");
    snprintf(where, sizeof where, "%s.id", at);
    if (!id[0]) r = scene_fail(s, where, "An id for the component required");
    else if (!scene_text_valid_id(id)) r = scene_fail(s, where, "1 to 63 of A-Z a-z 0-9 _ - . required");
    else if (scene_element(c->model, id)) r = scene_fail(s, where, "An element has this id");
    for (size_t i = 0; !r && i < c->model->resource_count; i++)
        if (!strcmp(c->model->resources[i].id, id)) r = scene_fail(s, where, "A resource has this id");
    snprintf(where, sizeof where, "%s.component", at);
    if (!r && commands == NT_JSON_NONE) r = scene_fail(s, where, "The component is applied to an element: give target");
    if (!r) {
        char op[96];
        text_of(j, nt_json_field(j, command_with_id(j, x.component, "$id"), "op"), op, sizeof op);
        const NtSceneOp *found = nt_scene_find_op(s, op);
        if (!found || found->kind != NT_SCENE_OP_ELEMENT) r = scene_fail(s, where, "The component's root is not a registered element op");
    }
    size_t index = 0;
    for (uint32_t cmd = r ? NT_JSON_NONE : nt_json_first(j, commands); cmd != NT_JSON_NONE && !r; cmd = nt_json_after(j, commands, cmd), index++) {
        if (command_hidden(j, x.component, cmd)) continue;
        nt_json_writer_reset(w);
        r = write_command(&x, w, cmd, parent[0] ? parent : NULL);
        snprintf(where, sizeof where, "%s (%s/%s commands[%zu])", at, pack, component, index);
        if (!r) r = run_written(s, c->model, w, where);
    }
    const uint32_t rules = nt_json_field(j, x.component, "rules");
    if (!r && rules != NT_JSON_NONE && nt_json_token(j, rules)->count) {
        /* Event rules ride on a value that always holds. */
        char on[160];
        snprintf(on, sizeof on, "/pack/%s/on", id);
        nt_json_writer_reset(w);
        nt_json_write_begin(w, '{');
        nt_json_write_key(w, "op"); nt_json_write_text(w, "define");
        nt_json_write_key(w, "path"); nt_json_write_text(w, on);
        nt_json_write_key(w, "value"); nt_json_write_integer(w, 1);
        nt_json_write_key(w, "readonly"); nt_json_write_bool(w, true);
        nt_json_write_end(w);
        r = run_written(s, c->model, w, at);
        int number = 1;
        for (uint32_t rule = r ? NT_JSON_NONE : nt_json_first(j, rules); rule != NT_JSON_NONE && !r; rule = nt_json_after(j, rules, rule), number++) {
            snprintf(where, sizeof where, "%s (%s/%s rules[%d])", at, pack, component, number - 1);
            r = place_rule(c, &x, rule, number, where);
        }
    }
    nt_json_writer_destroy(w);
    return r;
}

static const NtSceneField place_fields[] = {
    {"pack", NT_SCENE_STRING, NT_SCENE_REQUIRED | NT_SCENE_BOUNDED, 1, 63, NULL, NULL, "The registered pack's name (nt_scene_register_pack).", NULL, 0, 0, 0, 0},
    {"component", NT_SCENE_STRING, NT_SCENE_REQUIRED | NT_SCENE_BOUNDED, 1, 63, NULL, NULL, "The component's name within the pack.", NULL, 0, 0, 0, 0},
    {"id", NT_SCENE_STRING, NT_SCENE_BOUNDED, 1, 63, NULL, NULL,
     "The id of the component's root element; every other part's id begins with it and -. Required unless target is given.", NULL, 0, 0, 0, 0},
    {"parent", NT_SCENE_ELEMENT, 0, 0, 0, NULL, NULL, "The element the root goes in; absent, it mounts at the tree root.", NULL, 0, 0, 0, 0},
    {"target", NT_SCENE_ELEMENT, 0, 0, 0, NULL, NULL,
     "Apply the component to this element instead of making one: its fields for the element's kind are merged into the element's.", NULL, 0, 0, 0, 0},
    {"palette", NT_SCENE_CHOICE, 0, 0, 0, "velvet tidal copper pearl ember moss dusk frost", "\"velvet\"",
     "The page palette whose roles the component's colours take.", NULL, 0, 0, 0, 0},
    {"params", NT_SCENE_JSON, 0, 0, 0, NULL, NULL, "Values for the component's parameters, by name; absent ones take their defaults.", NULL, 0, 0, 0, 0},
};

NtResult scene_register_place(NtScene *scene)
{
    const NtSceneOp op = {.name = "place", .help = "Place a component of a registered pack, with its parts, colours from a page palette and its rules (docs/PACKS.md).",
                          .kind = NT_SCENE_OP_COMMAND, .fields = place_fields, .field_count = sizeof place_fields / sizeof *place_fields,
                          .check = NULL, .apply = op_place, .user = NULL, .flags = 0, .realizes = "nt_scene_register_pack nt_scene_expand",
                          .save = NULL, .load = NULL, .collect = NULL};
    return nt_scene_register(scene, &op);
}
