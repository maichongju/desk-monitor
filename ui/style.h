/* Every colour, text style and icon size of version 2 (docs/v2-guide.md, sections 3 to 5). A page takes them from here and
 * never writes a colour number or a font name. */
#ifndef STYLE_H
#define STYLE_H

#include "assets.h"
#include "lvgl.h"

/* ---- colour ---- */

#define STYLE_BACKGROUND    lv_color_hex(0x0B0C10)   /* behind the blocks */
#define STYLE_TEXT          lv_color_hex(0xFFFFFF)   /* values and names */
#define STYLE_QUIET         lv_color_hex(0xA9AFC0)   /* labels, units, second lines */
#define STYLE_QUIET_WEATHER lv_color_hex(0xD5DBEA)   /* the same on a weather block */
#define STYLE_QUIET_LIT     lv_color_hex(0xD9D3E2)   /* and on a lit block */
#define STYLE_UP            lv_color_hex(0x7BE8A8)   /* price up, good air */
#define STYLE_DOWN          lv_color_hex(0xFF9C8C)   /* price down */
#define STYLE_WARNING       lv_color_hex(0xFFC56B)   /* needs a look: too hot, paused, low, old data */
#define STYLE_FAILED        lv_color_hex(0xFF7A6B)   /* failed, emergency, Forget, Remove */
#define STYLE_HEATING       STYLE_FAILED             /* a nozzle or bed on its way up, with an arrow; the icon of a hot one */
#define STYLE_COOLING       lv_color_hex(0x8FD0FF)   /* and down */
#define STYLE_MAIN          lv_color_hex(0x4F8DFF)   /* the one main action, a switch that is on, the text cursor */

/* Controls. */
#define STYLE_BUTTON        lv_color_hex(0x343847)
#define STYLE_ON_FAILED     lv_color_hex(0x14151B)   /* words on a button filled with STYLE_FAILED */
#define STYLE_MENU_BUTTON   lv_color_hex(0x3F4455)   /* a button on a menu tile */
#define STYLE_MENU_BUTTON_FOCUS lv_color_hex(0x41567C)   /* and on the blue tile of a running focus timer */
#define STYLE_ROW_CHOSEN    lv_color_hex(0x30333F)
#define STYLE_SWITCH_OFF    lv_color_hex(0x3A3E4D)
#define STYLE_CHOICE        lv_color_hex(0x0E0F14)   /* the choice bar and the slider's track */
#define STYLE_CHOICE_CHOSEN lv_color_hex(0x3F4455)
#define STYLE_TRACK         lv_color_hex(0x343746)   /* the rest of a bar */
#define STYLE_TRACK_CHOSEN  lv_color_hex(0x666D84)   /* the same on a chosen tile */
#define STYLE_BUTTON_OFF    lv_color_hex(0x1E2028)   /* a button that does nothing here, on a block */
#define STYLE_BUTTON_OFF_TEXT lv_color_hex(0x83848A)
#define STYLE_KEY           lv_color_hex(0x2A2D38)   /* the keyboard: letters */
#define STYLE_KEY_SIDE      lv_color_hex(0x1D1F28)   /* and backspace, shift and the key to the symbols */
#define STYLE_KEY_SHIFT_ON  lv_color_hex(0x4A5064)
#define STYLE_DRUM_NEXT     lv_color_hex(0x6F7588)   /* the numbers above and below the chosen one */
#define STYLE_SIGNAL_OFF    lv_color_hex(0x4A4F60)   /* the bars a weak Wi-Fi signal does not reach */
#define STYLE_CHART_BASE    lv_color_hex(0xA9AFC0)   /* the dashed line a price is measured from */

/* The small radar on Home. */
#define STYLE_RADAR         lv_color_hex(0x0F1117)
#define STYLE_RADAR_EDGE    lv_color_hex(0x565C70)
#define STYLE_RADAR_RING    lv_color_hex(0x3D4252)

/* The radar on the Flights page. */
#define STYLE_DIAL          lv_color_hex(0x12141B)
#define STYLE_DIAL_INNER    lv_color_hex(0x1B1E28)   /* inside the inner ring */
#define STYLE_DIAL_LINE     lv_color_hex(0x7D8498)
#define STYLE_PLANE         lv_color_hex(0xB9BFCE)   /* a plane that is not the chosen one */

/* The Weather page: the chance of rain and the wind's arrow, the sun and the moon, the chart. */
#define STYLE_RAIN          lv_color_hex(0x8FD0FF)
#define STYLE_SUN           lv_color_hex(0xFFE08A)
#define STYLE_MOON          lv_color_hex(0x8A8FB8)
#define STYLE_CHART_NIGHT   lv_color_hex(0x0C0D13)   /* the shade over the hours without sun, half as strong */
#define STYLE_CHART_OUTLINE lv_color_hex(0x0F1117)   /* around the line, where it crosses the bars */

