#define LOG_TAG "time"

#include <time.h>

#include "base/logger.h"
#include "board.h"
#include "records.h"
#include "time_keeper.h"
#include "time_mark.h"

constexpr uint32_t PUBLISH_MS = 1000;

static struct {
    manual_clock_t   *manual;
    const settings_t *settings;
    store_t          *store;
    uint32_t          revision;   /* of the manual clock, as the chip's clock has it */
    int32_t           by_hand;    /* the Clock setting, as published */
    uint32_t          next;
    bool              started;
} tk;

static void publish(void)
{
    time_rec_t  rec = {.hour = -1};
    wall_time_t w;
    bool        set = manual_clock_get(tk.manual, &w);   /* also in Auto: it must be read now and then */
    if (tk.settings->v.clock_manual != 0) {
        if (set) {
            rec = (time_rec_t){.hour = (int8_t)w.hour, .minute = (int8_t)w.minute, .weekday = (int8_t)w.weekday,
                               .month = (int8_t)w.month, .day = (int8_t)w.day};
        }
    } else if (time_mark_read(board_kept_words()) == TIME_MARK_NETWORK) {
        time_t     t = (time_t)(board_clock_ms() / 1000);
        struct tm *lt = localtime(&t);
        rec = (time_rec_t){.hour = (int8_t)lt->tm_hour, .minute = (int8_t)lt->tm_min, .weekday = (int8_t)lt->tm_wday,
                           .month = (int8_t)(lt->tm_mon + 1), .day = (int8_t)lt->tm_mday};
    }
    (void)store_publish(tk.store, STORE_TIME, &rec, sizeof rec, SRC_LIVE, board_clock()->now_ms(board_clock()->ctx));
}

void time_keeper_start(manual_clock_t *manual, const settings_t *settings, store_t *store)
{
    tk.manual = manual;
    tk.settings = settings;
    tk.store = store;
    time_mark_t mark = time_mark_read(board_kept_words());
    if (mark == TIME_MARK_NETWORK) {
        board_clock_trust_utc();
    } else if (mark == TIME_MARK_HAND && !manual_clock_restore(manual, board_clock_ms())) {
        mark = TIME_MARK_NONE;
    }
    if (mark == TIME_MARK_NONE) {
        time_mark_write(board_kept_words(), TIME_MARK_NONE);
    }
    LOG_I("the time %s", mark == TIME_MARK_NONE ? "is not known" : mark == TIME_MARK_HAND ? "set by hand was kept" : "was kept");
    tk.revision = manual->revision;
}

void time_keeper_step(uint32_t now_ms)
{
    bool newly_set = tk.manual->revision != tk.revision;
    if (newly_set) {
        tk.revision = tk.manual->revision;
        time_mark_write(board_kept_words(), TIME_MARK_NONE);   /* a reset in between must not trust a half */
        board_clock_set_ms(manual_clock_local_ms(tk.manual), false);
        time_mark_write(board_kept_words(), TIME_MARK_HAND);
    }
    if (!tk.started || newly_set || tk.by_hand != tk.settings->v.clock_manual || (int32_t)(now_ms - tk.next) >= 0) {
        tk.started = true;
        tk.by_hand = tk.settings->v.clock_manual;
        tk.next = now_ms + PUBLISH_MS;
        publish();
    }
}

void time_keeper_from_network(int64_t unix_ms)
{
    time_mark_write(board_kept_words(), TIME_MARK_NONE);
    board_clock_set_ms(unix_ms, true);
    time_mark_write(board_kept_words(), TIME_MARK_NETWORK);
}
