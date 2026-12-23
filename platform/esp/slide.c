/* Sliding two finished pictures (hal_slide_t). A task of its own copies them into the frame buffer, so the finger is
 * followed while a copy runs: the newest place asked for is the one drawn. */
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "board.h"
#include "internal.h"

typedef struct {
    const void *left, *right;
    int         offset, top;
} place_t;

static TaskHandle_t      task;
static SemaphoreHandle_t idle;          /* given while nothing is waiting or being drawn */
static portMUX_TYPE      mux = portMUX_INITIALIZER_UNLOCKED;
static place_t           wanted;
static bool              pending;
static slide_stats_t     stats;
static int               restore_top;   /* frame buffers whose top rows a whole-height step wrote over */

static void draw(const place_t *p)
{
    const void *kept = display_canvas();
    const void *left = p->left != nullptr ? p->left : kept, *right = p->right != nullptr ? p->right : kept;
    int rows = SCREEN_H - p->top, offset = LV_CLAMP(0, p->offset, SCREEN_W);
    if (p->top == 0) {
        restore_top = 2;
    } else if (restore_top > 0) {
        panel_copy(kept, SCREEN_W, SCREEN_H, 0, 0, SCREEN_W, p->top, 0, 0);
        restore_top--;
    }
    panel_copy(left, SCREEN_W, SCREEN_H, offset, p->top, SCREEN_W - offset, rows, 0, p->top);
    panel_copy(right, SCREEN_W, SCREEN_H, 0, p->top, offset, rows, SCREEN_W - offset, p->top);
}

static void present(void *arg)
{
    (void)arg;
    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        while (true) {
            portENTER_CRITICAL(&mux);
            bool    have = pending;
            place_t place = wanted;
            pending = false;
            portEXIT_CRITICAL(&mux);
            if (!have) {
                break;
            }
            int64_t start = board_us();
            draw(&place);
            stats.draw_us += (uint64_t)(board_us() - start);
            panel_flip();
            stats.frames++;
            if (stats.first_shown == 0) {
                stats.first_shown = board_us();
            }
        }
        xSemaphoreGive(idle);
    }
}

static bool begin(void *ctx)
{
    (void)ctx;
    display_catch_up();   /* both buffers show the screen, so rows that stay still are right in both */
    stats.first_shown = 0;
    restore_top = 0;
    return true;
}

static void show(void *ctx, const void *left, const void *right, int offset, int top)
{
    (void)ctx;
    xSemaphoreTake(idle, 0);
    portENTER_CRITICAL(&mux);
    wanted = (place_t){.left = left, .right = right, .offset = offset, .top = top};
    pending = true;
    portEXIT_CRITICAL(&mux);
    xTaskNotifyGive(task);
}

static void wait(void *ctx)
{
    (void)ctx;
    xSemaphoreTake(idle, portMAX_DELAY);
    xSemaphoreGive(idle);
}

slide_stats_t slide_stats(void)
{
    return stats;
}

const hal_slide_t *board_slide(void)
{
    static const hal_slide_t SLIDE = {.begin = begin, .show = show, .wait = wait};
    if (task == nullptr) {
        idle = xSemaphoreCreateBinary();
        xSemaphoreGive(idle);
        /* On the core of the UI task, above it: the panel's flip relies on that core (panel_flip). */
        xTaskCreatePinnedToCore(present, "slide", 4096, nullptr, configMAX_PRIORITIES - 4, &task, xPortGetCoreID());
    }
    return &SLIDE;
}
