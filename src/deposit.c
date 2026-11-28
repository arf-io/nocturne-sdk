#include <nocturne/deposit.h>

#include "allocator.h"
#include "nt_math.h"

#include <string.h>

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

typedef struct DepositSlot { bool used; NtDeposit deposit; } DepositSlot;
/* sums: mass-weighted channel sums for the mean color. */
typedef struct TileSlot { bool used; NtDepositTile tile; double sums[4]; } TileSlot;

struct NtDeposits {
    NtAllocator allocator;
    NtDepositsOptions options;
    NtDepositRules rules[NT_DEPOSIT_SURFACES];
    DepositSlot *deposits;
    TileSlot *tiles;
};

NT_DECLARE_ALIGNMENT(NtDeposits);
NT_DECLARE_ALIGNMENT(DepositSlot);
NT_DECLARE_ALIGNMENT(TileSlot);

void nt_deposits_destroy(NtDeposits *d)
{
    if (!d) return;
    const NtAllocator allocator = d->allocator;
    nt_release(&allocator,d->deposits,d->options.capacity*sizeof(DepositSlot),NT_ALIGNMENT(DepositSlot));
    nt_release(&allocator,d->tiles,d->options.tile_capacity*sizeof(TileSlot),NT_ALIGNMENT(TileSlot));
    nt_release(&allocator,d,sizeof(*d),NT_ALIGNMENT(NtDeposits));
}

NtResult nt_deposits_create(const NtAllocator *allocator, const NtDepositsOptions *options, NtDeposits **out)
{
    NtAllocator resolved;
    if (!out || !nt_allocator_get(allocator,&resolved)) return NT_RESULT_INVALID_ARGUMENT;
    NtDepositsOptions o = options ? *options : (NtDepositsOptions){0};
    o.capacity = o.capacity ? o.capacity : 512;
    o.tile_capacity = o.tile_capacity ? o.tile_capacity : 256;
    if (o.capacity > NT_DEPOSIT_MAX || o.tile_capacity > NT_DEPOSIT_MAX) return NT_RESULT_OUT_OF_RANGE;
    NtDeposits *d = nt_allocate(&resolved,sizeof(*d),NT_ALIGNMENT(NtDeposits));
    if (!d) return NT_RESULT_ALLOCATION_FAILED;
    memset(d,0,sizeof(*d));
    d->allocator = resolved;
    d->options = o;
    d->deposits = nt_allocate(&resolved,o.capacity*sizeof(DepositSlot),NT_ALIGNMENT(DepositSlot));
    d->tiles = nt_allocate(&resolved,o.tile_capacity*sizeof(TileSlot),NT_ALIGNMENT(TileSlot));
    if (!d->deposits || !d->tiles) {
        if (!d->deposits) d->options.capacity = 0;
        if (!d->tiles) d->options.tile_capacity = 0;
        nt_deposits_destroy(d);
        return NT_RESULT_ALLOCATION_FAILED;
    }
    memset(d->deposits,0,o.capacity*sizeof(DepositSlot));
    memset(d->tiles,0,o.tile_capacity*sizeof(TileSlot));
    *out = d;
    return NT_RESULT_OK;
}

NtResult nt_deposits_set_rules(NtDeposits *d, uint32_t surface, const NtDepositRules *rules)
{
    if (!d || !rules || surface >= NT_DEPOSIT_SURFACES ||
        (rules->overflow != NT_DEPOSIT_REJECT_NEW && rules->overflow != NT_DEPOSIT_MERGE_TO_TILE) ||
        (rules->tile_color != NT_DEPOSIT_TILE_FIRST && rules->tile_color != NT_DEPOSIT_TILE_MASS_MEAN) ||
        !isfinite(rules->normal_agreement) || rules->normal_agreement > 1)
        return NT_RESULT_INVALID_ARGUMENT;
    d->rules[surface] = *rules;
    return NT_RESULT_OK;
}

