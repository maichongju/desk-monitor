/* Platform layer interfaces. Code above this layer includes only this header; the ESP-IDF and
 * simulator builds each provide an implementation. Interfaces are added as milestones need them. */
#ifndef HAL_H
#define HAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Small key-value storage for settings (NVS on the board). Keys are at most 15 characters,
 * the NVS limit, so the simulator behaves the same way. Values are 32-bit integers or short text. */
#define HAL_KV_KEY_MAX 15
#define HAL_KV_STR_MAX 64   /* longest text value including the terminator, so the simulator matches NVS use */

typedef struct hal_kv {
    void *ctx;
    /* Returns false if the key is not stored. */
    bool (*get_i32)(void *ctx, const char *key, int32_t *out);
    /* Stages a value; it is only durable after commit. Returns false on failure. */
    bool (*set_i32)(void *ctx, const char *key, int32_t value);
    /* Text values (UTF-8, no newlines). get copies at most `cap - 1` characters and terminates; false if
     * the key is not stored or holds a number. set stages a value of at most HAL_KV_STR_MAX - 1 bytes,
     * durable after commit; false when it is too long or contains a newline. A key holds a number or
     * text, never both. */
    bool (*get_str)(void *ctx, const char *key, char *out, size_t cap);
    bool (*set_str)(void *ctx, const char *key, const char *value);
    /* Makes staged values durable. Returns false on failure. */
    bool (*commit)(void *ctx);
} hal_kv_t;

/* Log output. The logger in core/ formats each line and hands it to every registered sink; what
 * a sink does with it (console, file, esp_log, ring buffer) is the platform's or caller's choice. */
typedef enum {
    HAL_LOG_ERROR = 0,
    HAL_LOG_WARN,
    HAL_LOG_INFO,
    HAL_LOG_DEBUG
} hal_log_level_t;

typedef struct hal_log_sink {
    void *ctx;
    /* `msg` is one finished line without a trailing newline. `ms` is the monotonic ms clock. */
    void (*write)(void *ctx, hal_log_level_t level, uint32_t ms, const char *tag, const char *msg);
} hal_log_sink_t;

/* The folder the saved log lives in (core/logsave.h): a memory card on the board, a folder on a PC. One task uses it at a
 * time. Names are plain file names; every call returns false when it did not work. */
typedef void (*hal_logfs_each_t)(void *user, const char *name, uint64_t size);

typedef struct hal_logfs {
    void *ctx;
    /* Mounts the card and makes the folder; false without one. May take a second. */
    bool (*open)(void *ctx);
    /* Lets go, after a failure: the next open() starts over. */
    void (*close)(void *ctx);
    bool (*list)(void *ctx, hal_logfs_each_t each, void *user);
    /* Adds to the end of the file, making it, and has it on the card when it returns. */
    bool (*append)(void *ctx, const char *name, const void *data, size_t len);
    bool (*remove)(void *ctx, const char *name);
    bool (*rename)(void *ctx, const char *from, const char *to);
    /* Bytes the card holds and bytes still free. */
    bool (*space)(void *ctx, uint64_t *total, uint64_t *free_bytes);
} hal_logfs_t;

/* Time, locking and tasks, the three things the scheduler and the store need from the system.
 * On the board these wrap esp_timer, a FreeRTOS mutex and xTaskCreate; the simulator is single
 * threaded and cooperative, so its lock is absent and its runner spawns nothing. */
typedef struct hal_clock {
    void *ctx;
    /* Monotonic milliseconds since boot. Wraps after about 49 days; users compare with unsigned
     * subtraction. */
    uint32_t (*now_ms)(void *ctx);
    /* Blocks the calling task for about `ms`. */
    void (*sleep_ms)(void *ctx, uint32_t ms);
    /* Wall-clock seconds since 1970-01-01 UTC, or 0 while the time is not known (not synced yet). May be
     * nullptr on a platform without a wall clock; callers treat that like 0. */
    int64_t (*unix_s)(void *ctx);
} hal_clock_t;

/* Cryptographically secure random bytes (esp_fill_random on the board, the operating system's generator in the
 * simulator). Used for the pairing code and token. */
typedef struct hal_random {
    void *ctx;
    /* Fills `buf` with `len` random bytes. False when the platform could not (callers then do not proceed). */
    bool (*fill)(void *ctx, void *buf, size_t len);
} hal_random_t;

/* A short mutex. Code that takes an optional lock treats nullptr as "single threaded". */
typedef struct hal_lock {
    void *ctx;
    void (*lock)(void *ctx);
    void (*unlock)(void *ctx);
} hal_lock_t;

typedef void (*hal_task_fn_t)(void *arg);

/* Starts a background task that runs `entry(arg)` until it returns. Returns false when the platform
 * has no tasks (the caller then drives the work from its own loop) or cannot create one. */
