#ifndef NOCTURNE_EXPRESSION_H
#define NOCTURNE_EXPRESSION_H

#include <nocturne/json.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Typed values, the numeric and data expression languages and condition
 * trees of the Nocturne command contract, usable without a scene.
 *
 * A store holds values by absolute path ("/..." of at most 127 bytes) in
 * stable slots. A number is a finite double within +-1e12. Boolean, string
 * and JSON values hold one JSON value of at most 4095 bytes, 128 tokens and
 * 8 levels whose root type matches the kind (JSON accepts any root). */
typedef enum NtDataKind { NT_DATA_NUMBER, NT_DATA_BOOLEAN, NT_DATA_STRING, NT_DATA_JSON } NtDataKind;
enum {
    NT_DATA_PATH_BYTES = 128, NT_DATA_PAYLOAD_BYTES = 4095, NT_DATA_PAYLOAD_TOKENS = 128,
    NT_DATA_PAYLOAD_DEPTH = 8, NT_EXPRESSION_NODES = 31, NT_EXPRESSION_DEPTH = 8,
    NT_EXPRESSION_CHILDREN = 16, NT_CONDITION_NODES = 31, NT_CONDITION_DEPTH = 8
};
#define NT_DATA_NUMBER_LIMIT 1e12

typedef struct NtStore NtStore;
NtResult nt_store_create(const NtAllocator *allocator, NtStore **out);
void nt_store_destroy(NtStore *store);
/* A deep copy that keeps every slot index. */
NtResult nt_store_clone(const NtStore *store, NtStore **out);
/* Define a new path in the lowest free slot. A number takes a JSON number
 * literal, or an empty view for zero. Other kinds require a literal of
 * their own root type. A duplicate path fails. */
NtResult nt_store_define(NtStore *store, const char *path, NtDataKind kind, NtByteView literal, uint32_t *slot);
NtResult nt_store_remove(NtStore *store, uint32_t slot);
/* The slot of a path, or NT_JSON_NONE. */
uint32_t nt_store_find(const NtStore *store, const char *path);
/* One past the highest slot ever used; iterate and skip unused slots. */
uint32_t nt_store_slots(const NtStore *store);
bool nt_store_used(const NtStore *store, uint32_t slot);
const char *nt_store_path(const NtStore *store, uint32_t slot);
NtDataKind nt_store_kind(const NtStore *store, uint32_t slot);
double nt_store_number(const NtStore *store, uint32_t slot);
/* The typed value as a parsed document (root token 0), NULL for numbers. */
const NtJson *nt_store_json(const NtStore *store, uint32_t slot);
NtResult nt_store_set_number(NtStore *store, uint32_t slot, double value);
/* Assign a typed value from one token of a document; the kind is kept. */
NtResult nt_store_set_json(NtStore *store, uint32_t slot, const NtJson *json, uint32_t token);
/* Write a slot's value as JSON (numbers exactly). */
NtResult nt_store_write(const NtStore *store, uint32_t slot, NtJsonWriter *out);

/* A delivered event ("intent") as an expression sees it. Fields absent at
 * the source are zero. The payload document is optional (root token 0). */
typedef struct NtExpressionIntent {
    uint64_t id, message_sequence, at_us;
    double value, message_id, action_id;
    const NtJson *payload;
} NtExpressionIntent;

/* A JSON pointer ("" or "/a/0/~1b") of at most 127 bytes into a payload:
 * object keys after unescaping, array indices below 128 without leading zeros. */
bool nt_payload_path_valid(const char *path);
NtResult nt_payload_resolve(const NtJson *json, uint32_t root, const char *path, uint32_t *out);

/* NUMERIC is the numeric formula language: numbers within +-1e12, {"path"}
 * of a number value, {"intentField"}, {"intentPath"}, and the operators
 * add subtract multiply divide min max negate abs clamp floor ceil round lerp
 * remap convert. DATA adds literals of any type, {"literal"}, typed paths
 * with "pointer", concat and or not equal if array object lessThan
 * lessOrEqual greaterThan greaterOrEqual, and numeric operators over data.
 * DATA sources are bounded like a payload, without the leaves the host takes:
 * those are the host's to bound. Every intermediate number must
 * stay within +-1e12; any failure fails the whole evaluation. Only "if"
 * evaluates lazily: every other operator evaluates all operands in order. */
