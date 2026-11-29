#ifndef NOCTURNE_JSON_H
#define NOCTURNE_JSON_H

#include <nocturne/base.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A strict, bounded JSON reader and writer for untrusted input.
 *
 * The reader accepts RFC 8259 JSON with these additional rules: strings are
 * valid UTF-8 without raw control characters, escapes pair surrogates, object
 * keys are unique after unescaping, and numbers convert to the correctly
 * rounded binary64 value with magnitude at most 1e100 (larger magnitudes and
 * exponents are rejected, not saturated). Whitespace is space, tab, CR, LF. */

typedef enum NtJsonType {
    NT_JSON_OBJECT = 1, NT_JSON_ARRAY, NT_JSON_STRING, NT_JSON_NUMBER,
    NT_JSON_TRUE, NT_JSON_FALSE, NT_JSON_NULL
} NtJsonType;

/* Zero members select the stock limits: 16 MiB of text, 16384 tokens and
 * a nesting depth of 24 values (a scalar inside 23 containers). */
typedef struct NtJsonLimits { size_t bytes, tokens; uint32_t depth; } NtJsonLimits;

/* Tokens are stored in document order. A container's members follow it;
 * next is the index just past its subtree. count is the number of array
 * items or object members. An object member is a key token (a string)
 * followed by its value. start and end are byte offsets into the text. */
typedef struct NtJsonToken {
    NtJsonType type;
    uint32_t start, end, next, count;
    double number;
} NtJsonToken;

#define NT_JSON_NONE UINT32_MAX

typedef struct NtJson NtJson;
typedef struct NtJsonError { size_t offset; char message[96]; } NtJsonError;

/* Parse one complete value with an owned copy of the text. On failure the
 * error (optional) records the byte offset and reason and out is unchanged. */
NtResult nt_json_parse(const NtAllocator *allocator, NtByteView text, const NtJsonLimits *limits,
                       NtJson **out, NtJsonError *error);
void nt_json_destroy(NtJson *json);
size_t nt_json_count(const NtJson *json);
/* NULL for an index out of range. Index 0 is the root. */
const NtJsonToken *nt_json_token(const NtJson *json, uint32_t index);
NtByteView nt_json_text(const NtJson *json);
/* The exact source bytes of one value, escapes included. */
NtByteView nt_json_span(const NtJson *json, uint32_t index);
/* The value of a member, or NT_JSON_NONE when the token is not an object
 * or has no such key. Keys compare after unescaping. */
uint32_t nt_json_field(const NtJson *json, uint32_t object, const char *key);
/* Walk children: first returns the first item (array) or key (object),
 * after returns the following one; both return NT_JSON_NONE at the end. */
uint32_t nt_json_first(const NtJson *json, uint32_t container);
uint32_t nt_json_after(const NtJson *json, uint32_t container, uint32_t child);
/* Decode a string token to UTF-8 and a terminating NUL. A decoded NUL,
 * a non-string token or too small a capacity fails. length is optional. */
NtResult nt_json_string(const NtJson *json, uint32_t index, char *out, size_t capacity, size_t *length);
/* Decode a string token to Unicode scalars. count receives the full count
 * even when capacity is too small (INSUFFICIENT_BUFFER). */
NtResult nt_json_scalars(const NtJson *json, uint32_t index, uint32_t *out, size_t capacity, size_t *count);
bool nt_json_string_equal(const NtJson *json, uint32_t index, const char *utf8);
/* Deep, type-strict equality: numbers by value, strings by scalars and
 * objects regardless of member order. */
bool nt_json_equal(const NtJson *a, uint32_t ai, const NtJson *b, uint32_t bi);

/* Exact decimal conversion of one JSON number spelling. */
NtResult nt_json_decimal(NtByteView text, double *out);
/* The exact decimal expansion of a finite binary64 value of magnitude at
 * most 1e100; integers have no point and negative zero is "-0.0". Needs at
 * most 1080 bytes including the terminating NUL. */
NtResult nt_json_number_format(double value, char *out, size_t capacity, size_t *length);

/* A growable output buffer that inserts commas itself. The first failure
 * is sticky: later writes do nothing and nt_json_writer_status reports it.
 * A limit of zero selects the stock text limit. */
typedef struct NtJsonWriter NtJsonWriter;
/* Strict RFC 4648 base64 with padding (whitespace is not allowed), for
 * binary resources carried in JSON strings. NULL out queries the decoded
 * length; a short capacity is OUT_OF_RANGE and writes nothing. */
NtResult nt_base64_decode(NtByteView text, void *out, size_t capacity, size_t *count);
NtResult nt_json_writer_create(const NtAllocator *allocator, size_t limit, NtJsonWriter **out);
void nt_json_writer_destroy(NtJsonWriter *writer);
void nt_json_writer_reset(NtJsonWriter *writer);
NtResult nt_json_writer_status(const NtJsonWriter *writer);
NtByteView nt_json_writer_view(const NtJsonWriter *writer);
/* Begin an object ('{') or array ('['). End closes the innermost one. */
NtResult nt_json_write_begin(NtJsonWriter *writer, char bracket);
NtResult nt_json_write_end(NtJsonWriter *writer);
NtResult nt_json_write_key(NtJsonWriter *writer, const char *key);
NtResult nt_json_write_string(NtJsonWriter *writer, NtByteView utf8);
NtResult nt_json_write_text(NtJsonWriter *writer, const char *utf8);
NtResult nt_json_write_number(NtJsonWriter *writer, double value);
NtResult nt_json_write_integer(NtJsonWriter *writer, int64_t value);
NtResult nt_json_write_bool(NtJsonWriter *writer, bool value);
NtResult nt_json_write_null(NtJsonWriter *writer);
/* One complete, already valid JSON value written verbatim. */
NtResult nt_json_write_raw(NtJsonWriter *writer, NtByteView json);

#ifdef __cplusplus
}
#endif
#endif
