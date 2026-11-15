/* The Printer page (docs/printer-design.md section 5): a progress ring, the state, time left, layer, the three
 * temperatures and the AMS spools of a Bambu Lab printer. It reads STORE_PRINTER and leaves out whatever the printer
 * did not send. Only the "ui" task may call these. */
#ifndef PRINTER_PAGE_H
#define PRINTER_PAGE_H

#include "lvgl.h"
#include "settings.h"
#include "base/store.h"
#include "printer/plate_pic.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the page into `tile` (1280 x 452, the bar sits on top of it). `settings` must outlive the UI. */
void printer_page_build(lv_obj_t *tile, settings_t *settings);

/* The picture of the plate being printed (core/printer/plate_pic.h); nullptr or an empty one leaves the space on the
 * left empty. Call before the page is shown; `pic` must outlive the UI. */
void printer_page_set_picture(const plate_pic_t *pic);

/* Redraws what changed; cheap when nothing did. Call about 4 times a second. */
void printer_page_refresh(const store_t *store, uint32_t now_ms);

/* True while the page shows stale or missing data or an error (the top bar puts a coral dot on the gear). */
[[nodiscard]] bool printer_page_attention(void);

#ifdef __cplusplus
}
#endif
#endif