NtResult nt_deposits_rules(const NtDeposits *d, uint32_t surface, NtDepositRules *out)
{
    if (!d || !out || surface >= NT_DEPOSIT_SURFACES) return NT_RESULT_INVALID_ARGUMENT;
    *out = d->rules[surface];
    return NT_RESULT_OK;
}

static bool finite3(NtVec3 v) { return isfinite(v.x) && isfinite(v.y) && isfinite(v.z); }

static double mass_of(const NtDeposit *deposit) { return deposit->mass ? deposit->mass : 1; }

static NtRgba mean_color(const TileSlot *t)
{
    const double m = t->tile.mass;
    uint8_t c[4];
    for (int k = 0; k < 4; ++k) {
        const double v = m > 0 ? floor(t->sums[k]/m+.5) : 0;
        c[k] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
    }
    return (NtRgba){c[0],c[1],c[2],c[3]};
}

static void accumulate(TileSlot *t, NtRgba color, double mass)
{
    t->sums[0] += mass*color.red;
    t->sums[1] += mass*color.green;
    t->sums[2] += mass*color.blue;
    t->sums[3] += mass*color.alpha;
}

NtResult nt_deposits_add(NtDeposits *d, const NtDeposit *deposit, const NtDepositShape *shape, NtTimeUs now,
                         NtDepositOutcome *outcome, size_t *slot)
{
    const NtDepositShape none = {.vertex_count=0};
    if (!shape) shape = &none;
    if (!d || !deposit || !outcome || deposit->surface >= NT_DEPOSIT_SURFACES || !finite3(deposit->position) ||
        !finite3(deposit->normal) || !isfinite(deposit->mass) || deposit->mass < 0 || shape->vertex_count > 4 ||
        (shape->vertex_count && shape->vertex_count < 3)) return NT_RESULT_INVALID_ARGUMENT;
    for (uint32_t k = 0; k < shape->vertex_count; ++k)
        if (!finite3(shape->vertices[k])) return NT_RESULT_INVALID_ARGUMENT;
    const NtDepositRules *rules = &d->rules[deposit->surface];
    const uint32_t capacity = d->options.capacity, tile_capacity = d->options.tile_capacity;
    uint32_t count = 0;
    size_t free_slot = capacity;
    for (size_t i = 0; i < capacity; ++i) {
        if (d->deposits[i].used && d->deposits[i].deposit.surface == deposit->surface) ++count;
        if (!d->deposits[i].used && free_slot == capacity) free_slot = i;
    }
    if (count < rules->max_individual && free_slot < capacity) {
        d->deposits[free_slot].used = true;
        d->deposits[free_slot].deposit = *deposit;
        d->deposits[free_slot].deposit.at_us = now;
        *outcome = NT_DEPOSIT_STORED;
        if (slot) *slot = free_slot;
        return NT_RESULT_OK;
    }
    *outcome = NT_DEPOSIT_REJECTED;
    if (rules->overflow != NT_DEPOSIT_MERGE_TO_TILE) return NT_RESULT_OK;
    const NtVec3 n = deposit->normal;
    const double agreement = rules->normal_agreement ? rules->normal_agreement : .999999;
    const double mass = mass_of(deposit);
    uint32_t tiles = 0;
    size_t free_tile = tile_capacity;
    for (size_t i = 0; i < tile_capacity; ++i) {
        TileSlot *t = &d->tiles[i];
        if (!t->used) {
            if (free_tile == tile_capacity) free_tile = i;
            continue;
        }
        if (t->tile.surface != deposit->surface) continue;
        ++tiles;
        const NtVec3 m = t->tile.normal;
        const bool agrees = agreement < -1 || m.x*n.x+m.y*n.y+m.z*n.z > agreement;
        if (agrees && !memcmp(t->tile.key,deposit->key,sizeof(deposit->key)) && t->tile.group == deposit->group &&
            t->tile.kind == deposit->kind) {
            if (t->tile.count == UINT32_MAX) return NT_RESULT_OK;
            ++t->tile.count;
            t->tile.mass += mass;
            t->tile.at_us = now;
            accumulate(t,deposit->color,mass);
            if (rules->tile_color == NT_DEPOSIT_TILE_MASS_MEAN) t->tile.shape.color = mean_color(t);
            *outcome = NT_DEPOSIT_MERGED;
            if (slot) *slot = i;
            return NT_RESULT_OK;
        }
    }
    if (tiles >= rules->max_tiles || free_tile == tile_capacity) return NT_RESULT_OK;
    TileSlot *t = &d->tiles[free_tile];
    t->used = true;
    t->tile = (NtDepositTile){.surface=deposit->surface,.group=deposit->group,.kind=deposit->kind,.normal=n,.shape=*shape,
                              .count=1,.mass=mass,.released=0,.opened_us=now,.at_us=now,.first=*deposit};
    memcpy(t->tile.key,deposit->key,sizeof(deposit->key));
    t->tile.first.at_us = now;
    memset(t->sums,0,sizeof(t->sums));
    accumulate(t,deposit->color,mass);
    if (rules->tile_color == NT_DEPOSIT_TILE_MASS_MEAN) t->tile.shape.color = mean_color(t);
    *outcome = NT_DEPOSIT_TILED;
    if (slot) *slot = free_tile;
    return NT_RESULT_OK;
}

