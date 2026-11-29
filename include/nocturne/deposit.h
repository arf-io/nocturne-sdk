#ifndef NOCTURNE_DEPOSIT_H
#define NOCTURNE_DEPOSIT_H

#include <nocturne/particle.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Matter that settled: one store for particles at rest on a floor, on
 * surface triangles or in cells. Each deposit belongs to a surface (0 to
 * NT_DEPOSIT_SURFACES - 1, the caller's receiver: a floor, a mesh surface,
 * a cell grid) whose rules decide what is kept:
 *   - a deposit is kept individually, in the lowest free slot, while its
 *     surface holds fewer than max_individual of them;
 *   - past that, MERGE_TO_TILE gathers it into a tile: the first held tile
 *     in slot order of the same surface, group, kind and key whose normal
 *     agrees (dot above normal_agreement, zero selecting 0.999999; below -1
 *     any normal) counts one more, adds its mass and restarts its clock;
 *     else a new tile opens in the lowest free slot while the surface holds
 *     fewer than max_tiles, with the shape the caller gives;
 *   - anything else is rejected, as is a tile already counting UINT32_MAX.
 * A nonzero retention_us removes an entry retention_us after its clock; a
 * nonzero fade_us also fades it over the last fade_us (nt_deposits_fade).
 * Zero rules keep nothing. */
enum { NT_DEPOSIT_SURFACES = 256, NT_DEPOSIT_MAX = 4096 };

typedef enum NtDepositOverflow { NT_DEPOSIT_REJECT_NEW, NT_DEPOSIT_MERGE_TO_TILE } NtDepositOverflow;
/* A tile's color: the opening shape's (stock), or the mass-weighted mean
 * of its deposits' straight RGBA, each channel rounded half up. */
typedef enum NtDepositTileColor { NT_DEPOSIT_TILE_FIRST, NT_DEPOSIT_TILE_MASS_MEAN } NtDepositTileColor;

typedef struct NtDepositRules {
    uint32_t max_individual, max_tiles;
    NtDepositOverflow overflow;
    NtTimeUs retention_us, fade_us;
    double normal_agreement;
    NtDepositTileColor tile_color;
} NtDepositRules;

/* One deposit. id, group, key, kind, user and particle are the caller's:
 * the particle is the settled state that re-emission copies. Zero mass
 * counts one. */
typedef struct NtDeposit {
    uint64_t id;
    uint32_t surface, group;
    int64_t key[4];                /* Tiles merge equal keys: a triangle, a floor cell. */
    uint64_t kind;                 /* Tiles merge only equal kinds. */
    NtVec3 position, normal;
    double size, angle, mass;
    NtRgba color;
    uint64_t user;
    NtParticleState particle;
    NtTimeUs at_us;                /* Set by the store. */
} NtDeposit;

/* What a newly opened tile looks like: three vertices are a triangle, four
 * a quad drawn as (0, 1, 2) and (0, 2, 3). */
typedef struct NtDepositShape {
    NtVec3 vertices[4];
    uint32_t vertex_count;
    NtRgba color;
    uint64_t user;
} NtDepositShape;

typedef struct NtDepositTile {
    uint32_t surface, group;
    int64_t key[4];
    uint64_t kind;
    NtVec3 normal;
    NtDepositShape shape;          /* color follows the surface's tile_color. */
    uint32_t count;                /* Deposits held. */
    double mass;
    uint64_t released;             /* Deposits taken out so far: the next release's index. */
    NtTimeUs opened_us, at_us;     /* at_us: opened or last merged. */
    NtDeposit first;               /* The deposit that opened it. */
} NtDepositTile;

typedef enum NtDepositOutcome {
    NT_DEPOSIT_STORED, NT_DEPOSIT_MERGED, NT_DEPOSIT_TILED, NT_DEPOSIT_REJECTED
} NtDepositOutcome;

/* Zero capacities select 512 deposits and 256 tiles, at most
 * NT_DEPOSIT_MAX each. expired, when set, sees each entry that retention
 * removes, before it is removed: deposit or tile is NULL. An error from it
 * stops nt_deposits_advance with the entries checked so far removed. */
typedef struct NtDepositsOptions {
    uint32_t capacity, tile_capacity;
    NtResult (*expired)(void *user, size_t slot, const NtDeposit *deposit, const NtDepositTile *tile);
    void *user;
} NtDepositsOptions;

NtResult nt_deposits_create(const NtAllocator *allocator, const NtDepositsOptions *options, NtDeposits **out);
void nt_deposits_destroy(NtDeposits *deposits);
NtResult nt_deposits_set_rules(NtDeposits *deposits, uint32_t surface, const NtDepositRules *rules);
NtResult nt_deposits_rules(const NtDeposits *deposits, uint32_t surface, NtDepositRules *out);
/* Deposit at now. shape describes a tile that this deposit opens; NULL is
 * a zero shape. slot receives the deposit's or tile's slot; it may be NULL. */
NtResult nt_deposits_add(NtDeposits *deposits, const NtDeposit *deposit, const NtDepositShape *shape, NtTimeUs now,
                         NtDepositOutcome *outcome, size_t *slot);
/* Remove the entries whose retention has run out by now, deposits then
 * tiles, each in slot order. */
NtResult nt_deposits_advance(NtDeposits *deposits, NtTimeUs now);
NtResult nt_deposits_capacity(const NtDeposits *deposits, size_t *capacity, size_t *tile_capacity);
/* Held deposits and tiles of one surface. */
NtResult nt_deposits_count(const NtDeposits *deposits, uint32_t surface, size_t *held, size_t *tiles);
/* Slots in order; an empty slot writes only used=false. */
NtResult nt_deposits_get(const NtDeposits *deposits, size_t slot, bool *used, NtDeposit *out);
NtResult nt_deposits_tile(const NtDeposits *deposits, size_t slot, bool *used, NtDepositTile *out);
/* Free a deposit's slot (a deposit lifted back into the air). */
NtResult nt_deposits_remove(NtDeposits *deposits, size_t slot);
/* Take count deposits out of a tile: its count and mass shrink by count
 * shares, released grows by count, and the slot is freed at zero.
 * OUT_OF_RANGE for an empty slot or more than it holds. */
NtResult nt_deposits_take(NtDeposits *deposits, size_t tile_slot, uint32_t count);
/* Replace a slot wholesale, for restoring a capture; used=false empties it.
 * A tile's mean color restarts from its color and mass. */
NtResult nt_deposits_put(NtDeposits *deposits, size_t slot, bool used, const NtDeposit *deposit);
NtResult nt_deposits_put_tile(NtDeposits *deposits, size_t slot, bool used, const NtDepositTile *tile);
/* Copy every slot and rule; the capacities must be equal. */
NtResult nt_deposits_copy(const NtDeposits *from, NtDeposits *to);
/* Opacity of an entry whose clock reads at_us: 1 without retention or
 * fade, else (retention - age) / fade clamped to 0..1, and 0 once retained
 * time is over. */
NtResult nt_deposits_fade(const NtDepositRules *rules, NtTimeUs at_us, NtTimeUs now, double *out);

#ifdef __cplusplus
}
#endif
#endif
