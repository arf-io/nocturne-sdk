/* Weather catalog: the 28 named weather identities and the 4 named surface
 * fields of the original Nocturne engine, drawn with SDK emitters, cell
 * layers and deterministic numerics. Each identity is data and formulas.
 *
 *   weather_catalog --list
 *   weather_catalog <identity> [--time SECONDS] [--size COLSxROWS] [--seed N]
 *                   [--lifetime MIN,MAX] [--dump CELLS.tsv] [--particles STATES.tsv]
 *                   [--wheel table|sdk] [--reemit MS:TILE:COUNT:VX,VY,VZ]
 *
 * The scene is the catalogue study: a 100 x 40 screen, the camera at
 * (24, 16, 36) looking yaw -33, pitch -12 with a 67 degree field of view,
 * and the emitter where the study authors it. A backdrop (x y scalar fg bg
 * per line) supplies the cells under the weather; otherwise the study's
 * solid background is used. */
#include "scene.h"

#include <nocturne/present.h>
#include <nocturne/component.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ANCHOR {-0.2430007859470365, 8.97469229831892, -1.3309475280092349}
#define BURST {-6, 17, 0}

static const Identity identities[] = {
    {"weather/hearth-spray", kinetic_paint, 0, BURST, {0,0,0}, NULL, NULL},
    {"weather/branchlight", kinetic_paint, 1, BURST, {0,0,0}, NULL, NULL},
    {"weather/chrysanthemum", kinetic_paint, 2, BURST, {0,0,0}, NULL, NULL},
    {"weather/wire-rain", kinetic_paint, 3, BURST, {0,0,0}, NULL, NULL},
    {"weather/pearl-flurry", kinetic_paint, 4, BURST, {0,0,0}, NULL, NULL},
    {"weather/fractured-sun", atelier_paint, 0, BURST, {0,0,0}, NULL, NULL},
    {"weather/livewire", atelier_paint, 1, BURST, {0,0,0}, NULL, NULL},
    {"weather/copper-cinders", atelier_paint, 2, BURST, {0,0,0}, NULL, NULL},
    {"weather/slantfall", atelier_paint, 3, BURST, {0,0,0}, NULL, NULL},
    {"weather/crystalline-drift", atelier_paint, 4, BURST, {0,0,0}, NULL, NULL},
    {"weather/rain-threads", observatory_paint, 0, ANCHOR, {0,0,0}, NULL, NULL},
    {"weather/snow-dust", observatory_paint, 1, ANCHOR, {0,0,0}, NULL, NULL},
    {"weather/lantern-motes", observatory_paint, 2, ANCHOR, {0,0,0}, NULL, NULL},
    {"weather/pinfire", observatory_paint, 3, ANCHOR, {0,0,0}, NULL, NULL},
    {"weather/corona-flare", corona_paint, 0, ANCHOR, {0,0,0}, NULL, NULL},
    {"weather/pearl-bloom", studio_paint, 0, ANCHOR, {0,0,0}, NULL, NULL},
    {"weather/starburst", world_paint, 0, ANCHOR, {0,0,0}, NULL, NULL},
    {"weather/forked-voltage", world_paint, 1, ANCHOR, {0,0,0}, NULL, NULL},
    {"weather/solar-cinders", world_paint, 2, ANCHOR, {0,0,0}, NULL, NULL},
    {"weather/leaf-ribbon", world_paint, 3, ANCHOR, {0,0,0}, NULL, NULL},
    {"weather/storm-volume", world_paint, 4, ANCHOR, {0,0,0}, NULL, NULL},
    {"weather/snowfall-volume", world_paint, 5, ANCHOR, {0,0,0}, NULL, NULL},
    {"weather/ejecta-shell", world_paint, 6, ANCHOR, {0,0,0}, NULL, NULL},
    {"weather/pressure-shell", world_paint, 7, ANCHOR, {-12,33,0}, NULL, NULL},
    {"weather/thermal-cinders", thermal_paint, 0, ANCHOR, {0,0,0}, NULL, NULL},
    {"weather/autumn-drift", thermal_paint, 1, ANCHOR, {0,0,0}, NULL, NULL},
    {"surface-field/silk-tide", field_paint, 0, ANCHOR, {0,0,0}, NULL, NULL},
    {"surface-field/satin-rings", field_paint, 1, ANCHOR, {0,0,0}, NULL, NULL},
    {"surface-field/opal-fronts", field_paint, 2, ANCHOR, {0,0,0}, NULL, NULL},
    {"surface-field/interference-tide", field_paint, 3, ANCHOR, {0,0,0}, NULL, NULL},
    {"weather/silver-squall", NULL, 1, BURST, {0,0,0}, volume_samples, NULL},
    {"weather/snowglobe", NULL, 2, BURST, {0,0,0}, volume_samples, NULL},
    {"electrical/fork", NULL, 0, ANCHOR, {0,0,0}, electrical_samples, NULL},
    {"electrical/ladder", NULL, 1, ANCHOR, {0,0,0}, electrical_samples, NULL},
    {"electrical/pair", NULL, 2, ANCHOR, {0,0,0}, electrical_samples, NULL},
    {"electrical/straight", NULL, 3, ANCHOR, {0,0,0}, electrical_samples, NULL},
    {"electrical/seeded", NULL, 4, ANCHOR, {0,0,0}, electrical_samples, NULL},
    {"atlas/floor", NULL, 0, ANCHOR, {0,0,0}, atlas_floor_samples, atlas_floor_setup},
    {"atlas/field", NULL, 0, ANCHOR, {0,0,0}, atlas_field_samples, atlas_field_setup},
    {"atlas/emitter", NULL, 0, BURST, {0,0,0}, atlas_emitter_samples, atlas_emitter_setup},
};

