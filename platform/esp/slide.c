/* Sliding finished pictures (hal_slide_t). A task of its own copies them into the frame buffer, so the finger is
 * followed while a copy runs: the newest place asked for is the one drawn. */
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "board.h"
#include "internal.h"

typedef struct {
    const void *left, *right;
    int         offset, top;
    bool        lay;         /* `part` over `left`, at row `offset` */
    hal_part_t  part;
    int         bands;       /* above 0: these strips make the screen, and nothing else is read */
    hal_band_t  band[HAL_BANDS_MAX];
} place_t;

static TaskHandle_t      task;
static SemaphoreHandle_t idle;          /* given while nothing is waiting or being drawn */
static portMUX_TYPE      mux = portMUX_INITIALIZER_UNLOCKED;
static place_t           wanted;
static bool              pending;
static slide_stats_t     stats;
static int               restore_top;   /* frame buffers whose top rows a whole-height step wrote over */
static struct {
    bool drawn;
    int  y;
} laid[2];                              /* lay(): what each frame buffer holds; [0] is the one drawn next */

/* Rows `from` to `to` (not included) of the page, as wide as the part. */
static void uncover(const void *page, const hal_part_t *part, int from, int to)
{
    from = LV_MAX(from, 0);
    panel_copy(page, SCREEN_W, SCREEN_H, part->x, from, part->w, LV_MIN(to, SCREEN_H) - from, part->x, from);
}

/* Only what differs from what the buffer holds. */
static void draw_laid(const place_t *p)
{
    const hal_part_t *part = &p->part;
    const void       *page = p->left != nullptr ? p->left : display_canvas();
    int y = p->offset, below = y + part->h, right = part->x + part->w;
    if (laid[0].drawn) {
        uncover(page, part, laid[0].y, LV_MIN(y, laid[0].y + part->h));
        uncover(page, part, LV_MAX(below, laid[0].y), laid[0].y + part->h);
    } else if (p->left != nullptr) {   /* the kept screen is in both buffers already */
        uncover(page, part, 0, y);
        uncover(page, part, below, SCREEN_H);
        panel_copy(page, SCREEN_W, SCREEN_H, 0, 0, part->x, SCREEN_H, 0, 0);
        panel_copy(page, SCREEN_W, SCREEN_H, right, 0, SCREEN_W - right, SCREEN_H, right, 0);
    }
    int  cut = LV_MAX(0, -y), rows = LV_MIN(below, SCREEN_H) - LV_MAX(y, 0);
    bool kept = part->pixels == nullptr;
    panel_copy(kept ? display_canvas() : part->pixels, kept ? SCREEN_W : part->pixels_w, kept ? SCREEN_H : part->pixels_h,
               part->from_x, part->from_y + cut, part->w, rows, part->x, y + cut);
    laid[0] = laid[1];
    laid[1].drawn = true;
    laid[1].y = y;
}

static void draw(const place_t *p)
{
    if (p->bands > 0) {
        for (int i = 0; i < p->bands; i++) {
            const hal_band_t *b = &p->band[i];
            panel_copy(b->pixels, SCREEN_W, SCREEN_H, 0, b->from_y, SCREEN_W, b->h, 0, b->y);
        }
        restore_top = 2;
        return;
    }
    if (p->lay) {
        draw_laid(p);
        return;
    }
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
    laid[0].drawn = laid[1].drawn = false;
    return true;
}

static void ask(place_t place)
{
    xSemaphoreTake(idle, 0);
    portENTER_CRITICAL(&mux);
    wanted = place;
    pending = true;
    portEXIT_CRITICAL(&mux);
    xTaskNotifyGive(task);
}

static void show(void *ctx, const void *left, const void *right, int offset, int top)
{
    (void)ctx;
    ask((place_t){.left = left, .right = right, .offset = offset, .top = top});
}

static void lay(void *ctx, const void *page, const hal_part_t *part, int y)
{
    (void)ctx;
    ask((place_t){.left = page, .offset = y, .lay = true, .part = *part});
}

static void bands(void *ctx, const hal_band_t *band, int count)
{
    (void)ctx;
    place_t place = {.bands = LV_MIN(count, HAL_BANDS_MAX)};
    for (int i = 0; i < place.bands; i++) {
        place.band[i] = band[i];
    }
    ask(place);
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
    static const hal_slide_t SLIDE = {.begin = begin, .show = show, .lay = lay, .bands = bands, .wait = wait};
    if (task == nullptr) {
        idle = xSemaphoreCreateBinary();
        xSemaphoreGive(idle);
        /* On the core of the UI task, above it: the panel's flip relies on that core (panel_flip). */
        xTaskCreatePinnedToCore(present, "slide", 4096, nullptr, configMAX_PRIORITIES - 4, &task, xPortGetCoreID());
    }
    return &SLIDE;
}
