#ifndef NOCTURNE_EXPRESSION_INTERNAL_H
#define NOCTURNE_EXPRESSION_INTERNAL_H

#include <nocturne/expression.h>

/* What an expression's host leaves read: the clock itself, a number that
 * outgrows +-1e12, or motion that only follows it. Either way its result
 * changes with time alone. */
enum { NT_EXPRESSION_CLOCK = 1u << 0, NT_EXPRESSION_MOTION = 1u << 1 };
/* Reads such a leaf as a number, without writing JSON and reading it back;
 * false leaves it to the host's evaluate. context is the host's. */
typedef bool (*NtExpressionSample)(void *context, const NtJson *json, uint32_t token, uint64_t reference, double *out);
void nt_expression_mark(NtExpression *expression, unsigned reads, NtExpressionSample sample);
bool nt_expression_moves(const NtExpression *expression);
/* The formula reads a clock, or a value a clock wrote: its numbers may pass
 * +-1e12, up to 2^53 - 1 for the result. */
bool nt_expression_wide(const NtExpression *expression, const NtStore *store);
/* nt_store_set_number for the result of such a formula. */
NtResult nt_store_set_clock(NtStore *store, uint32_t slot, double value);

#endif
