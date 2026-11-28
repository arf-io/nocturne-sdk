/* The deposit store: per-surface caps, merging into tiles by key, group,
 * kind and normal, lowest-free-slot reuse, retention and fade, the expiry
 * hook, mass-weighted tile colors, taking from tiles, and captures. */
#include <nocturne/deposit.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"deposits consumer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static const NtDepositShape triangle = {.vertices={{0,0,0},{1,0,0},{0,0,1}},.vertex_count=3,.color={1,2,3,255}};

static void caps(void)
{
    NtDeposits *d = NULL;
    OK(nt_deposits_create(NULL,&(NtDepositsOptions){.capacity=4,.tile_capacity=2},&d));
    const NtDepositRules rules = {.max_individual=1,.max_tiles=1,.overflow=NT_DEPOSIT_MERGE_TO_TILE,.retention_us=1000,.fade_us=400};
    OK(nt_deposits_set_rules(d,1,&rules));
    NtDeposit leaf = {.id=1,.surface=1,.group=7,.key={0},.kind=9,.normal={0,1,0}};
    NtDepositOutcome out;
    size_t slot = 99;
    OK(nt_deposits_add(d,&leaf,&triangle,10,&out,&slot));
    CHECK(out == NT_DEPOSIT_STORED && slot == 0);
    leaf.id = 2;
    OK(nt_deposits_add(d,&leaf,&triangle,20,&out,&slot));
    CHECK(out == NT_DEPOSIT_TILED && slot == 0);
    OK(nt_deposits_add(d,&leaf,&triangle,30,&out,&slot));
    CHECK(out == NT_DEPOSIT_MERGED && slot == 0);
    leaf.kind = 3;                     /* Another kind needs another tile, over the cap. */
    OK(nt_deposits_add(d,&leaf,&triangle,40,&out,&slot));
    CHECK(out == NT_DEPOSIT_REJECTED);
    leaf.kind = 9;
    leaf.normal = (NtVec3){0,0,1};     /* A normal that disagrees needs another tile too. */
    OK(nt_deposits_add(d,&leaf,&triangle,40,&out,&slot));
    CHECK(out == NT_DEPOSIT_REJECTED);
    leaf.normal = (NtVec3){0,1,0};
    leaf.key[0] = 5;                   /* So does another key. */
    OK(nt_deposits_add(d,&leaf,&triangle,40,&out,&slot));
    CHECK(out == NT_DEPOSIT_REJECTED);
    bool used;
    NtDepositTile tile;
    OK(nt_deposits_tile(d,0,&used,&tile));
    CHECK(used && tile.count == 2 && tile.mass == 2 && tile.at_us == 30 && tile.opened_us == 20 && tile.group == 7);
    CHECK(tile.shape.vertex_count == 3 && tile.shape.color.blue == 3 && tile.first.id == 2 && tile.first.at_us == 20);
    size_t held, tiles;
    OK(nt_deposits_count(d,1,&held,&tiles));
    CHECK(held == 1 && tiles == 1);
    double fade;
    OK(nt_deposits_fade(&rules,10,710,&fade));
    CHECK(fabs(fade-.75) < 1e-15);
    OK(nt_deposits_fade(&rules,10,1010,&fade));
    CHECK(fade == 0);
    OK(nt_deposits_fade(&(NtDepositRules){.retention_us=1000},10,1009,&fade));
    CHECK(fade == 1);
    /* Retention runs from each entry's own clock. */
    OK(nt_deposits_advance(d,1010));
    NtDeposit kept;
    OK(nt_deposits_get(d,0,&used,&kept));
    CHECK(!used);
    OK(nt_deposits_tile(d,0,&used,&tile));
    CHECK(used);
    OK(nt_deposits_advance(d,1030));
    OK(nt_deposits_tile(d,0,&used,&tile));
    CHECK(!used);
    /* Zero rules keep nothing. */
    leaf.surface = 2;
    OK(nt_deposits_add(d,&leaf,&triangle,40,&out,&slot));
    CHECK(out == NT_DEPOSIT_REJECTED);
    /* Refusals. */
    CHECK(nt_deposits_set_rules(d,NT_DEPOSIT_SURFACES,&rules) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_deposits_set_rules(d,1,&(NtDepositRules){.overflow=(NtDepositOverflow)7}) == NT_RESULT_INVALID_ARGUMENT);
    leaf.position.x = NAN;
    CHECK(nt_deposits_add(d,&leaf,&triangle,40,&out,&slot) == NT_RESULT_INVALID_ARGUMENT);
    leaf.position.x = 0;
    CHECK(nt_deposits_add(d,&leaf,&(NtDepositShape){.vertex_count=2},40,&out,&slot) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_deposits_get(d,4,&used,&kept) == NT_RESULT_OUT_OF_RANGE);
    CHECK(nt_deposits_create(NULL,&(NtDepositsOptions){.capacity=NT_DEPOSIT_MAX+1},&(NtDeposits *){NULL}) ==
          NT_RESULT_OUT_OF_RANGE);
    nt_deposits_destroy(d);
}