typedef enum NtExpressionLanguage { NT_EXPRESSION_NUMERIC, NT_EXPRESSION_DATA } NtExpressionLanguage;

/* Extension leaves. compile may claim an object the language does not
 * define: set *claimed, *numeric (it always yields a number) and a
 * reference, or return an error to reject it. evaluate receives the leaf
 * (the expression's own copy of the source and the leaf's token) and the
 * reference, and writes exactly one JSON value. A claimed leaf counts as
 * one node; only a numeric leaf is admitted by NUMERIC and numeric operators. */
typedef struct NtExpressionHost {
    void *context;
    NtResult (*compile)(void *context, const NtJson *json, uint32_t token, bool *claimed, bool *numeric,
                        uint64_t *reference);
    NtResult (*evaluate)(void *context, const NtJson *json, uint32_t token, uint64_t reference, NtJsonWriter *out);
} NtExpressionHost;

typedef struct NtExpression NtExpression;
/* Paths resolve to slots once, against the store given here. host may be NULL. */
NtResult nt_expression_compile(const NtAllocator *allocator, const NtStore *store, NtExpressionLanguage language,
                               const NtJson *json, uint32_t token, const NtExpressionHost *host,
                               NtExpression **out);
NtResult nt_expression_clone(const NtExpression *expression, NtExpression **out);
void nt_expression_destroy(NtExpression *expression);
NtExpressionLanguage nt_expression_language(const NtExpression *expression);
size_t nt_expression_nodes(const NtExpression *expression);
bool nt_expression_uses_intent(const NtExpression *expression);
bool nt_expression_uses_slot(const NtExpression *expression, uint32_t slot);
bool nt_expression_uses_host(const NtExpression *expression);
NtByteView nt_expression_source(const NtExpression *expression);
/* Evaluate against values (typically a copy taken before a tick). intent
 * may be NULL. The host given here serves claimed leaves. The result is
 * one JSON value; the number form also requires a number within +-1e12. */
NtResult nt_expression_evaluate(const NtExpression *expression, const NtStore *values,
                                const NtExpressionIntent *intent, const NtExpressionHost *host,
                                NtJsonWriter *out);
NtResult nt_expression_number(const NtExpression *expression, const NtStore *values,
                              const NtExpressionIntent *intent, const NtExpressionHost *host, double *out);

/* Condition trees: {"all":[...]}, {"any":[...]}, {"not":C} and leaves
 * {"path","comparison","value"|"min"+"max","hysteresis"} over number values
 * or {"intentValue":{...}} over the candidate intent's value. Comparisons
 * are above below equal not-equal at-least at-most between. Constants are
 * within +-1e6. Each leaf keeps Schmitt state: its hysteresis applies while
 * it was last true. Every leaf is evaluated (no short circuit). */
typedef enum NtComparison {
    NT_COMPARE_ABOVE, NT_COMPARE_BELOW, NT_COMPARE_EQUAL, NT_COMPARE_NOT_EQUAL,
    NT_COMPARE_AT_LEAST, NT_COMPARE_AT_MOST, NT_COMPARE_BETWEEN
} NtComparison;
typedef struct NtCondition NtCondition;
NtResult nt_condition_compile(const NtAllocator *allocator, const NtStore *store, const NtJson *json,
                              uint32_t token, NtCondition **out);
/* One leaf over a number slot, as a trigger's scalar source form. */
NtResult nt_condition_scalar(const NtAllocator *allocator, const NtStore *store, uint32_t slot,
                             NtComparison comparison, double value, double hysteresis, NtCondition **out);
NtResult nt_condition_clone(const NtCondition *condition, NtCondition **out);
void nt_condition_destroy(NtCondition *condition);
size_t nt_condition_nodes(const NtCondition *condition);
bool nt_condition_uses_slot(const NtCondition *condition, uint32_t slot);
bool nt_condition_uses_intent(const NtCondition *condition);
/* Evaluate and update every node's state; candidate may be NULL. */
bool nt_condition_evaluate(NtCondition *condition, const NtStore *values, const NtExpressionIntent *candidate);
/* Last truth of each node in document order, for snapshots. */
size_t nt_condition_state(const NtCondition *condition, bool *truth, size_t capacity);
NtResult nt_condition_restore(NtCondition *condition, const bool *truth, size_t count);

#ifdef __cplusplus
}
#endif
#endif