typedef struct hal_runner {
    void *ctx;
    bool (*spawn)(void *ctx, const char *name, hal_task_fn_t entry, void *arg);
} hal_runner_t;

/* HTTP GET. The body is handed to `sink` in chunks as it arrives, so a caller can keep a bounded
 * buffer or parse as it goes; the sink returns false to abort. The call blocks until the reply is
 * complete or `timeout_ms` has passed, so only the net manager's workers (base/scheduler.h) call it, never the UI
 * task. Several workers may call it at the same time, each with its own request. */
typedef enum {
    HAL_HTTP_OK = 0,
    HAL_HTTP_ERR_NETWORK,   /* no connection, DNS or TLS failure */
    HAL_HTTP_ERR_TIMEOUT,
    HAL_HTTP_ERR_STATUS,    /* the server answered, but not with 2xx; see `status` */
    HAL_HTTP_ERR_ABORTED,   /* the sink refused the data (for example the reply was too big) */
    HAL_HTTP_ERR_OTHER,     /* any failure the platform cannot sort into the classes above; see platform_code */
    HAL_HTTP_ERR_CANCELLED  /* the request's `cancelled` hook asked to stop; nothing is wrong with the network */
} hal_http_err_t;

typedef struct {
    hal_http_err_t err;
    int            status;           /* HTTP status code, 0 when no reply arrived */
    uint32_t       retry_after_ms;   /* from a Retry-After header (429, 503), 0 when there was none */
    int            platform_code;    /* the raw error of the platform (libcurl, ESP-IDF), 0 when none; for logs only */
} hal_http_result_t;

typedef struct {
    const char        *url;
    /* nullptr-terminated list of "Name: value" lines, or nullptr for none. */
    const char *const *headers;
    uint32_t           timeout_ms;
    /* Optional. The platform calls it while the request is out (at least about once a second, from the thread that
     * made the request); when it returns true the request is dropped at once with HAL_HTTP_ERR_CANCELLED. It must be
     * quick and must not block. Lets a worker be freed when nobody wants the answer any more. */
    bool             (*cancelled)(void *arg);
    void              *cancel_arg;
} hal_http_req_t;

typedef bool (*hal_http_sink_t)(void *user, const void *data, size_t len);

typedef struct hal_http {
    void *ctx;
    hal_http_result_t (*get)(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user);
} hal_http_t;

/* A TLS connection to a server, the transport of the printer link (MQTT). One connection at a time. The certificate is
 * always verified. `open` blocks until the connection is up or `timeout_ms` has passed, like an HTTP request does, so only
 * the net task (or the simulator's main loop) calls it; the rest never blocks for longer than asked. */
typedef struct hal_tls {
    void *ctx;
    /* Connects and finishes the handshake. Any connection still open is closed first. False on any failure. */
    bool (*open)(void *ctx, const char *host, uint16_t port, uint32_t timeout_ms);
    /* Reads up to `cap` bytes. Returns the count (more than 0), 0 when nothing arrived within `wait_ms` (0 = do not wait),
     * or -1 when the connection is closed or broken. */
    int (*recv)(void *ctx, void *buf, size_t cap, uint32_t wait_ms);
    /* Sends all `len` bytes, or fails. */
    bool (*send)(void *ctx, const void *buf, size_t len);
    void (*close)(void *ctx);
} hal_tls_t;

/* Wi-Fi station. Nothing blocks: a scan and a join are started, then the caller polls. On the board this
 * wraps esp_wifi_remote (the radio is the C5 behind esp_hosted); the simulator has a fake radio. The
 * password is handed over for the join only; the caller decides what to keep. */
#define HAL_WIFI_SSID_MAX 32
#define HAL_WIFI_PASS_MAX 63
#define HAL_WIFI_SCAN_MAX 24
#define HAL_WIFI_IP_MAX   16   /* "255.255.255.255" and the terminator */

typedef struct {
    char    ssid[HAL_WIFI_SSID_MAX + 1];   /* UTF-8, never empty in a scan result */
    int8_t  rssi;                          /* dBm, about -30 (strong) to -90 (weak) */
    uint8_t channel;                       /* 1..14 is the 2.4 GHz band, 32 and up is 5 GHz */
    bool    secured;                       /* needs a password */
} hal_wifi_ap_t;

typedef enum {
    HAL_WIFI_DISCONNECTED = 0,
    HAL_WIFI_CONNECTING,
    HAL_WIFI_CONNECTED,
    HAL_WIFI_FAILED_AUTH,        /* the last join was refused: wrong password */
    HAL_WIFI_FAILED_NOT_FOUND    /* the last join found no such network */
} hal_wifi_state_t;