/* The lowest free slot is reused, so slots (and the owners drawn from them)
 * follow removals; caps count per surface. */
static void slots(void)
{
    NtDeposits *d = NULL;
    OK(nt_deposits_create(NULL,&(NtDepositsOptions){.capacity=4,.tile_capacity=2},&d));
    OK(nt_deposits_set_rules(d,0,&(NtDepositRules){.max_individual=3}));
    OK(nt_deposits_set_rules(d,1,&(NtDepositRules){.max_individual=1}));
    NtDepositOutcome out;
    size_t slot;
    for (uint64_t i = 0; i < 3; ++i) {
        OK(nt_deposits_add(d,&(NtDeposit){.id=i,.surface=0},NULL,0,&out,&slot));
        CHECK(out == NT_DEPOSIT_STORED && slot == i);
    }
    OK(nt_deposits_add(d,&(NtDeposit){.id=9,.surface=1},NULL,0,&out,&slot));
    CHECK(out == NT_DEPOSIT_STORED && slot == 3);
    OK(nt_deposits_remove(d,1));
    CHECK(nt_deposits_remove(d,1) == NT_RESULT_OUT_OF_RANGE);
    OK(nt_deposits_add(d,&(NtDeposit){.id=10,.surface=1},NULL,0,&out,&slot));
    CHECK(out == NT_DEPOSIT_REJECTED);          /* Surface 1 is at its cap. */
    OK(nt_deposits_add(d,&(NtDeposit){.id=11,.surface=0},NULL,0,&out,&slot));
    CHECK(out == NT_DEPOSIT_STORED && slot == 1);
    nt_deposits_destroy(d);
}

typedef struct Expired { int deposits, tiles; size_t last; NtResult fail; } Expired;

static NtResult expired(void *user, size_t slot, const NtDeposit *deposit, const NtDepositTile *tile)
{
    Expired *e = user;
    CHECK(!deposit != !tile);
    e->deposits += deposit != NULL;
    e->tiles += tile != NULL;
    e->last = slot;
    return e->fail;
}

/* Piles of cells: every contact merges by cell (no individual deposits),
 * the tile's color is the mass-weighted mean, a hold is the retention, and
 * the expiry hook sees each pile before it goes. */
static void piles(void)
{
    Expired e = {0};
    NtDeposits *d = NULL;
    OK(nt_deposits_create(NULL,&(NtDepositsOptions){.capacity=2,.tile_capacity=2,.expired=expired,.user=&e},&d));
    OK(nt_deposits_set_rules(d,0,&(NtDepositRules){.max_tiles=2,.overflow=NT_DEPOSIT_MERGE_TO_TILE,.retention_us=100,
                                                   .normal_agreement=-2,.tile_color=NT_DEPOSIT_TILE_MASS_MEAN}));
    NtDepositOutcome out;
    size_t slot;
    OK(nt_deposits_add(d,&(NtDeposit){.key={18,3},.mass=1,.color={10,0,100,255}},NULL,50,&out,&slot));
    CHECK(out == NT_DEPOSIT_TILED && slot == 0);
    OK(nt_deposits_add(d,&(NtDeposit){.key={18,3},.mass=3,.color={20,255,0,255},.normal={0,0,1}},NULL,60,&out,&slot));
    CHECK(out == NT_DEPOSIT_MERGED && slot == 0);
    bool used;
    NtDepositTile tile;
    OK(nt_deposits_tile(d,0,&used,&tile));
    /* (10 + 60) / 4 = 17.5 -> 18, 765 / 4 = 191.25 -> 191, 100 / 4 = 25. */
    CHECK(used && tile.mass == 4 && tile.count == 2 && tile.shape.color.red == 18 && tile.shape.color.green == 191 &&
          tile.shape.color.blue == 25 && tile.shape.color.alpha == 255);
    OK(nt_deposits_take(d,0,1));
    OK(nt_deposits_tile(d,0,&used,&tile));
    CHECK(used && tile.mass == 2 && tile.count == 1 && tile.released == 1);
    CHECK(nt_deposits_take(d,0,2) == NT_RESULT_OUT_OF_RANGE);
    OK(nt_deposits_advance(d,159));
    CHECK(e.tiles == 0);
    e.fail = NT_RESULT_CALLBACK_FAILED;
    CHECK(nt_deposits_advance(d,160) == NT_RESULT_CALLBACK_FAILED);
    OK(nt_deposits_tile(d,0,&used,&tile));
    CHECK(used && e.tiles == 1);
    e.fail = NT_RESULT_OK;
    OK(nt_deposits_advance(d,160));
    OK(nt_deposits_tile(d,0,&used,&tile));
    CHECK(!used && e.tiles == 2 && e.last == 0 && e.deposits == 0);
    OK(nt_deposits_add(d,&(NtDeposit){.key={1}},NULL,200,&out,&slot));
    OK(nt_deposits_take(d,0,1));
    OK(nt_deposits_tile(d,0,&used,&tile));
    CHECK(!used);
    nt_deposits_destroy(d);
}

