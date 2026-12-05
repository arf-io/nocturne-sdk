#ifndef NOCTURNE_WEB_HOST_H
#define NOCTURNE_WEB_HOST_H

#include <nocturne/component.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Serve a tree's frames to browsers on a loopback address over HTTP and
 * WebSocket, and take keyboard, text, paste, pointer and wheel input back.
 * Available from Nocturne::web_host on POSIX platforms. See
 * docs/areas/web-host.md and the "Web host" section of docs/CONTRACTS.md. */

typedef struct NtWebHost NtWebHost;

/* DRIVE: the web host ticks and publishes the tree and sizes it from the
 * first browser (or from options.size). MIRROR: another host (a POSIX
 * terminal host) ticks and publishes; the web host only shows the frame
 * and delivers input. Zero is DRIVE; a caller that also runs a terminal
 * host must choose MIRROR. */
typedef enum NtWebHostMode { NT_WEB_HOST_DRIVE, NT_WEB_HOST_MIRROR } NtWebHostMode;

/* TOKEN (zero): a browser needs the address nt_web_host_url returns. OPEN:
 * any local user or process on this machine can watch the screen and type
 * into the application; do not use it on a multi-user machine. */
typedef enum NtWebHostAccess { NT_WEB_ACCESS_TOKEN, NT_WEB_ACCESS_OPEN } NtWebHostAccess;

typedef NtResult (*NtWebReservedKey)(void *context, const NtEvent *key, NtByteView key_text);
typedef NtResult (*NtWebAfterInput)(void *context, const NtDispatchResult *dispatch);

typedef struct NtWebHostOptions {
    const char *bind_address;   /* NULL: "127.0.0.1"; an IPv4 127.0.0.0/8 or IPv6 "::1" literal */
    uint16_t port;              /* 0: a free port; 80 is refused */
    const char *title;          /* the page title; NULL: empty */
    NtWebHostMode mode;
    NtWebHostAccess access;
    bool view_only;             /* discard every browser's input except the lead's resize */
    /* DRIVE sizing. A zero size follows the first browser's window; zero
     * min_size and max_size are 20x6 and 400x120. At most 1024x512, and a
     * frame never exceeds 50,000 cells on the wire. */
    NtCellSize size, min_size, max_size;
    NtRgba matte;               /* RGB beneath transparent frame colours */
    NtMotionPolicy motion;      /* DRIVE ticks with this policy */
    uint32_t max_clients;       /* zero: 8; at most 16 browsers at once */
    /* Optional, as the POSIX host's: called for a reserved chord, and after
     * each delivered browser event. A failure drops that event only. */
    NtWebReservedKey reserved_key;
    void *reserved_context;
    NtWebAfterInput after_input;
    void *input_context;
} NtWebHostOptions;

typedef struct NtWebStep {
    NtCellSize size;            /* the size browsers are shown */
    size_t input_events;        /* browser events delivered to the tree */
    size_t dropped_events;      /* browser events refused or failed */
    size_t clients;             /* connected browsers after the step */
    size_t dropped_clients;     /* browsers dropped for not reading or for queue limits */
    size_t admissions;          /* browsers admitted with an address from nt_web_host_url */
    bool resized, broadcast;
    uint64_t bytes_sent;
} NtWebStep;

/* One listener plus all pending HTTP connections and connected browsers. */
#define NT_WEB_HOST_PENDING_LIMIT 64
#define NT_WEB_HOST_CLIENT_LIMIT 16
#define NT_WEB_HOST_MAX_POLL_FDS (1 + NT_WEB_HOST_PENDING_LIMIT + NT_WEB_HOST_CLIENT_LIMIT)

typedef struct NtWebPollFd { int fd; bool want_read, want_write; } NtWebPollFd;

/* Validate and copy the options, draw the key material and listen. The
 * caller lends the tree until close and serializes every call on it. */
NtResult nt_web_host_open(NtTree *tree, NtTimeUs now, const NtAllocator *allocator,
                          const NtWebHostOptions *options, NtWebHost **out);
uint16_t nt_web_host_port(const NtWebHost *host);

/* Under TOKEN, each call makes a new single-use address
 * "http://127.0.0.1:PORT/#t=..." and returns it; the string is valid until
 * the next call, close or destroy. The first browser that connects with it
 * spends it; that browser's tab can reload and reconnect without it. Show
 * it to the user on the terminal or inside the application, never in a log.
 * At most four unspent addresses are kept; a fifth retires the oldest. An
 * unspent address expires 10 minutes after it was made, by the times
 * passed to step.
 * Under OPEN the address has no secret. NULL on a closed host. */
const char *nt_web_host_url(NtWebHost *host);

/* Accept, read, deliver input and send frames using nondecreasing caller
 * time. Never waits for a browser. DRIVE also ticks and publishes. A
 * browser's misbehaviour drops that browser or that event; step fails
 * only for the host's own failures (allocation while encoding, or a DRIVE
 * tick or publish failure), and the host stays open. */
NtResult nt_web_host_step(NtWebHost *host, NtTimeUs now, const NtDispatchPolicy *policy, NtWebStep *out);

/* Descriptors to wait on: fills at most capacity records, returns the total. */
size_t nt_web_host_poll_fds(const NtWebHost *host, NtWebPollFd *fds, size_t capacity);
/* The time by which step should run next; false when nothing is due. */
bool nt_web_host_deadline(const NtWebHost *host, NtTimeUs *out);

/* Cancel each browser's held pointer, send each browser a 1001 close (not
 * one that is mid-message or still waiting for its 101: those are simply
 * disconnected), and stop listening. In DRIVE also dispatch a host cancel. Close
 * is idempotent. Destroy also closes and releases storage. */
NtResult nt_web_host_close(NtWebHost *host);
void nt_web_host_destroy(NtWebHost *host);

#ifdef __cplusplus
}
#endif
#endif