static bool retired(NtTimeUs retention, NtTimeUs at, NtTimeUs now)
{
    return retention && now >= at && now-at >= retention;
}

NtResult nt_deposits_advance(NtDeposits *d, NtTimeUs now)
{
    if (!d) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < d->options.capacity; ++i) {
        DepositSlot *s = &d->deposits[i];
        if (!s->used || !retired(d->rules[s->deposit.surface].retention_us,s->deposit.at_us,now)) continue;
        if (d->options.expired) {
            const NtResult r = d->options.expired(d->options.user,i,&s->deposit,NULL);
            if (r != NT_RESULT_OK) return r;
        }
        s->used = false;
    }
    for (size_t i = 0; i < d->options.tile_capacity; ++i) {
        TileSlot *s = &d->tiles[i];
        if (!s->used || !retired(d->rules[s->tile.surface].retention_us,s->tile.at_us,now)) continue;
        if (d->options.expired) {
            const NtResult r = d->options.expired(d->options.user,i,NULL,&s->tile);
            if (r != NT_RESULT_OK) return r;
        }
        s->used = false;
    }
    return NT_RESULT_OK;
}

NtResult nt_deposits_capacity(const NtDeposits *d, size_t *capacity, size_t *tile_capacity)
{
    if (!d || !capacity || !tile_capacity) return NT_RESULT_INVALID_ARGUMENT;
    *capacity = d->options.capacity;
    *tile_capacity = d->options.tile_capacity;
    return NT_RESULT_OK;
}

NtResult nt_deposits_count(const NtDeposits *d, uint32_t surface, size_t *held, size_t *tiles)
{
    if (!d || !held || !tiles || surface >= NT_DEPOSIT_SURFACES) return NT_RESULT_INVALID_ARGUMENT;
    size_t a = 0, b = 0;
    for (size_t i = 0; i < d->options.capacity; ++i) a += d->deposits[i].used && d->deposits[i].deposit.surface == surface;
    for (size_t i = 0; i < d->options.tile_capacity; ++i) b += d->tiles[i].used && d->tiles[i].tile.surface == surface;
    *held = a;
    *tiles = b;
    return NT_RESULT_OK;
}

