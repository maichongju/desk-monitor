/* PC simulator: SDL2 window (mouse = touch) running the shared UI shell and app code. */
#define LOG_TAG "sim"

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "logger.h"
#include "hal_sim.h"
#include "log_sim.h"
#include "lvgl.h"
#include "settings.h"
#include "shell.h"

#define SIM_W 1280
#define SIM_H 452

static volatile int g_quit;

static uint32_t tick_cb(void)
{
    return SDL_GetTicks();
}

/* Hotkeys, read straight from SDL so they work regardless of LVGL focus/groups. */
static int SDLCALL event_watch(void *userdata, SDL_Event *e)
{
    (void)userdata;
    if (e->type == SDL_QUIT) {
        g_quit = 1;
    } else if (e->type == SDL_KEYDOWN && !e->key.repeat) {
        if (e->key.keysym.sym == SDLK_q || e->key.keysym.sym == SDLK_ESCAPE) {
            g_quit = 1;
        }
    }
    return 0;
}

/* Save an LVGL snapshot as a 32-bit BMP (converted to PNG outside the repo). */
static int save_screenshot(const char *path)
{
    lv_draw_buf_t *snap = lv_snapshot_take(lv_screen_active(), LV_COLOR_FORMAT_ARGB8888);
    if (!snap) {
        fprintf(stderr, "snapshot failed\n");
        return -1;
    }
    uint32_t w = snap->header.w, h = snap->header.h, stride = snap->header.stride;
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        fprintf(stderr, "cannot open %s\n", path);
        lv_draw_buf_destroy(snap);
        return -1;
    }
    uint32_t data_size = w * h * 4;
    uint8_t hdr[54] = {'B', 'M'};
    uint32_t file_size = 54 + data_size, off = 54, dib = 40;
    int32_t bw = (int32_t)w, bh = -(int32_t)h; /* top-down */
    uint16_t planes = 1, bpp = 32;
    memcpy(hdr + 2, &file_size, 4);
    memcpy(hdr + 10, &off, 4);
    memcpy(hdr + 14, &dib, 4);
    memcpy(hdr + 18, &bw, 4);
    memcpy(hdr + 22, &bh, 4);
    memcpy(hdr + 26, &planes, 2);
    memcpy(hdr + 28, &bpp, 2);
    memcpy(hdr + 34, &data_size, 4);
    fwrite(hdr, 1, sizeof hdr, fp);
    for (uint32_t y = 0; y < h; y++) {
        fwrite((const uint8_t *)snap->data + (size_t)y * stride, 1, (size_t)w * 4, fp);
    }
    fclose(fp);
    lv_draw_buf_destroy(snap);
    printf("screenshot saved: %s\n", path);
    return 0;
}

int main(int argc, char **argv)
{
    const char *shot_path = NULL;
    const char *settings_path = "sim_settings.ini";
    const char *log_path = NULL;   /* default: dash_sim.log next to the executable */
    bool log_debug = false;
    uint32_t shot_after_ms = 1500, exit_after_ms = 0;
    int page = 0;
    bool show_popup = false, show_settings = false;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--page") && i + 1 < argc) {
            page = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--popup")) {
            show_popup = true;
        } else if (!strcmp(argv[i], "--settings")) {
            show_settings = true;
        } else if (!strcmp(argv[i], "--settings-file") && i + 1 < argc) {
            settings_path = argv[++i];
        } else if (!strcmp(argv[i], "--log-file") && i + 1 < argc) {
            log_path = argv[++i];
        } else if (!strcmp(argv[i], "--debug")) {
            log_debug = true;
        } else if (!strcmp(argv[i], "--screenshot") && i + 1 < argc) {
            shot_path = argv[++i];
        } else if (!strcmp(argv[i], "--shot-after") && i + 1 < argc) {
            shot_after_ms = (uint32_t)atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--exit-after") && i + 1 < argc) {
            exit_after_ms = (uint32_t)atoi(argv[++i]);
        } else {
            printf("Usage: %s [--page 0..3] [--popup] [--settings] [--settings-file path]\n"
                   "          [--screenshot out.bmp [--shot-after ms]] [--exit-after ms]\n",
                   argv[0]);
            return strcmp(argv[i], "--help") ? 1 : 0;
        }
    }

    /* Logging: console plus a file, one file per run. */
    static hal_sim_log_file_t log_file;
    char default_log[600];
    if (!log_path) {
        char *base = SDL_GetBasePath();
        snprintf(default_log, sizeof default_log, "%sdash_sim.log", base ? base : "");
        SDL_free(base);
        log_path = default_log;
    }
    logger_set_clock(tick_cb);
    logger_set_level(log_debug ? HAL_LOG_DEBUG : HAL_LOG_INFO);
    logger_add_sink(hal_sim_log_console());
    if (hal_sim_log_file_open(&log_file, log_path)) {
        logger_add_sink(&log_file.sink);
    } else {
        LOG_W("cannot open log file %s", log_path);
    }
    LOG_I("start, log file %s", log_path);

    static hal_sim_kv_t kv;
    static settings_t settings;
    hal_sim_kv_open(&kv, settings_path);
    settings_init(&settings, &kv.kv);

    lv_init();
    lv_tick_set_cb(tick_cb);

    lv_display_t *disp = lv_sdl_window_create(SIM_W, SIM_H);
    lv_sdl_window_set_title(disp, "Smart Dashboard Simulator");
    lv_sdl_mouse_create();
    SDL_AddEventWatch(event_watch, NULL);

    shell_init(lv_screen_active(), &settings);
    shell_show_page(page);
    if (show_popup) {
        shell_show_brightness(true);
    }
    if (show_settings) {
        shell_show_settings(true);
    }

    int shot_done = 0;

    while (!g_quit) {
        uint32_t now = SDL_GetTicks();

        time_t tt = time(NULL);
        struct tm *lt = localtime(&tt);
        shell_set_time(lt->tm_hour, lt->tm_min);
        settings_tick(&settings, now);

        uint32_t wait = lv_timer_handler();
        SDL_Delay(wait > 16 ? 16 : (wait < 2 ? 2 : wait));

        if (shot_path && !shot_done && now >= shot_after_ms) {
            lv_refr_now(NULL);
            save_screenshot(shot_path);
            shot_done = 1;
            if (!exit_after_ms) {
                g_quit = 1;
            }
        }
        if (exit_after_ms && now >= exit_after_ms) {
            g_quit = 1;
        }
    }

    settings_flush(&settings);
    LOG_I("exit");
    SDL_DelEventWatch(event_watch, NULL);
    lv_deinit();
    logger_clear_sinks();
    hal_sim_log_file_close(&log_file);
    return 0;
}
