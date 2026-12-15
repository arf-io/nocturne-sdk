#ifndef NOCTURNE_INTERNAL_RENDER_WIRE_H
#define NOCTURNE_INTERNAL_RENDER_WIRE_H

#include "render_list.h"
#include <string.h>

static inline void nt_wire_put32(unsigned char *out, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) out[i] = (unsigned char)(value >> (8 * i));
}

static inline uint32_t nt_wire_get32(const unsigned char *in)
{
    return (uint32_t)in[0] | (uint32_t)in[1] << 8 | (uint32_t)in[2] << 16 | (uint32_t)in[3] << 24;
}

static inline void nt_wire_header(unsigned char *out, uint64_t generation, NtCellSize size,
                                  uint32_t count, uint32_t payload, uint32_t payload_size)
{
    memcpy(out, "NTRL", 4);
    nt_wire_put32(out + 4, NT_RENDER_LIST_VERSION);
    nt_wire_put32(out + 8, (uint32_t)generation);
    nt_wire_put32(out + 12, (uint32_t)(generation >> 32));
    nt_wire_put32(out + 16, size.columns);
    nt_wire_put32(out + 20, size.rows);
    nt_wire_put32(out + 24, 4u | 8u << 8);
    nt_wire_put32(out + 28, count);
    nt_wire_put32(out + 32, payload);
    nt_wire_put32(out + 36, payload_size);
}

#endif