NtResult nt_deposits_get(const NtDeposits *d, size_t slot, bool *used, NtDeposit *out)
{
    if (!d || !used || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (slot >= d->options.capacity) return NT_RESULT_OUT_OF_RANGE;
    *used = d->deposits[slot].used;
    if (*used) *out = d->deposits[slot].deposit;
    return NT_RESULT_OK;
}

NtResult nt_deposits_tile(const NtDeposits *d, size_t slot, bool *used, NtDepositTile *out)
{
    if (!d || !used || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (slot >= d->options.tile_capacity) return NT_RESULT_OUT_OF_RANGE;
    *used = d->tiles[slot].used;
    if (*used) *out = d->tiles[slot].tile;
    return NT_RESULT_OK;
}

NtResult nt_deposits_remove(NtDeposits *d, size_t slot)
{
    if (!d) return NT_RESULT_INVALID_ARGUMENT;
    if (slot >= d->options.capacity || !d->deposits[slot].used) return NT_RESULT_OUT_OF_RANGE;
    d->deposits[slot].used = false;
    return NT_RESULT_OK;
}

NtResult nt_deposits_take(NtDeposits *d, size_t slot, uint32_t count)
{
    if (!d || !count) return NT_RESULT_INVALID_ARGUMENT;
    if (slot >= d->options.tile_capacity || !d->tiles[slot].used || count > d->tiles[slot].tile.count)
        return NT_RESULT_OUT_OF_RANGE;
    TileSlot *t = &d->tiles[slot];
    const double share = (double)(t->tile.count-count)/t->tile.count;
    t->tile.count -= count;
    t->tile.released += count;
    t->tile.mass *= share;
    for (int k = 0; k < 4; ++k) t->sums[k] *= share;
    if (!t->tile.count) memset(t,0,sizeof(*t));
    return NT_RESULT_OK;
}

NtResult nt_deposits_put(NtDeposits *d, size_t slot, bool used, const NtDeposit *deposit)
{
    if (!d || (used && (!deposit || deposit->surface >= NT_DEPOSIT_SURFACES || !finite3(deposit->position) ||
                        !finite3(deposit->normal)))) return NT_RESULT_INVALID_ARGUMENT;
    if (slot >= d->options.capacity) return NT_RESULT_OUT_OF_RANGE;
    d->deposits[slot].used = used;
    if (used) d->deposits[slot].deposit = *deposit;
    else memset(&d->deposits[slot].deposit,0,sizeof(NtDeposit));
    return NT_RESULT_OK;
}

NtResult nt_deposits_put_tile(NtDeposits *d, size_t slot, bool used, const NtDepositTile *tile)
{
    if (!d || (used && (!tile || tile->surface >= NT_DEPOSIT_SURFACES || !tile->count || !isfinite(tile->mass) ||
                        tile->mass < 0 || tile->shape.vertex_count > 4))) return NT_RESULT_INVALID_ARGUMENT;
    if (slot >= d->options.tile_capacity) return NT_RESULT_OUT_OF_RANGE;
    TileSlot *t = &d->tiles[slot];
    memset(t,0,sizeof(*t));
    if (!used) return NT_RESULT_OK;
    t->used = true;
    t->tile = *tile;
    accumulate(t,tile->shape.color,tile->mass);
    return NT_RESULT_OK;
}

NtResult nt_deposits_copy(const NtDeposits *from, NtDeposits *to)
{
    if (!from || !to) return NT_RESULT_INVALID_ARGUMENT;
    if (from->options.capacity != to->options.capacity || from->options.tile_capacity != to->options.tile_capacity)
        return NT_RESULT_INVALID_ARGUMENT;
    if (from == to) return NT_RESULT_OK;
    memcpy(to->rules,from->rules,sizeof(from->rules));
    memcpy(to->deposits,from->deposits,from->options.capacity*sizeof(DepositSlot));
    memcpy(to->tiles,from->tiles,from->options.tile_capacity*sizeof(TileSlot));
    return NT_RESULT_OK;
}

NtResult nt_deposits_fade(const NtDepositRules *rules, NtTimeUs at_us, NtTimeUs now, double *out)
{
    if (!rules || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (!rules->retention_us || !rules->fade_us) { *out = 1; return NT_RESULT_OK; }
    const NtTimeUs age = now >= at_us ? now-at_us : 0;
    if (age >= rules->retention_us) { *out = 0; return NT_RESULT_OK; }
    const double f = (double)(rules->retention_us-age)/(double)rules->fade_us;
    *out = f < 0 ? 0 : f > 1 ? 1 : f;
    return NT_RESULT_OK;
}