static void captures(void)
{
    NtDeposits *a = NULL, *b = NULL, *c = NULL;
    OK(nt_deposits_create(NULL,&(NtDepositsOptions){.capacity=4,.tile_capacity=2},&a));
    OK(nt_deposits_create(NULL,&(NtDepositsOptions){.capacity=4,.tile_capacity=2},&b));
    OK(nt_deposits_create(NULL,NULL,&c));
    const NtDepositRules rules = {.max_individual=1,.max_tiles=2,.overflow=NT_DEPOSIT_MERGE_TO_TILE,
                                  .tile_color=NT_DEPOSIT_TILE_MASS_MEAN};
    OK(nt_deposits_set_rules(a,3,&rules));
    NtDepositOutcome out;
    OK(nt_deposits_add(a,&(NtDeposit){.id=1,.surface=3,.size=.5,.color={9,9,9,9}},NULL,5,&out,NULL));
    OK(nt_deposits_add(a,&(NtDeposit){.id=2,.surface=3,.normal={0,1,0},.color={100,0,0,255}},&triangle,6,&out,NULL));
    CHECK(nt_deposits_copy(a,c) == NT_RESULT_INVALID_ARGUMENT);
    OK(nt_deposits_copy(a,b));
    NtDepositRules got;
    OK(nt_deposits_rules(b,3,&got));
    CHECK(!memcmp(&got,&rules,sizeof(got)));
    /* A tile restored slot by slot keeps averaging from its color and mass. */
    bool used;
    NtDeposit deposit;
    NtDepositTile tile;
    OK(nt_deposits_get(a,0,&used,&deposit));
    OK(nt_deposits_tile(a,0,&used,&tile));
    OK(nt_deposits_set_rules(c,3,&rules));
    OK(nt_deposits_put(c,0,true,&deposit));
    OK(nt_deposits_put_tile(c,1,true,&tile));
    for (NtDeposits *s = b; s; s = s == b ? c : NULL) {
        size_t slot;
        OK(nt_deposits_add(s,&(NtDeposit){.id=3,.surface=3,.normal={0,1,0},.color={0,0,0,255}},NULL,7,&out,&slot));
        CHECK(out == NT_DEPOSIT_MERGED && slot == (s == b ? 0u : 1u));
        OK(nt_deposits_tile(s,slot,&used,&tile));
        CHECK(tile.count == 2 && tile.shape.color.red == 50 && tile.at_us == 7);
        OK(nt_deposits_get(s,0,&used,&deposit));
        CHECK(used && deposit.id == 1 && deposit.size == .5 && deposit.at_us == 5);
    }
    OK(nt_deposits_put(c,0,false,NULL));
    OK(nt_deposits_get(c,0,&used,&deposit));
    CHECK(!used);
    CHECK(nt_deposits_put_tile(c,1,true,&(NtDepositTile){.count=0}) == NT_RESULT_INVALID_ARGUMENT);
    nt_deposits_destroy(a);
    nt_deposits_destroy(b);
    nt_deposits_destroy(c);
}

int main(void)
{
    caps();
    slots();
    piles();
    captures();
    puts("deposits consumer ok");
    return 0;
}
