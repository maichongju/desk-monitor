/* The picture of the plate being printed, for the left side of the Printer page (docs/printer-design.md section 5).
 *
 * Bambu Cloud knows the job the printer reports (`task_id`). One call with the stored token,
 * GET /v1/iot-service/api/user/task/<task_id>, answers with the job's plates; the one being printed has a
 * `thumbnail.url`, an https link to a PNG rendered by Bambu Studio with the real filament colours. The PNG is
 * downloaded once per job and kept until the job changes. If any step fails the picture stays empty.
 *
 * The PNG goes into one of two buffers owned by the caller (PLATE_PNG_MAX bytes each). The net task writes the one that
 * is not shown, then swaps; the UI reads the shown one when the version changes. A buffer is rewritten only for a later
 * job, minutes or hours on, so the UI is done with it by then. Pure C; the network comes in through hal_http_t. */
#ifndef PLATE_PIC_H
#define PLATE_PIC_H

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

constexpr size_t   PLATE_PNG_MAX = 256 * 1024;       /* a larger picture is not downloaded */
constexpr size_t   PLATE_JSON_MAX = 32 * 1024;       /* the job description; a larger one is not read */
constexpr uint32_t PLATE_RUN_PERIOD_MS = 5'000;
constexpr uint32_t PLATE_HTTP_TIMEOUT_MS = 10'000;

typedef struct {
    uint8_t     *buf[2];
    size_t       len[2];
    atomic_uint  shown;      /* which buffer the UI reads */
    atomic_uint  version;    /* changes whenever the picture changes or is cleared */
    char         task[PRINTER_TASK_MAX];   /* the job the shown picture belongs to */
    int16_t      plate;
} plate_pic_t;

/* `a` and `b` are PLATE_PNG_MAX bytes each and must outlive `p`. */
void plate_pic_init(plate_pic_t *p, uint8_t *a, uint8_t *b);

/* The shown PNG, or nullptr (and *len 0) when there is none. */
[[nodiscard]] const uint8_t *plate_pic_get(const plate_pic_t *p, size_t *len, uint32_t *version);

/* Puts a PNG in as the picture of `task` and `plate` (the simulator, when it is given a file). False when it is
 * too large or not a PNG. */
[[nodiscard]] bool plate_pic_put(plate_pic_t *p, const char *task, int plate, const uint8_t *png, size_t len);

/* The job's URL on the cloud host of the owner's region; 0 when `cap` is too small. */
size_t plate_task_url(char *buf, size_t cap, printer_region_t region, const char *task);

/* The thumbnail link of plate `plate` in the job description. False when the plate is not there or the link is not an
 * https one. */
[[nodiscard]] bool plate_thumb_url(const char *json, size_t len, int plate, char *url, size_t cap);

typedef struct {
    const hal_http_t  *http;
    const hal_clock_t *clock;
    hal_kv_t          *kv;        /* where the token is kept */
    const store_t     *store;     /* STORE_PRINTER says which job is printing */
    plate_pic_t       *pic;
    char               json[PLATE_JSON_MAX];
    size_t             json_len;
    bool               json_over;
    size_t             png_len;
    bool               png_over;
    uint8_t           *png_dst;
} plate_fetch_t;

void plate_fetch_init(plate_fetch_t *f, const hal_http_t *http, const hal_clock_t *clock, hal_kv_t *kv,
                      const store_t *store, plate_pic_t *pic);

/* One run, for sched_spec_t.run_net with `user` = the plate_fetch_t: fetches the picture when the printer reports a job the
 * shown picture is not of. Nothing is asked when no printer is set up or the sign-in has run out (NET_OK). Any other
 * status says why the picture was not fetched and backs the job off. */
net_result_t plate_fetch_run(void *user);

#ifdef __cplusplus
}
#endif
#endif
