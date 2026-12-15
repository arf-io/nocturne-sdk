#ifndef CATALOG_VOCABULARY_H
#define CATALOG_VOCABULARY_H

/* The catalog command vocabulary on an NtScene.
 *
 * catalog_register puts every op of the catalog vocabulary on a scene, with
 * its field table (op_tables.inc). An op some family glue implements (catalog_implement)
 * translates the catalog command into the scene's own element ops, driving
 * stock components and the examples' named callbacks. Every other op, and
 * every field an implementation does not list as supported, fails with an
 * error naming it.
 *
 * A catalog object (a widget with id 1, the environment) is kept as a record
 * element ("widget-1", "environment") of op "catalog.<catalog op>", whose
 * fields are the catalog fields merged over every command for it, so partial
 * updates merge into what earlier commands set, and rollback, snapshots
 * and restore cover them like any element. The shell (screen, world,
 * content and chrome layers, header and prompt) exists from the first
 * catalog command on: the catalog's default world. */
#include <nocturne/scene.h>
#include <nocturne/camera_rig.h>

#include <stdbool.h>
#include <stddef.h>

/* The latest scene time, 2^53 - 1 us: absolute times go up to it. */
#define CATALOG_LAST_US 9007199254740991.0

enum {
    CATALOG_SINGLETON = 1u << 0,   /* no id: one record named after the op */
    CATALOG_NO_RECORD = 1u << 1,   /* a command only: nothing is kept */
};

typedef struct CatalogOp {
    const char *name;        /* the catalog op */
    const char *supported;   /* space-separated field paths accepted ("x", "cursor.shape") */
    const char *drives;      /* space-separated scene ops and SDK functions it drives */
    NtSceneApply check;      /* optional: catalog validation rules beyond the table */
    NtSceneApply apply;      /* after the record is written; record ops read it with catalog_record */
    NtSceneApply realize;    /* optional: the record element's own apply; NULL mounts an empty node */
    const char *layer;       /* shell container of the record: "content", "chrome" or NULL (hidden) */
    unsigned flags;
    const char *fixed;       /* of supported: accepted only at the value the art was made for */
} CatalogOp;

NtResult catalog_register(NtScene *scene);
NtResult catalog_implement(NtScene *scene, const CatalogOp *op);
/* The family-free ops (world.c). */
NtResult catalog_register_world(NtScene *scene);
/* The family glue, each compiled in its example family (see CMakeLists). */
NtResult catalog_register_core(NtScene *scene);
NtResult catalog_register_weather(NtScene *scene);
NtResult catalog_register_sky(NtScene *scene);
typedef NtResult (*CatalogMaterialStatic)(NtSceneContext *context, int id, const char *path, uint32_t *rgb, double *alpha);
NtResult catalog_register_float(NtScene *scene, CatalogMaterialStatic material_static);
NtResult catalog_register_window(NtScene *scene, CatalogMaterialStatic material_static);
NtResult catalog_register_text(NtScene *scene);     /* glue/text.c, core family */
NtResult catalog_register_assets(NtScene *scene, CatalogMaterialStatic *material_static);
NtResult catalog_register_prompt(NtScene *scene);   /* glue/prompt.c, core family */
NtResult catalog_register_stage(NtScene *scene);    /* glue/stage.c, core family */
/* Every family the build has, then the vocabulary over them. */
NtResult catalog_register_all(NtScene *scene);

/* Coverage: every catalog op and field, whether it is accepted and what it drives. */
NtResult catalog_coverage(NtScene *scene, NtJsonWriter *out);

/* ---- helpers for implementations ---- */

/* The record element id of a catalog object: "<op>-<id>", or "<op>" for singletons. */
void catalog_record_id(const char *op, double id, char out[64]);
/* The merged catalog fields of a record, or NULL when it does not exist yet. */
const NtJson *catalog_record(NtSceneContext *context, const char *record_id);
double catalog_number(const NtJson *record, const char *name, double fallback);
bool catalog_bool(const NtJson *record, const char *name, bool fallback);
/* Copies a string member; returns false (and fallback) when absent. */
bool catalog_text(const NtJson *record, const char *name, char *out, size_t size, const char *fallback);
/* A catalog color: a 24-bit number, "#rrggbb" or "0xrrggbb". */
bool catalog_color(const NtJson *record, const char *name, uint32_t *out);
/* Fail unless every member of the JSON object at name is in allowed
 * (space-separated); the error names the first other one. */
NtResult catalog_members(NtSceneContext *context, NtSceneArg object, const char *path, const char *allowed);

/* A growing command text. */
typedef struct CatalogText { char *data; size_t length, capacity; bool failed; } CatalogText;
void catalog_put(CatalogText *t, const char *format, ...);
void catalog_put_string(CatalogText *t, const char *utf8, size_t length);
/* Run and clear the text as one command (or array) inside the transaction. */
NtResult catalog_run(NtSceneContext *context, CatalogText *t);
void catalog_text_free(CatalogText *t);

/* The shell: created on first use, then emitted again from the records of
 * resize, environment, camera and prompt state. */
NtResult catalog_shell(NtSceneContext *context);
/* Run after every shell sync (every catalog command), so what a family draws
 * from the shell's records (camera, size, environment, prompt) follows them. */
typedef struct CatalogSize { uint32_t columns, rows; } CatalogSize;
CatalogSize catalog_size(NtSceneContext *context);
/* Glue whose elements are laid out from the shell (its size) re-emits them
 * after every shell emission; a follower must not emit the shell itself. */
typedef NtResult (*CatalogShellFollower)(NtSceneContext *context);
NtResult catalog_shell_follow(CatalogShellFollower follower);

/* The world camera of a camera params object ({position, yaw, pitch, roll,
 * flight}) at a time: its pose, or its "original"-profile flight (steps,
 * cruise or orbit from origin at startUs) sampled through nt_flight_pose. */
bool catalog_camera_pose(const NtJson *params, uint32_t camera, NtTimeUs now, NtCameraPose *out);

/* ---- between families ---- */

/* The implementation an op has now (to wrap it before implementing it
 * again), or NULL. */
const CatalogOp *catalog_implementation(const char *name);
/* Run hook at the end of every shell sync, inside its transaction. A
 * family that draws the world itself (the simulation view) mounts it under
 * "shell.stage": above the shell's world layer, below its content. */
NtResult catalog_add_shell_hook(NtResult (*hook)(NtSceneContext *context));
/* Refresh the world from changed records as part of the current transaction. */
NtResult catalog_refresh_shell_hooks(NtSceneContext *context);

#endif