static const Identity *find(const char *name)
{
    for (size_t i = 0; i < sizeof(identities)/sizeof(*identities); ++i)
        if (!strcmp(identities[i].name,name)) return &identities[i];
    return NULL;
}

static uint32_t decode(NtByteView g)
{
    const unsigned char *b = (const unsigned char *)g.data;
    if (!g.count) return 32;
    if (g.count == 1) return b[0];
    if (g.count == 2) return ((b[0] & 31u) << 6) | (b[1] & 63u);
    if (g.count == 3) return ((b[0] & 15u) << 12) | ((b[1] & 63u) << 6) | (b[2] & 63u);
    return ((b[0] & 7u) << 18) | ((b[1] & 63u) << 12) | ((b[2] & 63u) << 6) | (b[3] & 63u);
}

static uint32_t packed(NtRgba c) { return ((uint32_t)c.red << 16) | ((uint32_t)c.green << 8) | c.blue; }

static int dump(const NtFrame *frame, const char *path)
{
    FILE *out = fopen(path,"w");
    if (!out) return 0;
    const NtCellSize size = nt_frame_size(frame);
    int ok = 1;
    for (uint32_t y = 0; ok && y < size.rows; ++y)
        for (uint32_t x = 0; ok && x < size.columns; ++x) {
            NtCellView cell;
            ok = nt_frame_cell(frame,(NtCellPoint){(int32_t)x,(int32_t)y},&cell) == NT_RESULT_OK;
            if (ok) fprintf(out,"%u\t%u\t%u\t%u\t%u\n",x,y,decode(cell.glyph),packed(cell.style.foreground),
                            packed(cell.style.background));
        }
    return fclose(out) == 0 && ok;
}

static NtResult file_write(void *stream, NtByteView bytes)
{
    return fwrite(bytes.data,1,bytes.count,stream) == bytes.count ? NT_RESULT_OK : NT_RESULT_TRANSPORT_FAILED;
}

