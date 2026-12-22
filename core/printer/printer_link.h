/* The printer link: keeps a connection to Bambu Cloud's MQTT broker and turns what the printer reports into the STORE_PRINTER
 * record (docs/printer-design.md section 2). A scheduler job, run every PRINTER_LINK_PERIOD_MS; nothing in it sleeps, apart
 * from `open` (the connection set-up) and the account requests, which block like any HTTP request.
 *
 * Setting up needs only the token. The link asks Bambu for the account number and for the printers on the account: one is
 * taken at once, several are shown on the screen for the owner to pick (printer_link_choose).
 *
 *   OFF          no printer is set up
 *   FINDING      asking Bambu who the owner is and which printers they have
 *   CHOOSE       several printers: waiting for printer_link_choose()
 *   NO_PRINTER   the account has no printer; retried by itself and by printer_link_retry()
 *   UNREACHABLE  Bambu or the network could not be reached; retried by itself and by printer_link_retry()
 *   DOWN         not connected; the next run connects (a failed run is backed off by the scheduler)
 *   CONNECTING   CONNECT is sent, waiting for the broker's answer and the subscription
 *   ONLINE       subscribed; reports are being merged into the record
 *   REFUSED      the broker or the account service said no to the token; not retried until a different token is saved
 *
 * The owner may remove or replace the sign-in at any time (printer_creds_revision()). The next run drops the connection
 * and starts over with what is saved then; a run that was waiting for a reply meanwhile saves and sends nothing.
 *
 * The state and the printers found are published as STORE_PRINTER_LINK for the screens. The token never leaves the stack
 * buffers that build the requests and CONNECT, and is cleared after use. Pure C; the network comes in through hal_tls_t
 * (MQTT) and hal_http_t (the account service). */
#ifndef PRINTER_LINK_H
#define PRINTER_LINK_H

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#include "hal.h"
#include "base/net_status.h"
#include "base/store.h"
#include "printer/printer.h"
#include "printer/printer_creds.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr uint32_t PRINTER_LINK_PERIOD_MS = 200;
constexpr size_t   PRINTER_LINK_RX_MAX = 32 * 1024;           /* a report bigger than this is dropped, not parsed */
constexpr size_t   PRINTER_LINK_PROFILE_MAX = 8 * 1024;       /* the account service's replies */
constexpr uint32_t PRINTER_LINK_OPEN_MS = 10'000;             /* TCP and TLS set-up */
constexpr uint32_t PRINTER_LINK_CONNECT_MS = 15'000;          /* from CONNECT sent to subscribed */
constexpr uint32_t PRINTER_LINK_KEEPALIVE_S = 30;
constexpr uint32_t PRINTER_LINK_PUSHALL_MS = 45'000;          /* a full report this often keeps the record fresh and complete */
constexpr uint32_t PRINTER_LINK_SILENCE_MS = 150'000;         /* nothing heard for this long: reconnect */
constexpr uint32_t PRINTER_LINK_RETRY_MIN_MS = 30'000;        /* between tries while unreachable or without a printer, doubling */
constexpr uint32_t PRINTER_LINK_RETRY_MAX_MS = 300'000;
constexpr int      PRINTER_LINK_DEVICES_MAX = 6;
constexpr size_t   PRINTER_MODEL_MAX = 20;

typedef enum : uint8_t {
    PRINTER_LINK_OFF,
    PRINTER_LINK_FINDING,
    PRINTER_LINK_CHOOSE,
    PRINTER_LINK_NO_PRINTER,
    PRINTER_LINK_UNREACHABLE,
    PRINTER_LINK_DOWN,
    PRINTER_LINK_CONNECTING,
    PRINTER_LINK_ONLINE,
    PRINTER_LINK_REFUSED
} printer_link_state_t;

/* One printer of the account, as the screen lists it. Only printable ASCII: the device's fonts have no more. */
typedef struct {
    char serial[PRINTER_SERIAL_LEN + 1];
    char name[PRINTER_NAME_MAX];
    char model[PRINTER_MODEL_MAX];   /* "P2S", "X1 Carbon" */
    bool online;
} printer_device_t;

/* STORE_PRINTER_LINK: what the screens need to know about the link. */
typedef struct {
    printer_link_state_t state;
    uint8_t              count;                            /* printers on the account, when known */
    printer_device_t     dev[PRINTER_LINK_DEVICES_MAX];
} printer_link_rec_t;

typedef struct {
    const hal_http_t  *http;
    const hal_tls_t   *tls;
    const hal_clock_t *clock;
    hal_kv_t          *kv;
    store_t           *store;
} printer_link_cfg_t;

typedef struct {
    printer_link_cfg_t   cfg;
    printer_link_state_t state;
    printer_link_rec_t   pub;                  /* what STORE_PRINTER_LINK holds */
    printer_rec_t        rec;                  /* what the reports add up to; published after each one */
    char                 report_topic[40], request_topic[40];
    bool                 subscribed;
    uint32_t             token_hash;           /* of the token in use, to tell a new one from a refused one */
    unsigned             creds_revision;       /* of the sign-in the state belongs to */
    uint32_t             t_state, t_rx, t_tx, t_push, retry_at, retry_ms;
    atomic_int           cmd_choose;           /* the printer picked on the screen (index), -1 none */
    atomic_bool          cmd_retry;            /* "try again" on the screen */
    unsigned             seq;
    size_t               rx_len, skip;
    bool                 said;   /* the state was published at least once */
    uint8_t              rx[PRINTER_LINK_RX_MAX];
    char                 profile[PRINTER_LINK_PROFILE_MAX];
    size_t               profile_len;
    bool                 profile_over;
    uint32_t             logged_error;         /* what the last health log line said, so a change is logged once */
    uint8_t              logged_hms;
    net_result_t         why;                  /* why the last run reported a drop, when it knew */
} printer_link_t;

void printer_link_init(printer_link_t *l, const printer_link_cfg_t *cfg);

/* One run of the job, for sched_spec_t.run_net. Anything but NET_OK means a connection that was up has dropped
 * (NET_TIMEOUT when the broker went silent, else NET_NO_CONNECTION), so the scheduler backs off. The link waits
 * out its own unreachable and refused states, so those still return NET_OK; STORE_PRINTER_LINK says which. */
net_result_t printer_link_run(void *link);

[[nodiscard]] printer_link_state_t printer_link_state(const printer_link_t *l);

/* From the screen (another task): pick printer number `index` of the list, or try again now. They only set a flag the job
 * reads, so they are safe to call from the UI. */
void printer_link_choose(printer_link_t *l, int index);
void printer_link_retry(printer_link_t *l);

/* The MQTT user name ("u_<account number>") from the account service's reply. False when the reply names no account. */
[[nodiscard]] bool printer_link_user_from_profile(const char *json, size_t len, char user[PRINTER_USER_MAX]);

/* The printers of the account's device list. Entries without a 15-character serial are left out. Returns how many were
 * written to `out` (at most `max`). */
[[nodiscard]] size_t printer_link_devices_from_bind(const char *json, size_t len, printer_device_t *out, size_t max);

#ifdef __cplusplus
}
#endif
#endif
