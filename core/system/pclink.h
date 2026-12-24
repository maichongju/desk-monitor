/* The PC link (protocol/README.md): message parsing and building, and the device-side session that polls a
 * hal_pclink_t, does the handshake and publishes each sample to the store. Pure C, no LVGL; the transport
 * (WebSocket on the board, a mock agent in the simulator) sits behind hal_pclink_t. */
#ifndef PCLINK_H
#define PCLINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal.h"
#include "base/store.h"
#include "settings.h"
#include "settings_api.h"
#include "system/pairing.h"
#include "system/telemetry.h"
#include "system/usage.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int      PCLINK_PROTO = 1;
constexpr size_t   PCLINK_MAX_MSG = 4096;
constexpr uint32_t PCLINK_PING_AFTER_MS = 10'000;   /* silence before a ping */
constexpr uint32_t PCLINK_DEAD_AFTER_MS = 15'000;   /* silence before the link is closed */
constexpr uint32_t PCLINK_DEFAULT_INTERVAL_MS = 1'000;

typedef enum : uint8_t {
    PCLINK_MSG_UNKNOWN,   /* not an object, no "t", or a type this version does not know */
    PCLINK_MSG_HELLO,
    PCLINK_MSG_WELCOME,
    PCLINK_MSG_ERROR,
    PCLINK_MSG_SYS,
    PCLINK_MSG_PING,
    PCLINK_MSG_PONG,
    PCLINK_MSG_PAIR,
    PCLINK_MSG_PAIRED,
    PCLINK_MSG_GET,        /* agent asks for the settings (full access only) */
    PCLINK_MSG_SETTINGS,   /* the device's settings state */
    PCLINK_MSG_PATCH,      /* agent changes settings (full access only) */
    PCLINK_MSG_PATCHED,    /* the device's answer to a patch */
    PCLINK_MSG_USAGE,      /* how much of the AI limits is used */
    PCLINK_MSG_REFRESH     /* the device asks the agent to read the AI limits now */
} pclink_msg_t;

pclink_msg_t pclink_msg_type(const char *text, size_t len);

/* ---- sys ---- */

/* Reads a `sys` sample into `out`. Every value field is replaced: what the sample lacks, or has out of range,
 * becomes missing. The bookkeeping (history, received, last_update_ms) is kept. `*seq`, when given, gets the
 * sample's counter or -1. False when the message is unusable as a whole (not a `sys` object, over
 * PCLINK_MAX_MSG); `out` is then untouched. */
[[nodiscard]] bool pclink_parse_sys(const char *text, size_t len, telemetry_t *out, int64_t *seq);

/* Reads a `usage` message into `out`, replacing all of it: `linked` is set, and `answers` is 1 for a service whose
 * refresh the message answers. A window or service that is incomplete or out of range is
 * left out (protocol/README.md, "AI usage"). False when the message is unusable as a whole (not a `usage` object, no
 * usable `now`); `out` is then untouched. */
[[nodiscard]] bool pclink_parse_usage(const char *text, size_t len, usage_rec_t *out);

/* ---- handshake ---- */

typedef struct {
    int  proto;
    char agent[24];
    char pc[32];
    char token[65];
} pclink_hello_t;

typedef struct {
    int      proto;
    char     device[24];
    uint32_t interval_ms;   /* 0 = pause */
    bool     full;          /* access: true "full" (a paired agent), false "telemetry"; a welcome without it is telemetry */
} pclink_welcome_t;

/* The first message of a pairing connection, sent instead of hello (protocol/README.md, "Pairing"). */
typedef struct {
    char code[16];   /* longer text is cut, so it never matches the 6 digits */
    char pc[32];
} pclink_pair_t;

[[nodiscard]] bool pclink_parse_hello(const char *text, size_t len, pclink_hello_t *out);
[[nodiscard]] bool pclink_parse_welcome(const char *text, size_t len, pclink_welcome_t *out);
[[nodiscard]] bool pclink_parse_pair(const char *text, size_t len, pclink_pair_t *out);

