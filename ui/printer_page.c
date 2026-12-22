#include "printer_page.h"

#include <stdio.h>
#include <string.h>

#include "src/misc/cache/instance/lv_image_cache.h"

#include "clockfmt.h"
#include "layout.h"
#include "pages.h"
#include "printer/hms.h"
#include "printer/printer.h"
#include "printer/printer_link.h"
#include "records.h"
#include "shell.h"
#include "theme.h"
#include "weather/weather.h"

/* The Printer page of docs/mockups/printer.html: a place for the picture of the plate on the left and one block of
 * numbers on the right (the answer, the bar, the temperatures, the spools of the unit in use). Coordinates are those of
 * the mockup: the tile is 1280 x 452 and the bar covers its top 40 px.
 *
 * The picture of the plate needs a download from Bambu Cloud and a PNG decoder that are not built yet, so the space on
 * the left stays empty (the mockup's rule for a picture that is not there). */
constexpr int L = LAYOUT_MARGIN;           /* left column */
constexpr int R = 396;                     /* right block */
constexpr int RW = LAYOUT_SCREEN_W - LAYOUT_MARGIN - R;
constexpr int FACTS_Y = 286;               /* the quiet facts under the picture */
constexpr int FACTS_STEP = 50;
constexpr int FACTS_W = 320;
constexpr int TITLE_Y = 56;
constexpr int BAR_Y = 244;
constexpr int TEMP_Y = 272;
constexpr int TEMP_STEP = 212;
constexpr int SPOOL_Y = 384;
constexpr int SPOOL_W = 30;
constexpr int SPOOL_H = 46;
constexpr int UNIT_PERIOD_MS = 15'000;     /* a unit chosen by tapping is kept this long, then the one in use returns */
constexpr lv_opa_t STALE_OPA = LV_OPA_50;
constexpr int UNITS_LIST_MAX = PRINTER_TRAYS_MAX / 4 + PRINTER_HT_MAX + 1;

typedef enum : uint8_t { LOADING, LIVE, STALE } state_t;
typedef enum : uint8_t { UNIT_AMS, UNIT_HT, UNIT_EXT } unit_kind_t;
typedef enum : uint8_t { OVER_NONE, OVER_LIST, OVER_DETAIL } over_mode_t;

/* One stop of the spool row: an AMS (four slots), an AMS HT (one) or the spool on the back of the printer. */
typedef struct {
    unit_kind_t           kind;
    int                   index;     /* AMS 0..3, HT 0..3 */
    int                   slots;
    const printer_tray_t *tray;      /* the first slot */
    int8_t                humidity;  /* -1 unknown */
    char                  name[8];   /* "A", "HT B", "Ext" */
} unit_t;

typedef struct {
    const printer_rec_t *r;
    bool                 fahrenheit, h12;
    bool                 have_clock;
    time_rec_t           clock;
} ctx_t;

constexpr int PIC_X = L + 45;              /* the picture of the plate: a 230 px square */
constexpr int PIC_Y = 52;
constexpr int PIC_SIZE = 230;

static struct {
    const plate_pic_t *pic;          /* the picture of the plate, or nullptr */
    lv_image_dsc_t     pic_dsc;
    uint32_t           pic_version;
    lv_obj_t          *pic_img;
    lv_obj_t     *tile, *root, *view;
    lv_obj_t     *over;              /* the warnings list and detail screen, over everything, hidden when closed */
    over_mode_t   mode;
    bool          from_list;         /* the detail screen was opened from the list */
    printer_alert_t al[PRINTER_HMS_MAX + 1];   /* what the list shows */
    size_t        al_n;
    settings_t   *settings;
    lv_obj_t     *empty, *empty_icon, *empty_title, *empty_sub;
    printer_rec_t last;
    bool          attention;
    uint32_t      now_ms;
    int           sel;               /* the unit chosen by tapping, -1 = follow the one in use */
    uint32_t      sel_until;
    struct {
        bool     have;
        uint16_t version;
        uint8_t  state;
        uint32_t clock_key;
        bool     fahrenheit, h12;
        int      sel;
        int      minute;
        uint32_t pic_version;
        uint8_t  link;
    } drawn;
} pp;

/* ---- helpers ---- */

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_clickable(o, false);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    return o;
}

static lv_obj_t *rect(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t color, int radius)
{
    lv_obj_t *o = box(parent, x, y, w, h);
    lv_obj_set_style_bg_color(o, color, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    return o;
}

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *s, int x, int y)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, s);
    lv_obj_set_pos(l, x, y);
    return l;
}

/* A label whose line is centred on `cy`. */
static lv_obj_t *label_c(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *s, int x, int cy)
{
    return label(parent, font, color, s, x, cy - lv_font_get_line_height(font) / 2);
}

static int text_w(lv_obj_t *l)
{
    lv_obj_update_layout(l);
    return lv_obj_get_width(l);
}

static lv_obj_t *icon(lv_obj_t *parent, icon_t id, int px, lv_color_t color, int x, int cy)
{
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, px == 24 ? icons_24[id] : icons_20[id]);
    lv_obj_set_style_image_recolor(img, color, 0);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
    lv_obj_set_pos(img, x, cy - px / 2);
    return img;
}

/* An icon and its word, as the small headings of the numbers ("Nozzle"). Returns the right edge. */
static int heading(lv_obj_t *parent, icon_t id, const char *word, int x, int cy)
{
    icon(parent, id, 20, COL_DIM, x, cy);
    lv_obj_t *l = label_c(parent, FONT_LABEL, COL_DIM, word, x + 28, cy);
    return x + 28 + text_w(l);
}

static void fmt_age(char *buf, size_t cap, uint32_t age_ms)
{
    uint32_t s = age_ms / 1000;
    if (s < 60) {
        snprintf(buf, cap, "%us", (unsigned)s);
    } else if (s < 3600) {
        snprintf(buf, cap, "%um", (unsigned)(s / 60));
    } else {
        snprintf(buf, cap, "%uh", (unsigned)(s / 3600));
    }
}

/* Whole degrees as shown, in the unit the owner chose. */
static int shown_degrees(int16_t celsius, bool fahrenheit)
{
    return weather_degrees((int16_t)(celsius * 10), fahrenheit);
}

/* The first word of a material name ("PLA Basic" becomes "PLA"), for the narrow slots. */
static void first_word(char *dst, size_t cap, const char *src)
{
    size_t n = 0;
    while (src[n] != '\0' && src[n] != ' ' && n + 1 < cap) {
        dst[n] = src[n];
        n++;
    }
    dst[n] = '\0';
}

/* ---- units ---- */