static int usage(void)
{
    fputs("usage: weather_catalog <identity> [--time SECONDS] [--size COLSxROWS] [--seed N]\n"
          "                       [--lifetime MIN,MAX] [--dump CELLS.tsv] [--particles STATES.tsv]\n"
          "                       [--reemit MS:TILE:COUNT:VX,VY,VZ]\n"
          "       weather_catalog --list\n",stderr);
    return 2;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1],"--list")) {
        for (size_t i = 0; i < sizeof(identities)/sizeof(*identities); ++i) puts(identities[i].name);
        return 0;
    }
    if (argc < 2) return usage();
    const Identity *identity = find(argv[1]);
    if (identity && argc == 3 && !strcmp(argv[2],"--commands") && identity->samples == electrical_samples) {
        electrical_commands(identity->profile,stdout);
        return 0;
    }
    if (!identity) {
        fprintf(stderr,"weather_catalog: unknown identity %s (see --list)\n",argv[1]);
        return 2;
    }
    Scene scene = {.size={100,40},.camera={{24,16,36},-33,-12,0,67,.15,500,false,0},.scene_seed=2030,
                   .background=0x111018,.stars=150};
    const char *dump_path = NULL;
    double seconds = 1.2;
    for (int i = 2; i < argc; i += 2) {
        const char *next = i+1 < argc ? argv[i+1] : NULL;
        if (!next) return usage();
        if (!strcmp(argv[i],"--time")) seconds = atof(next);
        else if (!strcmp(argv[i],"--size")) {
            unsigned c, r;
            if (sscanf(next,"%ux%u",&c,&r) != 2 || c < 8 || r < 8 || c > 4000 || r > 4000) return usage();
            scene.size = (NtCellSize){c,r};
        } else if (!strcmp(argv[i],"--seed")) {
            scene.seed = (uint32_t)strtoul(next,NULL,10);
            scene.seeded = true;
        } else if (!strcmp(argv[i],"--lifetime")) {
            if (sscanf(next,"%lf,%lf",&scene.life_min_ms,&scene.life_max_ms) != 2 ||
                !(scene.life_min_ms >= 1 && scene.life_max_ms >= scene.life_min_ms)) return usage();
        }
        else if (!strcmp(argv[i],"--dump")) dump_path = next;
        else if (!strcmp(argv[i],"--particles")) scene.particles = next;
        else if (!strcmp(argv[i],"--reemit")) {
            double ms;
            if (sscanf(next,"%lf:%u:%u:%lf,%lf,%lf",&ms,&scene.reemit_tile,&scene.reemit_count,
                       &scene.reemit_velocity[0],&scene.reemit_velocity[1],&scene.reemit_velocity[2]) != 6 ||
                !(ms > 0 && ms < 86400000) || !scene.reemit_count) return usage();
            scene.reemit_us = (NtTimeUs)(ms*1000+.5);
        }
        else if (!strcmp(argv[i],"--wheel")) wheel_source = strcmp(next,"sdk") ? WHEEL_TABLE : WHEEL_SDK;
        else return usage();
    }
    if (!(seconds >= 0 && seconds < 86400)) return usage();
    if (identity->setup) identity->setup(&scene);
    scene.now = (NtTimeUs)(seconds*1e6+.5);
    scene.viewport_rows = (int32_t)scene.size.rows-4;
    /* The field studies author no camera: the scene keeps its default. */
    if (identity->paint == field_paint) scene.camera = (Camera){{0,10,48},0,-8,0,65,.15,500,false,0};
    memcpy(scene.emitter,identity->emitter,sizeof(scene.emitter));
    memcpy(scene.orientation,identity->orientation,sizeof(scene.orientation));

    /* Samples: the environment, then simulated weather, resolved by the
     * stock one-owner-per-cell rule into cells. */
    NtLayerRaster *raster = NULL;
    NtCellLayer *screen = NULL;
    NtResult status = nt_layer_raster_create(NULL,&(NtLayerRasterOptions){.cells=scene.size,.sampling=NT_SAMPLE_HYBRID},
                                             &raster);
    if (status == NT_RESULT_OK) status = nt_layer_raster_clear(raster,rgb(scene.background));
    scene.raster = raster;
    if (status == NT_RESULT_OK) status = environment_draw(&scene,raster);
    if (status == NT_RESULT_OK && identity->samples) status = identity->samples(&scene,identity->profile);
    if (status == NT_RESULT_OK) status = nt_cell_layer_create(NULL,scene.size,&screen);
    for (int32_t y = 0; status == NT_RESULT_OK && y < (int32_t)scene.size.rows; ++y)
        for (int32_t x = 0; status == NT_RESULT_OK && x < (int32_t)scene.size.columns; ++x) {
            NtSampledCell cell;
            status = nt_layer_raster_cell(raster,(NtCellPoint){x,y},&cell);
            const NtByteView glyph = {cell.glyph,cell.glyph_size};
            if (status == NT_RESULT_OK)
                status = nt_cell_layer_set(screen,(NtCellPoint){x,y},
                                           (NtLayerCell){.scalar=decode(glyph),.foreground=cell.style.foreground,.background=cell.style.background});
        }
    /* Cells: the source painters, then the chrome above everything. */
    if (status == NT_RESULT_OK && identity->paint) status = identity->paint(&scene,identity->profile,screen);
    NtTree *tree = NULL;
    NtEditor *editor = NULL;
    if (status == NT_RESULT_OK) status = chrome_compose(&scene,screen,&tree,&editor);
    if (status != NT_RESULT_OK) {
        fprintf(stderr,"weather_catalog: %s failed (%d)\n",identity->name,(int)status);
        return 1;
    }
    const NtFrame *frame = nt_tree_frame(tree);
    int ok;
    if (dump_path) ok = dump(frame,dump_path);
    else {
        NtAnsiPresenter presenter = {.capabilities={.color=NT_COLOR_TRUECOLOR,.interactive=false,.utf8=true,
                                                    .half_blocks=true,.braille=true,
                                                    .width={.ambiguous=NT_WIDTH_ONE,.emoji=NT_WIDTH_TWO}},
                                     .matte=rgb(0x111018),.write=file_write,.write_context=stdout};
        const NtFrameSink sink = {.context=&presenter,.present=nt_ansi_present};
        ok = nt_frame_present(&sink,frame,0) == NT_RESULT_OK;
    }
    nt_tree_destroy(tree);
    nt_editor_destroy(editor);
    nt_cell_layer_destroy(screen);
    nt_layer_raster_destroy(raster);
    return ok ? 0 : 1;
}
