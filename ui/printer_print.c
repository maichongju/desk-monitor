/* The two blocks of a print on the Printer page: the file with its picture, and the progress. */
#include "printer_blocks.h"

#include <stdio.h>
#include <string.h>

#include "layout.h"
#include "ring.h"
#include "text.h"

/* The picture block, from its top left corner. */
constexpr int LEFT = 23;
constexpr int FILE_Y = 41;

/* The progress block; the heights are for its usual size, and a higher one has the same in its middle. */
constexpr int RING = 186;
constexpr int WORDS_X = 243;         /* beside the ring */

/* The blocks are higher without the title bar: the same parts, further down. */
typedef struct {
    int16_t none_y, layer_y;                                        /* of the picture block */
    int16_t ring_y, percent_y, over_y, word_y, under_y;             /* of the progress block */
} heights_t;

static const heights_t HEIGHTS[2] = {[true] = {195, 352, 19, 130, 59, 138, 180}, [false] = {217, 396, 41, 152, 81, 160, 202}};

static struct {
    lv_obj_t      *file, *layer, *none;
    lv_obj_t      *ring, *percent, *over, *word, *under;
    printer_look_t look;
    bool           old;
} pr;

/* File names hardly have spaces, and a label breaks one at an underscore before it puts the dots. This cuts at any letter. */
static void show_file(const char *file)
{
    const int room = layout_grid(true)->printer_picture.w - 2 * LEFT;   /* as wide with the bar as without */
    char name[PRINTER_FILE_MAX + 3];
    snprintf(name, sizeof name, "%s", file[0] != '\0' ? file : "--");
    for (size_t n = strlen(name); text_width(STYLE_BODY, name) > room && n > 0; n--) {
        snprintf(name + n - 1, sizeof name - n + 1, "...");
    }
    text_set(pr.file, name);
}

static void build_picture(printer_canvas_t *c)
{
    const layout_rect_t at = layout_grid(c->bar)->printer_picture;
    const heights_t *h = &HEIGHTS[c->bar];
    printer_block(c, at, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    printer_picture_build(c, at);
    pr.file = printer_words(c, at.x + LEFT, at.y + FILE_Y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_TEXT, "");
    pr.layer = printer_words(c, at.x + LEFT, at.y + h->layer_y, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, STYLE_QUIET, "");
    pr.none = printer_words(c, at.x + at.w / 2, at.y + h->none_y, LV_TEXT_ALIGN_CENTER, STYLE_LABEL, STYLE_QUIET, "");
}

void printer_print_build(printer_canvas_t *c, layout_rect_t at, const printer_progress_t *p)
{
    pr.look = p->look;
    pr.old = c->old;
    bool warning = p->look == PRINTER_LOOK_PAUSED || p->look == PRINTER_LOOK_FAILED;
    build_picture(c);
    printer_block(c, at, p->look == PRINTER_LOOK_DONE ? BLOCK_LIT : warning ? BLOCK_WARNING : BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    const heights_t *h = &HEIGHTS[c->bar];
    int top = at.y + (at.h - layout_grid(c->bar)->printer_progress.h) / 2, x = at.x + LEFT, middle = x + RING / 2;
    pr.ring = pr.percent = nullptr;
    if (p->ring) {
        pr.ring = ring_create(c->page, x, top + h->ring_y, RING);
        LV_ASSERT_MSG(pr.ring != nullptr, "no memory for the ring of the Printer page");
        x = at.x + WORDS_X;
        if (p->look == PRINTER_LOOK_DONE) {
            (void)printer_icon(c, middle - STYLE_ICON_72 / 2, top + h->ring_y + (RING - STYLE_ICON_72) / 2, ICON_CHECK, STYLE_ICON_72,
                               STYLE_TEXT);
        } else {
            pr.percent = printer_words(c, middle, top + h->percent_y, LV_TEXT_ALIGN_CENTER, STYLE_SHORT, STYLE_TEXT, "");
        }
    }
    lv_color_t over = warning ? STYLE_TEXT : p->look == PRINTER_LOOK_DONE ? STYLE_QUIET_LIT : STYLE_QUIET;
    lv_color_t word = p->look == PRINTER_LOOK_PAUSED ? STYLE_WARNING : p->look == PRINTER_LOOK_FAILED ? STYLE_FAILED : STYLE_TEXT;
    pr.over = printer_words(c, x, top + h->over_y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, over, "");
    pr.word = printer_words(c, x, top + h->word_y, LV_TEXT_ALIGN_LEFT, STYLE_VALUE, word, "");
    pr.under = printer_words(c, x, top + h->under_y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_TEXT, "");
    text_limit(pr.under, at.x + at.w - LEFT - x);
}

void printer_print_refresh(const printer_rec_t *r, printer_view_state_t state, const printer_progress_t *p)
{
    char layer[32], percent[8] = "--";
    printer_layer_line(layer, sizeof layer, r);
    show_file(r->file);
    text_set(pr.layer, layer);
    text_set(pr.none, printer_picture_refresh(printer_picture_dim(r, state)) ? "" : "No picture");
    text_set(pr.over, p->over);
    text_set(pr.word, p->word);
    text_set(pr.under, p->under);
    if (pr.ring != nullptr) {
        bool warning = pr.look == PRINTER_LOOK_PAUSED || pr.look == PRINTER_LOOK_FAILED;
        ring_set(pr.ring, p->percent > 0 ? (float)p->percent / 100 : 0, warning ? STYLE_HOT : STYLE_PRINT, pr.old);
    }
    if (pr.percent != nullptr) {
        if (p->percent >= 0) {
            snprintf(percent, sizeof percent, "%d%%", p->percent);
        }
        text_set(pr.percent, percent);
    }
}

void printer_print_shapes(printer_canvas_t *c)
{
    const layout_rect_t file = layout_grid(c->bar)->printer_picture, at = layout_grid(c->bar)->printer_progress;
    const heights_t *h = &HEIGHTS[c->bar];
    printer_shape(c, file.x + LEFT, file.y + FILE_Y - 20, 170, 24);
    printer_shape(c, file.x + 50, file.y + 88, file.w - 100, 200);
    printer_shape(c, file.x + LEFT, file.y + h->layer_y - 18, 140, 22);
    printer_shape(c, at.x + LEFT, at.y + h->ring_y, RING, RING);
    c->blocks[c->count - 1].radius = RING / 2;
    printer_shape(c, at.x + WORDS_X, at.y + h->over_y - 20, 110, 24);
    printer_shape(c, at.x + WORDS_X, at.y + h->word_y - 58, 250, 60);
    printer_shape(c, at.x + WORDS_X, at.y + h->under_y - 20, 160, 24);
}