static int collect_units(const printer_rec_t *r, unit_t *out)
{
    int n = 0;
    for (int i = 0; i < PRINTER_TRAYS_MAX / 4; i++) {
        if ((r->units & (1u << i)) == 0) {
            continue;
        }
        out[n] = (unit_t){.kind = UNIT_AMS, .index = i, .slots = 4, .tray = &r->tray[i * 4], .humidity = r->humidity[i]};
        snprintf(out[n].name, sizeof out[n].name, "%c", 'A' + i);
        n++;
    }
    for (int i = 0; i < PRINTER_HT_MAX; i++) {
        int bit = PRINTER_TRAYS_MAX / 4 + i;
        if ((r->units & (1u << bit)) == 0) {
            continue;
        }
        out[n] = (unit_t){.kind = UNIT_HT, .index = i, .slots = 1, .tray = &r->ht[i], .humidity = r->humidity[bit]};
        snprintf(out[n].name, sizeof out[n].name, "HT %c", 'A' + i);
        n++;
    }
    if (r->ext.present) {
        out[n] = (unit_t){.kind = UNIT_EXT, .index = 0, .slots = 1, .tray = &r->ext, .humidity = -1};
        snprintf(out[n].name, sizeof out[n].name, "Ext");
        n++;
    }
    return n;
}

/* Where tray_now points: the unit's place in the list and the slot, or -1 when nothing is known or in use. */
static void active_of(const printer_rec_t *r, const unit_t *u, int n, int *unit, int *slot)
{
    *unit = -1;
    *slot = -1;
    int v = r->tray_now;
    for (int i = 0; i < n; i++) {
        if (v == PRINTER_TRAY_EXTERNAL && u[i].kind == UNIT_EXT) {
            *unit = i;
            *slot = 0;
        } else if (v >= 128 && v < 128 + PRINTER_HT_MAX && u[i].kind == UNIT_HT && u[i].index == v - 128) {
            *unit = i;
            *slot = 0;
        } else if (v >= 0 && v < PRINTER_TRAYS_MAX && u[i].kind == UNIT_AMS && u[i].index == v / 4) {
            *unit = i;
            *slot = v % 4;
        }
    }
}

/* ---- pieces ---- */

/* The spool: a drum with the colour of the filament, the outline teal while it feeds the printer. */
static void spool_icon(lv_obj_t *p, int x, int y, const printer_tray_t *t, bool on)
{
    lv_obj_t *o = rect(p, x, y, SPOOL_W, SPOOL_H, lv_color_hex(0x20242F), 6);
    lv_obj_set_style_border_width(o, 2, 0);
    lv_obj_set_style_border_color(o, on ? COL_COOL : lv_color_hex(0x3A4152), 0);
    if (t != nullptr && t->present && t->has_color) {
        rect(p, x + 7, y + 7, 16, 32, lv_color_hex(t->rgb), 2);
        for (int lx = 11; lx < 23; lx += 4) {
            lv_obj_t *g = rect(p, x + lx, y + 8, 2, 30, lv_color_black(), 0);
            lv_obj_set_style_bg_opa(g, LV_OPA_30, 0);
        }
    } else if (t != nullptr && t->present) {
        rect(p, x + 7, y + 7, 16, 32, COL_FAINT, 2);
    } else {
        lv_obj_t *e = box(p, x + 7, y + 7, 16, 32);
        lv_obj_set_style_border_width(e, 1, 0);
        lv_obj_set_style_border_color(e, COL_FAINT, 0);
        lv_obj_set_style_radius(e, 2, 0);
    }
}

/* One slot: the spool and two lines. `lab` is the slot name ("A1", "1" or nothing), `narrow` keeps the first word of
 * the material. */
