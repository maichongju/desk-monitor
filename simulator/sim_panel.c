#include "sim_panel.h"

#include <stdio.h>
#include <string.h>

#include "mock_agent.h"
#include "weather_presets.h"

constexpr int PANEL_W = 460;
constexpr int PANEL_H = 580;

static const lv_color_t COL_BG = LV_COLOR_MAKE(0x1B, 0x1F, 0x27);
static const lv_color_t COL_TEXT = LV_COLOR_MAKE(0xE6, 0xEA, 0xF0);
static const lv_color_t COL_DIM = LV_COLOR_MAKE(0x8A, 0x94, 0xA3);
static const lv_color_t COL_FIELD = LV_COLOR_MAKE(0x2C, 0x34, 0x40);
static const lv_color_t COL_ACCENT = LV_COLOR_MAKE(0x4F, 0xC3, 0xF7);

static struct {
    sim_ctl_t *ctl;
    lv_obj_t  *live, *mock;
    lv_obj_t  *place, *preset, *offline, *pc;
    lv_obj_t  *place_row, *preset_row;
} pn;

/* Controls of the source that is not selected are greyed out and ignore the mouse. */
static void refresh(void)
{
    const sim_ctl_t *c = pn.ctl;
    lv_obj_set_state(pn.live, LV_STATE_CHECKED, !c->mock);
    lv_obj_set_state(pn.mock, LV_STATE_CHECKED, c->mock);
    lv_dropdown_set_selected(pn.place, (uint32_t)c->place);
    lv_dropdown_set_selected(pn.preset, (uint32_t)c->preset);
    lv_dropdown_set_selected(pn.pc, (uint32_t)c->pc_mode);
    lv_obj_set_state(pn.offline, LV_STATE_CHECKED, c->offline);
    lv_obj_set_state(pn.place, LV_STATE_DISABLED, c->mock);
    lv_obj_set_state(pn.offline, LV_STATE_DISABLED, c->mock);
    lv_obj_set_state(pn.preset, LV_STATE_DISABLED, !c->mock);
    lv_obj_set_style_opa(pn.place_row, c->mock ? LV_OPA_40 : LV_OPA_COVER, 0);
    lv_obj_set_style_opa(pn.preset_row, c->mock ? LV_OPA_COVER : LV_OPA_40, 0);
}

static void on_source(lv_event_t *e)
{
    pn.ctl->mock = lv_event_get_user_data(e) != nullptr;
    pn.ctl->changed = true;
    refresh();
}

static void on_place(lv_event_t *e)
{
    pn.ctl->place = (int)lv_dropdown_get_selected(lv_event_get_target_obj(e));
    pn.ctl->changed = true;
}

static void on_preset(lv_event_t *e)
{
    pn.ctl->preset = (int)lv_dropdown_get_selected(lv_event_get_target_obj(e));
    pn.ctl->changed = true;
}

static void on_pc(lv_event_t *e)
{
    pn.ctl->pc_mode = (int)lv_dropdown_get_selected(lv_event_get_target_obj(e));
    pn.ctl->pc_changed = true;
}

static void on_offline(lv_event_t *e)
{
    pn.ctl->offline = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    pn.ctl->changed = true;
}

static lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    return l;
}

static lv_obj_t *row(lv_obj_t *parent, const char *caption)
{
    lv_obj_t *r = lv_obj_create(parent);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(r, 4, 0);
    label(r, caption, &lv_font_montserrat_14, COL_DIM);
    return r;
}

