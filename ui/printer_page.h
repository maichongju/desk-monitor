/* The Printer page (docs/v2-guide.md, section 7): the print with its picture, the filament and the temperatures of a Bambu
 * Lab printer, its warnings, and setting it up. It reads STORE_PRINTER and STORE_PRINTER_LINK. Only the "ui" task may call
 * these. */
#ifndef PRINTER_PAGE_H
#define PRINTER_PAGE_H

#include "lvgl.h"
#include "settings.h"
#include "base/store.h"
#include "printer/plate_pic.h"
#include "printer/printer_link.h"
#include "printer/printer_setup.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the page into `tile` (1280 x 452, the bar sits on top of it). `settings` must outlive the UI. */
void printer_page_build(lv_obj_t *tile, settings_t *settings);

/* The picture of the plate being printed (core/printer/plate_pic.h); nullptr or an empty one reads "No picture". Call before
 * the page is shown; `pic` must outlive the UI. */
void printer_page_set_picture(const plate_pic_t *pic);

/* For setting up the printer from the page: `url` is the address of the device's setup page as a phone reaches it, and is
 * copied; `setup` and `link` must outlive the UI. Without them the page only says that no printer is set up. */
void printer_page_set_setup(printer_setup_t *setup, const char *url, printer_link_t *link);

/* Redraws what changed; cheap when nothing did. Call about 4 times a second. */
void printer_page_refresh(const store_t *store, uint32_t now_ms);

/* True while the page shows old data or a warning (the menu puts a dot on Settings). */
[[nodiscard]] bool printer_page_attention(void);

#ifdef __cplusplus
}
#endif
#endif
