#ifndef NOCTURNE_NOTIFICATION_H
#define NOCTURNE_NOTIFICATION_H

#include <nocturne/controls.h>
#include <nocturne/event_rules.h>
#include <nocturne/paint_mix.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { NT_NOTIFICATION_MAX_ACTIONS = 8, NT_NOTIFICATION_MAX_MESSAGE_ROWS = 8 };
typedef struct NtNotificationAction { uint64_t id; NtByteView label; bool disabled; } NtNotificationAction;
typedef struct NtNotificationOptions {
    uint64_t id;
    NtByteView title, message, dismiss_label;
    const NtNotificationAction *actions;
    size_t action_count;
    NtTimeUs expires_at;             /* Absolute tree time. Zero is persistent. */
    uint32_t columns, message_rows;
    NtControlStyle style;
    bool dismissible, dismiss_on_action;
} NtNotificationOptions;

typedef enum NtNotificationStatus {
    NT_NOTIFICATION_ACTIVE, NT_NOTIFICATION_EXPIRED, NT_NOTIFICATION_DISMISSED
} NtNotificationStatus;
typedef struct NtNotificationState {
    uint64_t id, selected_action;
    NtTimeUs expires_at;
    NtNotificationStatus status;
} NtNotificationState;
typedef enum NtNotificationEventKind {
    NT_NOTIFICATION_PERFORMED = 1, NT_NOTIFICATION_DISMISSED_EVENT
} NtNotificationEventKind;
typedef struct NtNotificationEvent {
    NtNotificationEventKind kind;
    uint64_t notification, action;
} NtNotificationEvent;
enum { NT_INTENT_NOTIFICATION = 0x4e4e0001 };

NtNotificationOptions nt_notification_options_default(void);
/* Copied UTF-8 title, message and action labels, with application-supplied
 * nonzero IDs. A persistent status is a card with no actions and no expiry.
 * User actions emit typed intents. Expiry and explicit dismissal are silent. */
NtResult nt_notification_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                                 const NtNotificationOptions *options, NtNodeId *out);
NtResult nt_notification_set(NtTree *tree, NtNodeId node, const NtNotificationOptions *options);
NtResult nt_notification_get(const NtTree *tree, NtNodeId node, NtNotificationState *out);
NtResult nt_notification_dismiss(NtTree *tree, NtNodeId node);
NtResult nt_notification_event_decode(NtEventIntentView intent, NtNotificationEvent *out);

/* ---- Status areas ----------------------------------------------------
 * A status area is a translucent region that shows posted messages, each
 * with its own motion and lifetime: still, scrolling as a marquee, fading
 * in and out, or popping. Everything is mixed over what lies beneath
 * (<nocturne/paint_mix.h>), so areas nest and stack over any scene.
 *
 * Messages flow top to bottom (ordered), one at a time in priority order
 * with a gap between them (queue), or at their own cell (direct). In a
 * queue the dwell starts when a message is shown, not while it waits. */

typedef enum NtStatusMode {
    NT_STATUS_STATIC, NT_STATUS_HORIZONTAL, NT_STATUS_VERTICAL, NT_STATUS_FADE, NT_STATUS_POP,
    NT_STATUS_HORIZONTAL_FADE, NT_STATUS_VERTICAL_FADE
} NtStatusMode;
typedef enum NtStatusLayout { NT_STATUS_ORDERED, NT_STATUS_QUEUE, NT_STATUS_DIRECT } NtStatusLayout;
typedef enum NtStatusCoalesce {
    NT_STATUS_COALESCE_NONE,
    NT_STATUS_COALESCE_COUNT,          /* An identical message under the key counts an occurrence. */
    NT_STATUS_COALESCE_REPLACE_QUEUED  /* A message under the key replaces the queued one. */
} NtStatusCoalesce;

/* One action button. Its tints multiply the message's coverage. */
typedef struct NtStatusActionStyle { NtTint fill, border, label; } NtStatusActionStyle;
/* Per-glyph override of a message's ink, for patterned or indexed color.
 * Cluster is the message cluster index; cell is node-local. */