static void style_field(lv_obj_t *o)
{
    lv_obj_set_style_bg_color(o, COL_FIELD, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(o, COL_TEXT, 0);
    lv_obj_set_style_text_font(o, &lv_font_montserrat_20, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_radius(o, 6, 0);
}

static lv_obj_t *dropdown(lv_obj_t *parent, const char *options, lv_event_cb_t cb)
{
    lv_obj_t *d = lv_dropdown_create(parent);
    lv_obj_set_width(d, lv_pct(100));
    lv_dropdown_set_options(d, options);
    style_field(d);
    lv_obj_t *list = lv_dropdown_get_list(d);
    if (list) {
        style_field(list);
        lv_obj_set_style_max_height(list, 280, 0);
        lv_obj_set_style_bg_color(list, COL_ACCENT, LV_PART_SELECTED | LV_STATE_CHECKED);
        lv_obj_set_style_text_color(list, COL_BG, LV_PART_SELECTED | LV_STATE_CHECKED);
    }
    lv_obj_add_event_cb(d, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    return d;
}

static lv_obj_t *source_button(lv_obj_t *parent, const char *text, void *tag)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_height(b, 44);
    style_field(b);
    lv_obj_set_style_bg_color(b, COL_ACCENT, LV_STATE_CHECKED);
    lv_obj_set_style_text_color(b, COL_BG, LV_STATE_CHECKED);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, on_source, LV_EVENT_CLICKED, tag);
    return b;
}

lv_display_t *sim_panel_create(sim_ctl_t *ctl)
{
    lv_display_t *def = lv_display_get_default();
    lv_display_t *disp = lv_sdl_window_create(PANEL_W, PANEL_H);
    if (!disp) {
        return nullptr;
    }
    lv_display_set_default(def);   /* the dashboard stays the default display */
    lv_sdl_window_set_title(disp, "Simulator controls");

    lv_indev_t *mouse = lv_sdl_mouse_create();
    lv_indev_set_display(mouse, disp);

    pn.ctl = ctl;
    lv_obj_t *scr = lv_display_get_screen_active(disp);
    lv_obj_set_style_bg_color(scr, COL_BG, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 16, 0);
    lv_obj_set_style_pad_row(scr, 14, 0);
    lv_obj_set_scroll_dir(scr, LV_DIR_NONE);

    label(scr, "Weather", &lv_font_montserrat_24, COL_TEXT);

    lv_obj_t *src = row(scr, "Data source");
    lv_obj_t *buttons = lv_obj_create(src);
    lv_obj_remove_style_all(buttons);
    lv_obj_set_size(buttons, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(buttons, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(buttons, 8, 0);
    pn.live = source_button(buttons, "Live", nullptr);
    pn.mock = source_button(buttons, "Mock", ctl);

    char opts[1500];
    size_t n = 0;
    opts[0] = '\0';
    for (int i = 0; i < sim_place_count(); i++) {
        n += (size_t)snprintf(opts + n, sizeof opts - n, "%s%s", i ? "\n" : "", sim_place(i)->name);
    }
    pn.place_row = row(scr, "Live place");
    pn.place = dropdown(pn.place_row, opts, on_place);

    n = 0;
    opts[0] = '\0';
    for (int i = 0; i < weather_preset_count(); i++) {
        n += (size_t)snprintf(opts + n, sizeof opts - n, "%s%s", i ? "\n" : "", weather_preset(i)->name);
    }
    pn.preset_row = row(scr, "Mock preset");
    pn.preset = dropdown(pn.preset_row, opts, on_preset);

    lv_obj_t *net = lv_obj_create(scr);
    lv_obj_remove_style_all(net);
    lv_obj_set_size(net, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(net, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(net, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    label(net, "Network offline", &lv_font_montserrat_20, COL_TEXT);
    pn.offline = lv_switch_create(net);
    lv_obj_set_style_bg_color(pn.offline, COL_FIELD, 0);
    lv_obj_set_style_bg_color(pn.offline, COL_ACCENT, LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_add_event_cb(pn.offline, on_offline, LV_EVENT_VALUE_CHANGED, nullptr);

    label(scr, "Live source fetches Open-Meteo for the place.\nMock shows a canned record and ignores the network.",
          &lv_font_montserrat_14, COL_DIM);

    label(scr, "PC", &lv_font_montserrat_24, COL_TEXT);
    char modes[200];
    n = 0;
    modes[0] = '\0';
    for (int i = 0; i < MOCK_AGENT_MODE_COUNT; i++) {
        n += (size_t)snprintf(modes + n, sizeof modes - n, "%s%s", i ? "\n" : "", mock_agent_mode_label((agent_mode_t)i));
    }
    lv_obj_t *pc_row = row(scr, "Agent");
    pn.pc = dropdown(pc_row, modes, on_pc);
    lv_dropdown_set_dir(pn.pc, LV_DIR_TOP);   /* at the bottom of the window, so the list opens upward */
    label(scr, "Absent is the PC switched off.\nSilent connects and then says nothing.", &lv_font_montserrat_14, COL_DIM);

    refresh();
    return disp;
}

void sim_panel_sync(void)
{
    if (pn.ctl) {
        refresh();
    }
}