typedef struct {
    hal_wifi_state_t state;
    char             ssid[HAL_WIFI_SSID_MAX + 1];   /* the network joined or being joined */
    int8_t           rssi;                          /* only while connected */
    uint8_t          channel;
    char             ip[HAL_WIFI_IP_MAX];           /* only while connected */
} hal_wifi_status_t;

typedef struct hal_wifi {
    void *ctx;
    /* Starts a scan. False when one is already running. */
    bool (*scan_start)(void *ctx);
    /* When a scan has finished: copies up to `max` access points out (one per network name and band, in no
     * particular order), sets `*count`, and returns true once; false while it still runs or none was started. */
    bool (*scan_take)(void *ctx, hal_wifi_ap_t *out, size_t max, size_t *count);
    /* Starts joining `ssid` (a hidden network too). `password` is nullptr or "" for an open network. Any
     * connection in progress or up is dropped first. False when the arguments are unusable. */
    bool (*connect)(void *ctx, const char *ssid, const char *password);
    void (*disconnect)(void *ctx);
    void (*status)(void *ctx, hal_wifi_status_t *out);
} hal_wifi_t;

/* The PC link: a message pipe to the PC agent (design: architecture.md section 4.3, protocol/README.md). On the
 * board it is the WebSocket server at /ws; the simulator has a mock agent. Nothing blocks; core/system/pclink.c polls it,
 * does the handshake and parses the messages, so both builds run the same code from here up. One message is one
 * JSON text. */
typedef struct hal_pclink {
    void *ctx;
    /* True while an agent is connected. A new connection starts a new session (the agent sends `hello` first). */
    bool (*connected)(void *ctx);
    /* Copies the next waiting message into `buf` (no terminator) and returns its length, or 0 when none is
     * waiting. A message longer than `cap` is discarded and the call returns `cap`, so the caller can tell. */
    size_t (*recv)(void *ctx, char *buf, size_t cap);
    /* Sends one message to the agent. False when there is no connection or the send failed. */
    bool (*send)(void *ctx, const char *msg, size_t len);
    /* Drops the connection (bad token, wrong version, silence). The agent reconnects by itself. */
    void (*close)(void *ctx);
    /* Optional (nullptr: never). A number that changes when a new connection has taken the place of the old one without
     * a moment in between, so the new one is not mistaken for the session before it. */
    uint32_t (*session)(void *ctx);
} hal_pclink_t;

/* The light behind the screen. A platform that has one dims with it; without one (the simulator) the UI dims by drawing a
 * see-through black layer over itself. */
typedef struct hal_backlight {
    void *ctx;
    void (*set)(void *ctx, int percent);   /* 0 (dark) to 100 */
} hal_backlight_t;

/* A part of a picture that lies over a page (hal_slide_t.lay). */
typedef struct {
    const void *pixels;           /* nullptr: the kept screen, `pixels_w` and `pixels_h` are not read then */
    int         pixels_w, pixels_h;
    int         from_x, from_y;   /* the part's place in it */
    int         x, w, h;          /* its columns on screen, and its size */
} hal_part_t;

/* A strip across a whole screen (hal_slide_t.bands): `h` rows of a screen picture, from its row `from_y`, at row `y`. */
typedef struct {
    const void *pixels;
    int         from_y, y, h;
} hal_band_t;

constexpr int HAL_BANDS_MAX = 8;

/* Changing page by sliding two finished pictures, where drawing the moving pages anew for every step is too slow (the
 * board). The UI calls these from its own task; nothing is drawn by LVGL between `begin` and `end`. A platform without it
 * (the simulator) lets LVGL draw every step. */
typedef struct hal_slide {
    void *ctx;
    /* Keeps the screen as it shows now, to slide it. False when that cannot be done; LVGL then draws the steps. */
    bool (*begin)(void *ctx);
    /* Shows two whole screens side by side, `left` from its column `offset` (0 to the width less 1) and `right` filling
     * what is left of the width. Each is a screen of 24-bit pixels (blue, green, red), or nullptr for the kept one. The
     * rows above `top` show the kept screen, not moved. Returns at once; a newer call replaces one that has not been shown
     * yet. A picture passed here must stay unchanged until wait() returns. */
    void (*show)(void *ctx, const void *left, const void *right, int offset, int top);
    /* Shows a whole screen (as in show()) with a part of another picture over it, the part's top at row `y`, which may be
     * above the screen. `page` and `part` stay the same from one begin() to the next. Otherwise as show(). */
    void (*lay)(void *ctx, const void *page, const hal_part_t *part, int y);
    /* Shows a screen made of at most HAL_BANDS_MAX strips that fill it, for scrolling. Otherwise as show(). */
    void (*bands)(void *ctx, const hal_band_t *band, int count);
    /* Returns when the last picture asked for is on screen; no picture is read after that. */
    void (*wait)(void *ctx);
} hal_slide_t;

#ifdef __cplusplus
}
#endif
#endif
