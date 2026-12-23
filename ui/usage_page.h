/* The AI usage page (docs/v2-guide.md): how much of the Claude and ChatGPT limits is used, one block for each service
 * that has numbers. It reads STORE_USAGE and STORE_TIME; every rule is in core/system/usage.h. Only the "ui" task may
 * call these (LVGL is single threaded). */
#ifndef USAGE_PAGE_H
#define USAGE_PAGE_H

#include "base/store.h"
#include "lvgl.h"
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the page into `tile`. `settings` must outlive the UI; the page only reads it. */
void usage_page_build(lv_obj_t *tile, settings_t *settings);

/* Shows the records; call about 4 times a second. Only what differs is drawn again. */
void usage_page_refresh(const store_t *store, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
