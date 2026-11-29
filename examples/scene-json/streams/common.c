#include "streams.h"

#include <string.h>

const char *param_text(const NtJson *params, uint32_t at, const char *name, char *buffer, size_t size)
{
    buffer[0] = 0;
    const uint32_t field = params ? nt_json_field(params, at, name) : NT_JSON_NONE;
    if (field != NT_JSON_NONE) nt_json_string(params, field, buffer, size, NULL);
    return buffer;
}

bool param_number(const NtJson *params, uint32_t at, const char *name, double *out)
{
    const uint32_t field = params ? nt_json_field(params, at, name) : NT_JSON_NONE;
    const NtJsonToken *t = field != NT_JSON_NONE ? nt_json_token(params, field) : NULL;
    if (!t || t->type != NT_JSON_NUMBER) return false;
    *out = t->number;
    return true;
}