typedef NtResult (*NtStatusInk)(void *user, uint64_t message, size_t cluster, NtCellPoint cell, NtTimeUs now,
                                NtTint *ink);

/* A zero record draws text in the stock foreground with no fill or frame.
 * Speeds are cells per second; a scroll wraps after the text and the area
 * plus four cells (horizontal) or one row (vertical), and a message no
 * wider than the area does not scroll horizontally. Fades ease in and, for
 * a timed message, out over fade_us with a smoothstep. Reduced motion shows
 * every message still and unfaded. */
typedef struct NtStatusAreaOptions {
    NtTint fill;
    NtMixOptions fill_mix;
    bool framed;
    NtBorderGlyphs border;
    NtTint border_ink;
    uint32_t padding, margin;          /* Padding is inside the frame; margin separates messages. */
    NtStatusLayout layout;
    double speed_x, speed_y;
    NtTimeUs fade_us, gap_us;
    bool hide_empty;
    NtTint text;
    NtStatusInk ink;
    void *ink_user;
    NtBorderGlyphs action_border;
    NtStatusActionStyle action, action_used;
} NtStatusAreaOptions;

enum { NT_STATUS_MAX_ACTIONS = 4 };
typedef struct NtStatusAction {
    uint64_t id;
    NtByteView label;
    double value;                      /* Reported with the activation. */
    bool dismiss;
} NtStatusAction;
/* A message. A zero id takes the next free identity. Text and labels are
 * copied. A zero duration never expires. A derived dwell (dwell_per_cluster_us
 * nonzero) is that times the cluster count, clamped to its bounds. The
 * message is ready at ready_us (absolute tree time; zero: when posted). */
typedef struct NtStatusMessage {
    uint64_t id;
    NtByteView text, key;
    NtStatusMode mode;
    uint32_t priority;                 /* 0..100; picks the next queued message. */
    NtTimeUs ready_us, duration_us;
    NtTimeUs dwell_per_cluster_us, min_duration_us, max_duration_us;
    NtCellPoint position;              /* Direct layout. */
    NtStatusCoalesce coalesce;
    bool important;
    const NtStatusAction *actions;
    size_t action_count;
} NtStatusMessage;

typedef enum NtStatusState {
    NT_STATUS_QUEUED, NT_STATUS_SHOWN, NT_STATUS_EXPIRED, NT_STATUS_DISMISSED
} NtStatusState;
typedef struct NtStatusRecord {
    uint64_t id;
    NtStatusState state;
    NtTimeUs shown_at, duration_us;
    uint32_t occurrences, replacements;
    bool important, acknowledged;
} NtStatusRecord;

NtResult nt_status_area_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                              const NtStatusAreaOptions *options, NtNodeId *out);
NtResult nt_status_area_set(NtTree *tree, NtNodeId node, const NtStatusAreaOptions *options);
/* Post at the latest tree time. The assigned identity is written to id. An
 * unacknowledged important message cannot be replaced. */
NtResult nt_status_post(NtTree *tree, NtNodeId node, const NtStatusMessage *message, uint64_t *id);
NtResult nt_status_record(const NtTree *tree, NtNodeId node, uint64_t id, NtStatusRecord *out);
/* Acknowledge an important message, or dismiss any message. A dismissal in
 * a queue frees the area after the gap. */
NtResult nt_status_acknowledge(NtTree *tree, NtNodeId node, uint64_t id);
NtResult nt_status_dismiss(NtTree *tree, NtNodeId node, uint64_t id);

/* A pressed action emits an NT_INTENT_STATUS intent once per action. */
enum { NT_INTENT_STATUS = 0x4e530001 };
typedef struct NtStatusEvent { uint64_t message, action; double value; } NtStatusEvent;
NtResult nt_status_event_decode(NtEventIntentView intent, NtStatusEvent *out);

#ifdef __cplusplus
}
#endif
#endif