/* The spools of the Printer page, and the QR codes: black on white, which every phone reads. */
#define STYLE_SPOOL_EMPTY   lv_color_hex(0x23252F)
#define STYLE_SPOOL_EDGE    lv_color_hex(0x4A4F60)
#define STYLE_SPOOL_EDGE_SMALL lv_color_hex(0x565C70)   /* where all units show at once */
#define STYLE_QR_DARK       lv_color_hex(0x000000)
#define STYLE_QR_LIGHT      lv_color_hex(0xFFFFFF)

/* What the weather blocks look like behind their words; old words are mixed with it. */
#define STYLE_WEATHER_UNDER lv_color_hex(0x2C3850)

/* The bedside clock: warm brown on black. */
#define STYLE_BEDSIDE_BACK  lv_color_hex(0x000000)
#define STYLE_BEDSIDE_CLOCK lv_color_hex(0x9A5B28)
#define STYLE_BEDSIDE_DATE  lv_color_hex(0x7A4820)

/* A chart, ring or bar runs from one colour to another. */
typedef struct {
    lv_color_t from, to;
} style_ramp_t;

#define STYLE_RAMP(a, b) ((style_ramp_t){lv_color_hex(a), lv_color_hex(b)})

#define STYLE_CPU      STYLE_RAMP(0x7CF0D8, 0x6FA8FF)
#define STYLE_GPU      STYLE_RAMP(0x6FA8FF, 0x9D9BFF)
#define STYLE_MEMORY   STYLE_RAMP(0x9D9BFF, 0x7CF0D8)
#define STYLE_PRINT    STYLE_RAMP(0xB48CFF, 0xF08FD0)
#define STYLE_FOCUS    STYLE_RAMP(0x8FC4FF, 0x4F8DFF)
#define STYLE_FOCUS_UP STYLE_RAMP(0xCFE3FF, 0x8FC4FF)   /* the full ring on the lit "time is up" block */
#define STYLE_USAGE    STYLE_RAMP(0x8FC4FF, 0xB48CFF)   /* the AI limits */
#define STYLE_HOT      STYLE_RAMP(0xFFC56B, 0xFF7A4D)   /* any of them in warning */

/* These two run from the top to the bottom. */
#define STYLE_TEMPERATURE STYLE_RAMP(0xFFE9B8, 0x6FA8FF)   /* warm hours to cold ones */
#define STYLE_RAIN_BAR    STYLE_RAMP(0x5E9BE8, 0x2C4F8C)

/* Old data is dimmed to half by mixing its colours beforehand, never with a see-through layer. `under` is what the content
 * lies on: STYLE_BACKGROUND when its block is dimmed too (block_t.dim), else a colour of the block. */
static inline lv_color_t style_dim(lv_color_t color, lv_color_t under)
{
    return lv_color_mix(color, under, LV_OPA_50);
}

static inline style_ramp_t style_dim_ramp(style_ramp_t ramp, lv_color_t under)
{
    return (style_ramp_t){style_dim(ramp.from, under), style_dim(ramp.to, under)};
}

/* ---- text ---- */

/* The nine text styles. `spacing` is the letter spacing in pixels. */
typedef struct {
    const lv_font_t *font;
    int8_t           spacing;
} style_text_t;

#define STYLE_LABEL   ((style_text_t){&font_medium_20, 0})       /* labels, units, chart axes */
#define STYLE_BODY    ((style_text_t){&font_medium_24, 0})       /* normal text, list rows, buttons, title bar */
#define STYLE_TITLE   ((style_text_t){&font_semibold_30, 0})     /* block titles, medium values, the menu, a % sign */
#define STYLE_LARGE   ((style_text_t){&font_semibold_44, -2})    /* feels-like, time left, route */
#define STYLE_SHORT   ((style_text_t){&font_semibold_56, -3})    /* printer temperatures, ring percent, short messages */
#define STYLE_VALUE   ((style_text_t){&font_semibold_80, -4})    /* the main value or word of a block */
#define STYLE_BIGGEST ((style_text_t){&font_semibold_104, -5})   /* the biggest number of a page: digits and - . : % and the degree sign */
#define STYLE_CODE    ((style_text_t){&font_semibold_104, 4})    /* the digits of a setup code, further apart to read them one by one */
#define STYLE_CLOCK   ((style_text_t){&font_semibold_172, -9})   /* the Home clock: digits, colon, dash */
#define STYLE_BEDSIDE ((style_text_t){&font_semibold_320, -18})  /* the bedside clock: the same characters */

/* ---- icons ---- */

/* The three icon sizes, for icon_create() of text.h. */
typedef enum : uint8_t {
    STYLE_ICON_24 = 24,
    STYLE_ICON_36 = 36,
    STYLE_ICON_72 = 72,
} style_icon_t;

#endif
