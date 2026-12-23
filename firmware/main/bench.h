/* The measuring build's commands (CONFIG_DASH_BENCH). */
#ifndef BENCH_H
#define BENCH_H

#include "base/store.h"
#include "hal.h"
#include "manual_clock.h"
#include "printer/printer_setup.h"
#include "settings.h"
#include "system/pairing.h"
#include "wifi.h"

/* What the commands about storage and time work on. */
typedef struct {
    settings_t      *settings;
    hal_kv_t        *kv;
    wifi_t          *wifi;
    pairing_t       *pairing;
    printer_setup_t *printer;
    manual_clock_t  *manual;
    store_t         *store;
} bench_ctx_t;

void bench_start(const bench_ctx_t *ctx);

#endif
