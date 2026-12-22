/* The System page (docs/v2-guide.md, section 7): CPU, GPU and memory with the last minute, the disks and the network.
 * It reads STORE_SYS and leaves out whatever the PC did not send; while the PC is not linked it shows one message. What
 * reads how is in core/system/sysview.h. Only the "ui" task may call these. */
#ifndef SYSTEM_PAGE_H
#define SYSTEM_PAGE_H

#include "lvgl.h"
#include "settings.h"
#include "base/store.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Builds the page into `tile` (1280 x 452, the title bar sits on top of it). `settings` must outlive the UI. */
void system_page_build(lv_obj_t *tile, settings_t *settings);

/* Redraws what changed; cheap when nothing did, and while the page is hidden. Call about 4 times a second. */
void system_page_refresh(const store_t *store, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