static void slot_view(lv_obj_t *p, int x, int y, int w, const printer_tray_t *t, const char *lab, bool on, bool narrow)
{
    spool_icon(p, x, y, t, on);
    int tx = x + SPOOL_W + 14;
    int l1 = y + 10;   /* line centres: two lines of a 1.2 line height, centred on the spool */
    int l2 = y + 37;
    if (t == nullptr || !t->present) {
        label_c(p, FONT_TEXT, COL_DIM, lab, tx, l1);
        label_c(p, FONT_LABEL, COL_FAINT, "Empty", tx, l2);
        return;
    }
    int cx = tx;
    if (lab[0] != '\0') {
        lv_obj_t *s = label_c(p, FONT_TEXT, COL_DIM, lab, cx, l1);
        cx += text_w(s) + 8;
    }
    if (t->bambu) {
        icon(p, ICON_BAMBU, 20, COL_TEXT, cx, l1);
        cx += 26;
    }
    char nm[PRINTER_TRAY_NAME_MAX];
    const char *full = t->name[0] != '\0' ? t->name : t->type;
    if (narrow) {
        first_word(nm, sizeof nm, full);
    } else {
        snprintf(nm, sizeof nm, "%s", full);
    }
    lv_obj_t *n = label_c(p, FONT_TEXT, COL_TEXT, nm, cx, l1);
    int room = x + w - 12 - cx;
    if (text_w(n) > room) {
        first_word(nm, sizeof nm, full);   /* "PLA Basic" does not fit: "PLA" does */
        lv_label_set_text(n, nm);
    }
    if (text_w(n) > room) {
        lv_label_set_long_mode(n, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(n, room);
    }
    if (t->remain >= 0) {
        char b[8];
        snprintf(b, sizeof b, "%d%%", t->remain);
        lv_obj_t *pc = label_c(p, FONT_TEXT, t->remain <= 10 ? COL_WARN : COL_TEXT, b, tx, l2);
        if (on) {
            label_c(p, FONT_LABEL, COL_COOL, "In use", tx + text_w(pc) + 10, l2);
        }
    } else if (on) {
        label_c(p, FONT_LABEL, COL_COOL, "In use", tx, l2);
    }
}

static void bar_view(lv_obj_t *p, int pct, lv_color_t color)
{
    rect(p, R, BAR_Y, RW, 12, lv_color_hex(0x252A38), 6);
    if (pct > 0) {
        rect(p, R, BAR_Y, RW * pct / 100, 12, color, 6);
    }
}

/* print.stg_cur while the printer is printing but not laying plastic yet; the ids are those of Bambu Studio. The paused
 * stages are left out: they put the printer in the paused state, which the page shows itself. */
static const char *stage_name(int code)
{
    switch (code) {
    case 1:  return "Levelling the bed";
    case 2:  return "Heating the bed";
    case 3:  return "Sweeping the axes";
    case 4:  return "Changing filament";
    case 7:  return "Heating the nozzle";
    case 8:
    case 19: return "Calibrating flow";
    case 9:  return "Scanning the bed";
    case 10: return "Inspecting layer 1";
    case 11: return "Detecting the plate";
    case 12:
    case 18: return "Calibrating lidar";
    case 13: return "Homing";
    case 14: return "Cleaning the nozzle";
    case 15: return "Checking temperature";
    case 22: return "Unloading filament";
    case 24: return "Loading filament";
    case 29: return "Cooling the chamber";
    case 40: return "Levelling the hot bed";
    case 49: return "Heating the chamber";
    case 50: return "Cooling the bed";
    case 52: return "Checking material";
    case 54: return "Waiting for the bed";
    case 63: return "Waiting for the chamber";
    case 64: return "Preparing the hotend";
    case 69: return "Cooling the nozzle";
    case 76: return "Pre-extruding";
    case 77: return "Preparing the AMS";
    default: return "";
    }
}

static const char *speed_name(int level)
{
    static const char *const N[] = {"Silent", "Standard", "Sport", "Ludicrous"};
    return level >= 1 && level <= 4 ? N[level - 1] : "";
}

/* Left column: the quiet facts under the picture. */
static void facts_view(lv_obj_t *p, const printer_rec_t *r)
{
    struct {
        icon_t id;
        const char *word;
        char value[16];
    } f[3] = {{ICON_SPEED, "Speed", ""}, {ICON_NOZZLE, "Nozzle", ""}, {ICON_FAN, "Part fan", ""}};
    snprintf(f[0].value, sizeof f[0].value, "%s", speed_name(r->speed));
    if (r->nozzle_mm100 > 0) {
        snprintf(f[1].value, sizeof f[1].value, "%d.%d mm", r->nozzle_mm100 / 100, r->nozzle_mm100 / 10 % 10);
    }
    if (r->fan >= 0) {
        snprintf(f[2].value, sizeof f[2].value, r->fan == 0 ? "off" : "%d%%", r->fan);
    }
    int row = 0;
    for (int i = 0; i < 3; i++) {
        if (f[i].value[0] == '\0') {
            continue;
        }
        int cy = FACTS_Y + row * FACTS_STEP + 16;
        heading(p, f[i].id, f[i].word, L, cy);
        lv_obj_t *v = label_c(p, FONT_TEXT, COL_TEXT, f[i].value, 0, cy);
        lv_obj_set_x(v, L + FACTS_W - text_w(v));
        row++;
    }
}

/* One temperature of the row: the heading, the value and a line under it. */
static void temp_view(lv_obj_t *p, int col, icon_t id, const char *word, int16_t v, int16_t target, const char *sub,
                      bool fahrenheit)
{
    if (v == PRINTER_NONE) {
        return;
    }
    int x = R + col * TEMP_STEP;
    bool heating = target != PRINTER_NONE && target > 0 && v < target - 2;
    heading(p, id, word, x, TEMP_Y + 14);
    char b[24];
    snprintf(b, sizeof b, "%d\xC2\xB0", shown_degrees(v, fahrenheit));
    label_c(p, FONT_VALUE, heating ? COL_WARN : COL_TEXT, b, x, TEMP_Y + 50);
    if (sub != nullptr) {
        label_c(p, FONT_LABEL, COL_DIM, sub, x, TEMP_Y + 82);
    } else if (target != PRINTER_NONE && target > 0) {
        snprintf(b, sizeof b, "to %d\xC2\xB0", shown_degrees(target, fahrenheit));
        label_c(p, FONT_LABEL, COL_DIM, b, x, TEMP_Y + 82);
    } else {
        label_c(p, FONT_LABEL, COL_DIM, "off", x, TEMP_Y + 82);
    }
}

/* "done at 12:04", or "tomorrow 01:12" when it passes midnight. Empty when the clock is not set. */
static void done_at(char *buf, size_t cap, const ctx_t *c, int32_t minutes)
{
    buf[0] = '\0';
    if (!c->have_clock || minutes < 0) {
        return;
    }
    int total = c->clock.hour * 60 + c->clock.minute + (int)minutes;
    bool tomorrow = total >= 24 * 60;
    total %= 24 * 60;
    char t[16], suffix[4];
    clockfmt_time(t, sizeof t, suffix, sizeof suffix, total / 60, total % 60, !c->h12);
    snprintf(buf, cap, "done %s%s%s%s", tomorrow ? "tomorrow " : "at ", t, suffix[0] ? " " : "", suffix);
}

/* A number made of a big part and small units, e.g. 1 h 23 m. Returns the right edge. */
static int duration_view(lv_obj_t *p, int x, int cy, int32_t m)
{
    char b[8];
    int cx = x;
    lv_obj_t *l;
    if (m >= 60) {
        snprintf(b, sizeof b, "%d", (int)(m / 60));
        l = label_c(p, FONT_DRUM, COL_TEXT, b, cx, cy);
        cx += text_w(l) + 4;
        l = label_c(p, FONT_VALUE, COL_DIM, "h", cx, cy + 10);
        cx += text_w(l) + 10;
        snprintf(b, sizeof b, "%02d", (int)(m % 60));
    } else {
        snprintf(b, sizeof b, "%d", (int)m);
    }
    l = label_c(p, FONT_DRUM, COL_TEXT, b, cx, cy);
    cx += text_w(l) + 4;
    l = label_c(p, FONT_VALUE, COL_DIM, "m", cx, cy + 10);
    return cx + text_w(l);
}

static void unit_click(lv_event_t *e)
{
    (void)e;
    unit_t u[UNITS_LIST_MAX];
    int n = collect_units(&pp.last, u);
    if (n < 2) {
        return;
    }
    int au, as;
    active_of(&pp.last, u, n, &au, &as);
    int cur = pp.sel >= 0 && pp.sel < n ? pp.sel : (au >= 0 ? au : 0);
    pp.sel = (cur + 1) % n;
    pp.sel_until = pp.now_ms + UNIT_PERIOD_MS;
    pp.drawn.have = false;   /* drawn again on the next refresh */
}

/* Temperatures, then the unit in use. */
static void machine_view(lv_obj_t *p, const ctx_t *c)
{
    const printer_rec_t *r = c->r;
    unit_t u[UNITS_LIST_MAX];
    int n = collect_units(r, u);
    int au, as;
    active_of(r, u, n, &au, &as);
    if (!printer_active(r)) {
        au = as = -1;   /* nothing feeds the printer when it is not printing */
    }
    int ui = n == 0 ? -1 : (pp.sel >= 0 && pp.sel < n ? pp.sel : (au >= 0 ? au : 0));

    int col = 0;
    temp_view(p, col++, ICON_NOZZLE, "Nozzle", r->nozzle, r->nozzle_target, nullptr, c->fahrenheit);
    temp_view(p, col++, ICON_BED, "Bed", r->bed, r->bed_target, nullptr, c->fahrenheit);
    temp_view(p, col++, ICON_TEMP, "Chamber", r->chamber, PRINTER_NONE, "now", c->fahrenheit);
    if (ui >= 0 && u[ui].kind != UNIT_EXT && u[ui].humidity >= 0) {
        int x = R + col * TEMP_STEP;
        char b[24];
        snprintf(b, sizeof b, u[ui].kind == UNIT_HT ? "AMS-%s" : "AMS %s", u[ui].name);
        heading(p, ICON_DROP, b, x, TEMP_Y + 14);
        snprintf(b, sizeof b, "%d%%", u[ui].humidity);
        label_c(p, FONT_VALUE, COL_TEXT, b, x, TEMP_Y + 50);
        label_c(p, FONT_LABEL, COL_DIM, "humidity", x, TEMP_Y + 82);
    }
    if (ui < 0) {
        return;
    }

    const unit_t *s = &u[ui];
    bool many = n > 1;
    int on_slot = ui == au ? as : -1;
    if (s->slots == 1) {
        bool on = ui == au;
        spool_icon(p, R, SPOOL_Y, s->tray, on);
        int tx = R + SPOOL_W + 14;
        lv_obj_t *nm = label_c(p, FONT_TEXT, COL_DIM, s->kind == UNIT_EXT ? "External" : s->name, tx, SPOOL_Y + 10);
        int cx = tx + text_w(nm) + 8;
        if (s->tray->present) {
            if (s->tray->bambu) {
                icon(p, ICON_BAMBU, 20, COL_TEXT, cx, SPOOL_Y + 10);
                cx += 26;
            }
            label_c(p, FONT_TEXT, COL_TEXT, s->tray->name[0] ? s->tray->name : s->tray->type, cx, SPOOL_Y + 10);
            lv_obj_t *second;
            if (s->kind == UNIT_EXT || s->tray->remain < 0) {
                second = label_c(p, FONT_LABEL, COL_DIM, "no amount sensor", tx, SPOOL_Y + 37);
            } else {
                char b[8];
                snprintf(b, sizeof b, "%d%%", s->tray->remain);
                second = label_c(p, FONT_TEXT, s->tray->remain <= 10 ? COL_WARN : COL_TEXT, b, tx, SPOOL_Y + 37);
            }
            if (on) {
                label_c(p, FONT_LABEL, COL_COOL, "In use", tx + text_w(second) + 10, SPOOL_Y + 37);
            }
        } else {
            label_c(p, FONT_LABEL, COL_FAINT, "Empty", tx, SPOOL_Y + 37);
        }
    } else {
        int sw = many ? 184 : 212;
        for (int i = 0; i < 4; i++) {
            char lab[4];
            if (many) {
                snprintf(lab, sizeof lab, "%d", i + 1);
            } else {
                snprintf(lab, sizeof lab, "%s%d", s->name, i + 1);
            }
            slot_view(p, R + i * sw, SPOOL_Y, sw - 12, &s->tray[i], lab, i == on_slot, many);
        }
    }
    if (many) {
        char b[12];
        snprintf(b, sizeof b, "%d/%d", ui + 1, n);
        lv_obj_t *pg = label_c(p, FONT_TEXT, COL_TEXT, b, 0, SPOOL_Y + 24);
        int w = text_w(pg);
        int right = R + RW;
        lv_obj_set_x(pg, right - 26 - w);
        lv_obj_t *lc = icon(p, ICON_CHEV, 20, COL_DIM, right - 26 - w - 26, SPOOL_Y + 24);
        lv_image_set_pivot(lc, 10, 10);
        lv_image_set_rotation(lc, 1800);
        icon(p, ICON_CHEV, 20, COL_DIM, right - 20, SPOOL_Y + 24);
        lv_obj_t *hit = box(p, R, SPOOL_Y - 8, RW, SPOOL_H + 16);
        lv_obj_set_clickable(hit, true);
        lv_obj_add_event_cb(hit, unit_click, LV_EVENT_CLICKED, nullptr);
    }
}

/* ---- the idle overview: every unit on its own row ---- */

static void overview_view(lv_obj_t *p, const ctx_t *c, const unit_t *u, int n)
{
    const printer_rec_t *r = c->r;
    /* temperatures move to the left, under where the picture is */
    struct {
        icon_t id;
        const char *word;
        int16_t v;
    } t[3] = {{ICON_NOZZLE, "Nozzle", r->nozzle}, {ICON_BED, "Bed", r->bed}, {ICON_TEMP, "Chamber", r->chamber}};
    int row = 0;
    for (int i = 0; i < 3; i++) {
        if (t[i].v == PRINTER_NONE) {
            continue;
        }
        int cy = 300 + row * 46 + 16;
        heading(p, t[i].id, t[i].word, L, cy);
        char b[16];
        snprintf(b, sizeof b, "%d\xC2\xB0", shown_degrees(t[i].v, c->fahrenheit));
        lv_obj_t *v = label_c(p, FONT_TEXT, COL_TEXT, b, 0, cy);
        lv_obj_set_x(v, L + FACTS_W - text_w(v));
        row++;
    }

    lv_obj_t *rd = label_c(p, FONT_VALUE, COL_TEXT, "Ready", R, 52 + 18);
    if (r->file[0] != '\0') {
        char b[PRINTER_FILE_MAX + 8];
        snprintf(b, sizeof b, "Last: %s", r->file);
        lv_obj_t *f = label_c(p, FONT_TEXT, COL_DIM, b, R + text_w(rd) + 24, 52 + 18);
        lv_label_set_long_mode(f, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(f, 640);
    }

    int y = 104;
    int ht = 0;
    for (int i = 0; i < n; i++) {
        if (u[i].kind != UNIT_AMS) {
            continue;
        }
        label_c(p, FONT_TEXT, COL_DIM, u[i].name, R, y + 24);
        for (int s = 0; s < 4; s++) {
            slot_view(p, R + 48 + s * 176, y, 176 - 12, &u[i].tray[s], "", false, true);
        }
        if (u[i].humidity >= 0) {
            char b[8];
            snprintf(b, sizeof b, "%d%%", u[i].humidity);
            lv_obj_t *h = label_c(p, FONT_TEXT, COL_TEXT, b, 0, y + 24);
            int w = text_w(h);
            lv_obj_set_x(h, R + RW - w);
            icon(p, ICON_DROP, 20, COL_DIM, R + RW - w - 28, y + 24);
        }
        y += 66;
    }
    for (int i = 0; i < n; i++) {
        ht += u[i].kind != UNIT_AMS ? 1 : 0;
    }
    if (ht > 0) {
        bool any_ht = false;
        for (int i = 0; i < n; i++) {
            any_ht = any_ht || u[i].kind == UNIT_HT;
        }
        if (any_ht) {
            label_c(p, FONT_TEXT, COL_DIM, "HT", R, y + 24);
        }
        int pitch = 800 / ht < 176 ? 800 / ht : 176;
        int k = 0;
        for (int i = 0; i < n; i++) {
            if (u[i].kind == UNIT_AMS) {
                continue;
            }
            int x = R + 48 + k * pitch;
            const printer_tray_t *tr = u[i].tray;
            if (u[i].kind == UNIT_EXT) {
                spool_icon(p, x, y, tr, false);
                char nm[PRINTER_TRAY_NAME_MAX];
                first_word(nm, sizeof nm, tr->name[0] ? tr->name : tr->type);
                label_c(p, FONT_TEXT, COL_TEXT, nm, x + SPOOL_W + 14, y + 10);
                label_c(p, FONT_LABEL, COL_DIM, "External", x + SPOOL_W + 14, y + 37);
            } else {
                slot_view(p, x, y, pitch - 12, tr, "", false, true);
            }
            k++;
        }
    }
}

/* ---- warnings: the chip on the page, the list over it and the detail screen (docs/mockups/printer.html, "Warnings") ---- */

constexpr int OVER_ROW_H = 72;
constexpr int OVER_HEAD_H = 64;
constexpr int OVER_SHEET_X = LAYOUT_MARGIN;
constexpr int OVER_SHEET_Y = 48;
constexpr int OVER_SHEET_H = 392;
constexpr int QR_BOX = 260;
constexpr int QR_PAD = 16;
constexpr int CHIP_MAX_W = 330;            /* the room for the chip in the title row */

static void tint(lv_obj_t *tile);

static lv_color_t alert_col(hms_sev_t sev)
{
    return sev == HMS_COMMON ? COL_WARN : sev == HMS_INFO ? COL_DIM : COL_HOT;
}

static void over_list(void);
static void over_detail(const printer_alert_t *a, bool from_list);

/* Closes the list or the detail screen and gives the top bar back. */
static void over_close(void)
{
    if (pp.mode == OVER_NONE) {
        return;
    }
    bool bar = pp.mode == OVER_DETAIL;
    pp.mode = OVER_NONE;
    lv_obj_clean(pp.over);
    lv_obj_set_hidden(pp.over, true);
    if (bar) {
        shell_bar_subpage("Warning", nullptr);
    }
}

/* Tapping the list's dim background, its X or a row changes what is on screen, which deletes the object that is
 * handling the tap, so these run after the event. */
static void async_close(void *unused)
{
    (void)unused;
    over_close();
}

static void async_row(void *row)
{
    int i = (int)(intptr_t)row;
    if (pp.mode == OVER_LIST && i >= 0 && (size_t)i < pp.al_n) {
        over_detail(&pp.al[i], true);
    }
}

static void tap_close(lv_event_t *e)
{
    (void)e;
    lv_async_call(async_close, nullptr);
}

static void tap_row(lv_event_t *e)
{
    lv_async_call(async_row, lv_event_get_user_data(e));
}

static void detail_back(void)
{
    if (pp.from_list && pp.al_n > 1) {
        pp.mode = OVER_NONE;   /* the bar is handed back here, then the list opens */
        shell_bar_subpage("Warning", nullptr);
        over_list();
    } else {
        over_close();
    }
}

static void over_detail(const printer_alert_t *a, bool from_list)
{
    printer_alert_t d = *a;   /* `a` may point into what is cleaned below */
    lv_obj_clean(pp.over);
    lv_obj_set_hidden(pp.over, false);
    pp.mode = OVER_DETAIL;
    pp.from_list = from_list;
    shell_bar_subpage("Warning", detail_back);

    lv_obj_t *s = box(pp.over, 0, 0, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    tint(s);
    lv_obj_set_clickable(s, true);   /* nothing under it may be tapped */
    lv_color_t col = alert_col(d.sev);
    icon(s, ICON_WARN, 24, col, L, 114);
    char b[48];
    hms_title(&d, b, sizeof b);
    lv_obj_t *t = label(s, FONT_VALUE, COL_TEXT, b, L + 40, 96);
    lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(t, 720);
    snprintf(b, sizeof b, "%s - %s", d.part, d.is_error ? "Print error" : hms_sev_name(d.sev));
    label(s, FONT_TEXT, COL_DIM, b, L + 40, 144);
    label(s, FONT_TEXT, COL_DIM, d.code, L + 40, 184);
    /* Bambu's own sentence when it has one (up to three lines), else a line that says there is none */
    char why[160];
    (void)hms_detail(&d, why, sizeof why);
    lv_obj_t *n = label(s, FONT_TEXT, COL_TEXT, why[0] != '\0' ? why : "Bambu has no description for this code. Scan it to see their page.",
                        L + 40, 236);
    if (why[0] == '\0') {
        lv_obj_set_style_text_color(n, COL_DIM, 0);
    }
    lv_label_set_long_mode(n, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(n, 680, 3 * lv_font_get_line_height(FONT_TEXT));

    lv_obj_t *qb = rect(s, 900, 84, QR_BOX, QR_BOX, lv_color_hex(0xE6EAF0), 10);
    char url[HMS_URL_MAX];
    (void)hms_url(&d, url, sizeof url);
    lv_obj_t *qr = lv_qrcode_create(qb);
    lv_qrcode_set_size(qr, QR_BOX - 2 * QR_PAD);
    lv_qrcode_set_dark_color(qr, lv_color_hex(0x0E1116));
    lv_qrcode_set_light_color(qr, lv_color_hex(0xE6EAF0));
    (void)lv_qrcode_update(qr, url, (uint32_t)strlen(url));
    lv_obj_set_pos(qr, QR_PAD, QR_PAD);
    lv_obj_t *cap = label(s, FONT_LABEL, COL_DIM, "Scan to learn more", 0, 358);
    lv_obj_set_x(cap, 900 + QR_BOX / 2 - text_w(cap) / 2);
}

/* The list: one row per alert, four and a bit visible, scrolling when there are more. */
static void over_list(void)
{
    pp.al_n = printer_alerts(&pp.last, pp.al, PRINTER_HMS_MAX + 1);
    if (pp.al_n == 0) {
        over_close();
        return;
    }
    lv_obj_clean(pp.over);
    lv_obj_set_hidden(pp.over, false);
    pp.mode = OVER_LIST;

    lv_obj_t *dim = rect(pp.over, 0, LAYOUT_BAR_H, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H - LAYOUT_BAR_H, lv_color_hex(0x05060B), 0);
    lv_obj_set_style_bg_opa(dim, LV_OPA_60, 0);
    lv_obj_set_clickable(dim, true);
    lv_obj_add_event_cb(dim, tap_close, LV_EVENT_CLICKED, nullptr);

    int w = LAYOUT_SCREEN_W - 2 * OVER_SHEET_X;
    lv_obj_t *sh = rect(pp.over, OVER_SHEET_X, OVER_SHEET_Y, w, OVER_SHEET_H, lv_color_hex(0x090C1A), 14);
    lv_obj_set_style_bg_opa(sh, LV_OPA_90, 0);
    lv_obj_set_style_border_width(sh, 1, 0);
    lv_obj_set_style_border_color(sh, lv_color_hex(0x2A2E3E), 0);
    lv_obj_set_clickable(sh, true);   /* a tap on the sheet itself does nothing, it must not reach the dim background */

    /* the same count as the chip on the page: warnings, then the notices that are not counted there */
    int warns = printer_warning_count(&pp.last);
    int notes = (int)pp.al_n - warns;
    char cnt[40];
    if (notes > 0 && warns > 0) {
        snprintf(cnt, sizeof cnt, "%d warning%s, %d notice%s", warns, warns == 1 ? "" : "s", notes, notes == 1 ? "" : "s");
    } else if (notes > 0) {
        snprintf(cnt, sizeof cnt, "%d notice%s", notes, notes == 1 ? "" : "s");
    } else {
        snprintf(cnt, sizeof cnt, "%d warning%s", warns, warns == 1 ? "" : "s");
    }
    label_c(sh, FONT_TEXT, COL_TEXT, cnt, 28, OVER_HEAD_H / 2);
    lv_obj_t *x = box(sh, w - OVER_HEAD_H - 2, 0, OVER_HEAD_H, OVER_HEAD_H);
    icon(x, ICON_CLOSE, 24, COL_TEXT, OVER_HEAD_H / 2 - 12, OVER_HEAD_H / 2);
    lv_obj_set_clickable(x, true);
    lv_obj_add_event_cb(x, tap_close, LV_EVENT_CLICKED, nullptr);

    int view_h = OVER_SHEET_H - OVER_HEAD_H - 2;
    lv_obj_t *list = box(sh, 0, OVER_HEAD_H, w - 2, view_h);
    lv_obj_set_scrollable(list, true);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(list, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(list, 2, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(list, 6, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(list, COL_DIM, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(list, LV_OPA_COVER, LV_PART_SCROLLBAR);
    lv_obj_set_clickable(list, true);
    rect(sh, 0, OVER_HEAD_H - 1, w - 2, 1, lv_color_hex(0x2A2E3E), 0);

    for (size_t i = 0; i < pp.al_n; i++) {
        const printer_alert_t *a = &pp.al[i];
        lv_obj_t *row = box(list, 0, (int)i * OVER_ROW_H, w - 2, OVER_ROW_H);
        lv_obj_set_clickable(row, true);
        lv_obj_add_event_cb(row, tap_row, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        icon(row, ICON_WARN, 24, alert_col(a->sev), 28, OVER_ROW_H / 2);
        char t[48];
        hms_title(a, t, sizeof t);
        lv_obj_t *tl = label_c(row, FONT_TEXT, COL_TEXT, t, 76, 22);
        lv_label_set_long_mode(tl, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(tl, w - 76 - 90);
        char sub[48];
        snprintf(sub, sizeof sub, "%s - %s", a->part, a->is_error ? "Print error" : hms_sev_name(a->sev));
        label_c(row, FONT_LABEL, COL_DIM, sub, 76, 50);
        icon(row, ICON_CHEV, 24, COL_DIM, w - 2 - 28 - 24, OVER_ROW_H / 2);
    }
}

/* The record changed: what the list shows follows it, and the screens close when nothing is left. */
static void over_sync(void)
{
    if (pp.mode == OVER_LIST) {
        printer_alert_t now[PRINTER_HMS_MAX + 1];
        size_t n = printer_alerts(&pp.last, now, PRINTER_HMS_MAX + 1);
        bool same = n == pp.al_n;
        for (size_t i = 0; same && i < n; i++) {
            same = now[i].is_error == pp.al[i].is_error && now[i].attr == pp.al[i].attr && now[i].num == pp.al[i].num;
        }
        if (!same) {
            over_list();
        }
    }
}

/* A tap on the chip: the one warning, or the list when there are several. */
static void chip_click(lv_event_t *e)
{
    (void)e;
    printer_alert_t al[PRINTER_HMS_MAX + 1];
    size_t n = printer_alerts(&pp.last, al, PRINTER_HMS_MAX + 1);
    if (n == 1) {
        over_detail(&al[0], false);
    } else if (n > 1) {
        over_list();
    }
}

/* ---- the page ---- */

static void alerts_view(lv_obj_t *p, const printer_rec_t *r)
{
    printer_alert_t al[PRINTER_HMS_MAX + 1];
    size_t n = printer_alerts(r, al, PRINTER_HMS_MAX + 1);
    int warns = printer_warning_count(r);
    int right = R + RW;
    if (r->door == 1) {
        lv_obj_t *d = label_c(p, FONT_TEXT, COL_WARN, "Door open", 0, TITLE_Y + 18);
        right -= text_w(d);
        lv_obj_set_x(d, right);
        right -= 24;
    }
    if (n == 0) {
        return;
    }
    /* "Nozzle clogged", or how many when there are several; red for warnings, amber when there are only notices */
    char b[48];
    if (n == 1) {
        hms_title(&al[0], b, sizeof b);
    } else if (warns > 0) {
        snprintf(b, sizeof b, "%d warning%s", warns, warns == 1 ? "" : "s");
    } else {
        snprintf(b, sizeof b, "%u notices", (unsigned)n);
    }
    lv_color_t col = warns > 0 ? COL_HOT : COL_WARN;
    int cy = TITLE_Y + 18;
    int chev_x = right - 20;
    icon(p, ICON_CHEV, 20, COL_DIM, chev_x, cy);
    lv_obj_t *e = label_c(p, FONT_TEXT, col, b, 0, cy);
    lv_label_set_long_mode(e, LV_LABEL_LONG_MODE_DOTS);
    int maxw = CHIP_MAX_W - 24 - 8 - 20 - 8 - (r->door == 1 ? 130 : 0);
    int w = text_w(e);
    if (w > maxw) {
        lv_obj_set_width(e, maxw);
        w = maxw;
    }
    int ex = chev_x - 8 - w;
    lv_obj_set_x(e, ex);
    int ix = ex - 8 - 24;
    icon(p, ICON_WARN, 24, col, ix, cy);
    lv_obj_t *hit = box(p, ix - 12, cy - 30, right + 8 - (ix - 12), 60);
    lv_obj_set_clickable(hit, true);
    lv_obj_add_event_cb(hit, chip_click, LV_EVENT_CLICKED, nullptr);
}

static void right_text(lv_obj_t *p, const char *s, lv_color_t color)
{
    lv_obj_t *l = label_c(p, FONT_TEXT, color, s, 0, TITLE_Y + 18);
    lv_obj_set_x(l, R + RW - text_w(l));
}

static void file_title(lv_obj_t *p, const printer_rec_t *r, bool last, int max_w)
{
    if (r->file[0] == '\0') {
        return;
    }
    int x = R;
    if (last) {
        lv_obj_t *pre = label_c(p, FONT_VALUE, COL_DIM, "Last:", x, TITLE_Y + 18);
        x += text_w(pre) + 10;
        max_w -= text_w(pre) + 10;
    }
    lv_obj_t *f = label_c(p, FONT_VALUE, COL_TEXT, r->file, x, TITLE_Y + 18);
    lv_label_set_long_mode(f, LV_LABEL_LONG_MODE_DOTS);
    if (text_w(f) > max_w) {
        lv_obj_set_width(f, max_w);
    }
}

/* The big word of a print that is not under way: FAILED, READY, DONE. */
static void word_view(lv_obj_t *p, const char *word, lv_color_t color)
{
    lv_obj_t *l = label(p, FONT_HERO, color, word, R, 96);
    lv_obj_set_style_text_letter_space(l, -2, 0);
}

static void page_view(lv_obj_t *p, const ctx_t *c)
{
    const printer_rec_t *r = c->r;
    unit_t u[UNITS_LIST_MAX];
    int n = collect_units(r, u);
    bool idle = r->state == PRINTER_IDLE || r->state == PRINTER_STATE_UNKNOWN;
    if (idle && n > 1) {
        overview_view(p, c, u, n);
        return;
    }
    facts_view(p, r);

    printer_alert_t scratch[PRINTER_HMS_MAX + 1];
    bool alert = printer_alerts(r, scratch, PRINTER_HMS_MAX + 1) != 0 || r->door == 1;
    const char *stage = "";
    lv_color_t stage_col = COL_DIM;
    if (r->state == PRINTER_PAUSED) {
        stage = "Paused";
        stage_col = COL_WARN;
    } else if (printer_active(r)) {
        stage = stage_name(r->stage);
        if (stage[0] == '\0' && r->state == PRINTER_PREPARE) {
            stage = "Preparing";
        }
    }
    if (alert) {
        alerts_view(p, r);
    } else if (stage[0] != '\0') {
        right_text(p, stage, stage_col);
    }
    file_title(p, r, idle, alert || stage[0] != '\0' ? 520 : RW);

    if (printer_active(r) || r->state == PRINTER_FINISHED) {
        bool done = r->state == PRINTER_FINISHED;
        if (done) {
            word_view(p, "DONE", COL_COOL);
        } else if (r->percent >= 0) {
            char b[8];
            snprintf(b, sizeof b, "%d", r->percent);
            lv_obj_t *num = label(p, FONT_HERO, COL_TEXT, b, R, 100);
            lv_obj_set_style_text_letter_space(num, -2, 0);
            label(p, FONT_VALUE, COL_COOL, "%", R + text_w(num) + 6, 100 + 70);
        } else {
            word_view(p, "--", COL_DIM);
        }
        if (!done) {
            heading(p, ICON_CLOCK, "Time left", R + 330, 108 + 10);
            if (r->remaining_min >= 0) {
                duration_view(p, R + 330, 108 + 54, r->remaining_min);
                char b[40];
                done_at(b, sizeof b, c, r->remaining_min);
                if (b[0] != '\0') {
                    label_c(p, FONT_LABEL, COL_DIM, b, R + 330, 108 + 96);
                }
            } else {
                label_c(p, FONT_DRUM, COL_DIM, "--", R + 330, 108 + 54);
            }
            label_c(p, FONT_LABEL, COL_DIM, "Layer", R + 640, 108 + 10);
            if (r->layer >= 0) {
                char b[16];
                snprintf(b, sizeof b, "%d", r->layer);
                label_c(p, FONT_DRUM, COL_TEXT, b, R + 640, 108 + 54);
                if (r->total_layers > 0) {
                    snprintf(b, sizeof b, "of %d", r->total_layers);
                    label_c(p, FONT_LABEL, COL_DIM, b, R + 640, 108 + 96);
                }
            } else {
                label_c(p, FONT_DRUM, COL_DIM, "--", R + 640, 108 + 54);
            }
        } else if (r->total_layers > 0) {
            char b[40];
            snprintf(b, sizeof b, "%d layers", r->total_layers);
            label_c(p, FONT_TEXT, COL_DIM, b, R, 206 + 14);
        }
        bar_view(p, done ? 100 : (r->percent < 0 ? 0 : r->percent), COL_COOL);
    } else if (r->state == PRINTER_FAILED) {
        word_view(p, "FAILED", COL_HOT);
        if (r->layer >= 0 && r->total_layers > 0) {
            char b[48];
            snprintf(b, sizeof b, "Stopped at layer %d of %d", r->layer, r->total_layers);
            label_c(p, FONT_TEXT, COL_DIM, b, R, 206 + 14);
        }
        if (r->percent >= 0) {
            bar_view(p, r->percent, COL_HOT);
        }
    } else if (idle) {
        word_view(p, r->state == PRINTER_IDLE ? "READY" : "--", r->state == PRINTER_IDLE ? COL_TEXT : COL_DIM);
        if (r->state == PRINTER_IDLE) {
            label_c(p, FONT_TEXT, COL_DIM, "Nothing printing", R, 206 + 14);
        }
    }
    machine_view(p, c);
}

/* ---- the picture of the plate ---- */

void printer_page_set_picture(const plate_pic_t *pic)
{
    pp.pic = pic;
}

/* Shows the PNG, scaled to fit the square; follows the picture when it changes. Dimmed when nothing is printing. */
static void update_picture(bool have, bool dim)
{
    size_t len = 0;
    uint32_t version = 0;
    const uint8_t *png = pp.pic != nullptr ? plate_pic_get(pp.pic, &len, &version) : nullptr;
    if (png == nullptr || !have) {
        lv_obj_set_hidden(pp.pic_img, true);
        pp.pic_version = version;
        return;
    }
    if (version != pp.pic_version || lv_obj_is_hidden(pp.pic_img)) {
        pp.pic_version = version;
        lv_image_cache_drop(&pp.pic_dsc);
        pp.pic_dsc = (lv_image_dsc_t){.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RAW},
                                      .data_size = (uint32_t)len, .data = png};
        lv_image_header_t info;
        if (lv_image_decoder_get_info(&pp.pic_dsc, &info) != LV_RESULT_OK || info.w == 0 || info.h == 0) {
            lv_obj_set_hidden(pp.pic_img, true);   /* not a picture this build can read: leave the space empty */
            return;
        }
        int side = info.w > info.h ? info.w : info.h;
        int scale = 256 * PIC_SIZE / side;
        lv_image_set_src(pp.pic_img, &pp.pic_dsc);
        lv_image_set_pivot(pp.pic_img, 0, 0);
        lv_image_set_scale(pp.pic_img, scale);
        lv_obj_set_pos(pp.pic_img, PIC_X + (PIC_SIZE - info.w * scale / 256) / 2, PIC_Y + (PIC_SIZE - info.h * scale / 256) / 2);
    }
    lv_obj_set_style_opa(pp.pic_img, dim ? LV_OPA_40 : LV_OPA_COVER, 0);
    lv_obj_set_hidden(pp.pic_img, false);
}

/* ---- the screen without data ---- */

/* The words of the screen without data, by what the printer link is doing. */
static void place_empty(printer_link_state_t ls)
{
    const char *title = "Looking for the printer", *sub = "Waiting for its first report";
    icon_t ic = ICON_PRINTER;
    switch (ls) {
    case PRINTER_LINK_OFF:
        title = "No printer is set up";
        sub = "Connect your Bambu printer in Settings, Printer";
        break;
    case PRINTER_LINK_FINDING:
        title = "Looking for your printer";
        sub = "Asking Bambu which printers you have";
        break;
    case PRINTER_LINK_CHOOSE:
        title = "Choose your printer";
        sub = "Open Settings, Printer and tap yours";
        break;
    case PRINTER_LINK_NO_PRINTER:
        title = "No printer on your Bambu account";
        sub = "Add it in the Bambu Handy app";
        break;
    case PRINTER_LINK_UNREACHABLE:
        title = "Cannot reach Bambu";
        sub = "Trying again in a moment";
        break;
    case PRINTER_LINK_REFUSED:
        title = "The printer sign-in has run out";
        sub = "Set it up again in Settings, Printer";
        ic = ICON_LOCK;
        break;
    default:
        break;
    }
    lv_image_set_src(pp.empty_icon, icons_24[ic]);
    lv_label_set_text(pp.empty_title, title);
    lv_label_set_text(pp.empty_sub, sub);
    int cy = LAYOUT_SCREEN_H / 2 + LAYOUT_BAR_H / 2;
    lv_obj_set_pos(pp.empty_icon, LAYOUT_SCREEN_W / 2 - 12, cy - 70);
    lv_obj_set_pos(pp.empty_title, LAYOUT_SCREEN_W / 2 - text_w(pp.empty_title) / 2, cy - 30);
    lv_obj_set_pos(pp.empty_sub, LAYOUT_SCREEN_W / 2 - text_w(pp.empty_sub) / 2, cy + 10);
}

static void build_empty(void)
{
    pp.empty = box(pp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    pp.empty_icon = icon(pp.empty, ICON_PRINTER, 24, COL_DIM, 0, 0);
    pp.empty_title = label(pp.empty, FONT_VALUE, COL_TEXT, "Looking for the printer", 0, 0);
    pp.empty_sub = label(pp.empty, FONT_TEXT, COL_DIM, "Waiting for its first report", 0, 0);
    int cy = LAYOUT_SCREEN_H / 2 + LAYOUT_BAR_H / 2;
    (void)cy;
    place_empty(PRINTER_LINK_DOWN);
}

static void render(const printer_rec_t *r, state_t st, bool have, const store_info_t *info, const ctx_t *c, printer_link_state_t ls)
{
    bool refused = ls == PRINTER_LINK_REFUSED;   /* the data cannot be updated: say so instead of showing it */
    char note[40] = "";
    bool warn = false;
    if (have && st == STALE) {
        char age[16];
        fmt_age(age, sizeof age, info->age_ms);
        snprintf(note, sizeof note, "Updated %s ago", age);
        warn = true;
    }
    if (refused) {
        snprintf(note, sizeof note, "Sign-in ran out");
        warn = true;
    }
    shell_bar_note(PAGE_PRINTER, note, warn);
    if (!have || refused) {
        over_close();   /* nothing to explain */
    } else {
        over_sync();
    }

    lv_obj_clean(pp.view);
    lv_obj_set_style_opa(pp.root, have && st == STALE ? STALE_OPA : LV_OPA_COVER, 0);
    lv_obj_set_hidden(pp.empty, have && !refused);
    if (!have || refused) {
        place_empty(ls);
    }
    have = have && !refused;
    update_picture(have, have && (r->state == PRINTER_IDLE || r->state == PRINTER_FAILED || r->state == PRINTER_FINISHED));
    if (!have) {
        return;
    }
    page_view(pp.view, c);
}

void printer_page_refresh(const store_t *store, uint32_t now_ms)
{
    if (pp.tile == nullptr) {
        return;
    }
    pp.now_ms = now_ms;
    if (pp.mode != OVER_NONE && shell_page() != PAGE_PRINTER) {
        over_close();   /* swiped away */
    }
    store_info_t info = {};
    bool have = store_read(store, STORE_PRINTER, &pp.last, sizeof pp.last, now_ms, &info);
    printer_link_rec_t lr;
    bool have_link = store_read(store, STORE_PRINTER_LINK, &lr, sizeof lr, now_ms, nullptr);
    printer_link_state_t ls = have_link ? lr.state : PRINTER_LINK_OFF;
    if (have_link && ls == PRINTER_LINK_OFF) {
        have = false;   /* the printer was removed: what it last reported is not shown, or warned about as old */
    }
    state_t st = !have ? LOADING : info.freshness == REC_FRESH && info.src == SRC_LIVE ? LIVE : STALE;
    if (!have) {
        printer_rec_init(&pp.last);
    }
    pp.attention = st == STALE || printer_attention(&pp.last);

    if (pp.sel >= 0 && (int32_t)(now_ms - pp.sel_until) >= 0) {
        pp.sel = -1;   /* back to the unit in use */
    }

    ctx_t c = {.r = &pp.last};
    c.fahrenheit = weather_use_fahrenheit(pp.settings);
    c.h12 = pp.settings->v.time_fmt == TIME_FMT_12H;
    c.have_clock = store_read(store, STORE_TIME, &c.clock, sizeof c.clock, now_ms, nullptr);

    uint16_t version = have ? info.version : 0;
    uint32_t clock_key = 0;   /* the age text changes every second under a minute and every minute after */
    if (st == STALE) {
        clock_key = info.age_ms >= 60'000 ? 1000 + info.age_ms / 60'000 : info.age_ms / 1000;
    }
    uint32_t pic_version = 0;
    size_t pic_len;
    if (pp.pic != nullptr) {
        (void)plate_pic_get(pp.pic, &pic_len, &pic_version);
    }
    int minute = c.have_clock ? c.clock.hour * 60 + c.clock.minute : -1;   /* "done at" follows the clock */
    if (pp.drawn.have && pp.drawn.version == version && pp.drawn.state == st && pp.drawn.clock_key == clock_key &&
        pp.drawn.fahrenheit == c.fahrenheit && pp.drawn.h12 == c.h12 && pp.drawn.sel == pp.sel &&
        pp.drawn.minute == minute && pp.drawn.pic_version == pic_version && pp.drawn.link == ls) {
        return;
    }
    pp.drawn.have = true;
    pp.drawn.version = version;
    pp.drawn.state = st;
    pp.drawn.clock_key = clock_key;
    pp.drawn.fahrenheit = c.fahrenheit;
    pp.drawn.h12 = c.h12;
    pp.drawn.sel = pp.sel;
    pp.drawn.minute = minute;
    pp.drawn.pic_version = pic_version;
    pp.drawn.link = ls;
    render(&pp.last, st, have, &info, &c, ls);
}

bool printer_page_attention(void)
{
    return pp.attention;
}

/* The mockup's night background, linear-gradient(160deg, #0D1020, #151934 58%, #1E1B3D), drawn straight down like the other pages. */
static void tint(lv_obj_t *tile)
{
    static lv_grad_dsc_t grad;
    static const lv_color_t stops[3] = {LV_COLOR_MAKE(0x0D, 0x10, 0x20), LV_COLOR_MAKE(0x15, 0x19, 0x34),
                                        LV_COLOR_MAKE(0x1E, 0x1B, 0x3D)};
    static const lv_opa_t opas[3] = {LV_OPA_COVER, LV_OPA_COVER, LV_OPA_COVER};
    static const uint8_t fracs[3] = {0, 148, 255};
    lv_grad_init_stops(&grad, stops, opas, fracs, 3);
    lv_grad_vertical_init(&grad);
    lv_obj_set_style_bg_grad(tile, &grad, 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
}

void printer_page_build(lv_obj_t *tile, settings_t *settings)
{
    const plate_pic_t *pic = pp.pic;   /* set before the page is built */
    memset(&pp, 0, sizeof pp);
    pp.pic = pic;
    pp.settings = settings;
    pp.tile = tile;
    pp.sel = -1;
    lv_obj_set_scrollable(tile, false);
    lv_obj_set_style_pad_all(tile, 0, 0);
    tint(tile);
    pp.root = box(tile, 0, 0, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    pp.pic_img = lv_image_create(pp.root);
    lv_obj_set_clickable(pp.pic_img, false);
    lv_obj_set_hidden(pp.pic_img, true);
    pp.view = box(pp.root, 0, 0, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    build_empty();
    pp.over = box(tile, 0, 0, LAYOUT_SCREEN_W, LAYOUT_SCREEN_H);
    lv_obj_set_hidden(pp.over, true);
    printer_rec_init(&pp.last);
    lv_obj_set_hidden(pp.empty, false);
}