/* Each builder returns the length written (and terminates the text), or 0 when `cap` is too small. */
size_t pclink_build_hello(char *buf, size_t cap, const pclink_hello_t *h);
size_t pclink_build_welcome(char *buf, size_t cap, const pclink_welcome_t *w);
size_t pclink_build_pair(char *buf, size_t cap, const pclink_pair_t *p);
size_t pclink_build_paired(char *buf, size_t cap, const char *token, const char *device);
/* The answer to a patch. `id` is the agent's number, echoed (negative: none was given). On failure `error` is a code
 * (bad_json, empty, bad_value, not_paired, unsupported) and `keys` the inside of a JSON array naming the offending
 * settings (may be nullptr). */
size_t pclink_build_patched(char *buf, size_t cap, int64_t id, bool ok, const char *error, const char *keys);
size_t pclink_build_error(char *buf, size_t cap, const char *code, const char *msg);   /* "auth", "pair", "proto", "busy" */
/* `services` has bit n set for service n (usage_id_t); with every bit the message names none, which means all. */
size_t pclink_build_refresh(char *buf, size_t cap, unsigned services);
size_t pclink_build_ping(char *buf, size_t cap);
size_t pclink_build_pong(char *buf, size_t cap);

/* ---- session ---- */

typedef bool (*pclink_verify_fn_t)(void *user, const char *token);
/* Redeems a pairing code (pairing_redeem has this shape); on success `token` holds the new token. */
typedef pairing_result_t (*pclink_pair_fn_t)(void *user, const char *code, const char *pc, char *token, size_t cap);

typedef struct {
    const hal_pclink_t *io;
    const hal_clock_t  *clock;
    store_t            *store;
    const char         *device_version;   /* sent in `welcome` and `paired` */
    /* Telemetry needs no login: a hello without a token links with telemetry access. A hello with a token must pass
     * `verify` (a wrong one is refused with `auth`) and then has full access. With no `verify`, no token is
     * ever checked, so nobody has full access. */
    pclink_verify_fn_t  verify;
    void               *verify_user;
    pclink_pair_fn_t    pair;             /* nullptr: pairing is not available, a `pair` message is refused */
    void               *pair_user;
    /* What a full-access agent reads and changes (core/settings_api.h). nullptr: it can do neither. pclink_init
     * subscribes to it so the agent hears about changes made on the device. */
    settings_t         *settings;
} pclink_cfg_t;

typedef struct {
    pclink_cfg_t cfg;
    telemetry_t  cur;          /* the latest sample plus the history */
    uint32_t     interval_ms;
    bool         linked;       /* handshake done */
    bool         full;         /* the linked agent proved a paired token */
    bool         settings_due; /* the settings changed (or the agent just linked): send the state at the next run */
    char         tx[SETTINGS_API_STATE_MAX];   /* the settings message being built */
    bool         was_connected;
    uint32_t     session;      /* of the connection being served (hal_pclink_t.session) */
    bool         welcome_due;
    uint32_t     last_rx_ms, last_tx_ms;
    int64_t      last_seq;
    uint8_t      answers[USAGE_SERVICES];   /* refreshes answered, as in usage_rec_t */
    char         pc_name[32];
    char         rx[PCLINK_MAX_MSG + 1];   /* the message being handled */
    uint32_t     samples, bad_messages, lost_samples;   /* counters for the log */
} pclink_t;

void pclink_init(pclink_t *l, const pclink_cfg_t *cfg);

/* True while a paired agent is linked: the gate for anything beyond telemetry (reading and changing settings). */
bool pclink_full_access(const pclink_t *l);

/* Asks the linked agent to read the AI limits now: bit n of `services` for service n (usage_id_t). It needs no
 * pairing. Nothing happens without a link, and an older agent does not react. */
void pclink_request_usage(pclink_t *l, unsigned services);

/* Tells the agent how often to send (0 pauses). Sent with the next run when linked, and on every new link. */
void pclink_set_interval(pclink_t *l, uint32_t interval_ms);

/* Scheduler job: handles every waiting message, then the silence timers. Always returns true, since a PC that
 * is not there is normal, not a failure to back off from. Call about 4 times a second. */
bool pclink_run(void *self);

#ifdef __cplusplus
}
#endif
#endif
