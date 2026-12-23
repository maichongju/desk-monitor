/* The panel: AXS15260D, 452x1280, two MIPI-DSI lanes, RGB888 at 60 Hz, two frame buffers. The picture is drawn the right
 * way up (1280x452) and turned a quarter by the PPA on its way into a frame buffer. The backlight is GPIO30. */
#include <string.h>

#include "driver/gpio.h"
#include "driver/mcpwm_prelude.h"
#include "driver/ppa.h"
#include "esp_cache.h"
#include "esp_lcd_axs15260.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_ops.h"
#include "esp_ldo_regulator.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "internal.h"

static const char *TAG = "panel";

#define PIXEL_CLOCK_MHZ 61.25f   /* 60 frames a second; the maker's 48 MHz gives 47 */
#define LDO_DSI_CHANNEL 3
#define LDO_DSI_MV      2500
#define PIN_RESET       26       /* also resets the touch controller */
#define PIN_BACKLIGHT   30
#define LIGHT_PERIOD    400      /* ticks of 10 MHz: 25 kHz */

static esp_lcd_panel_handle_t dpi;
static uint8_t               *fb[2];
static int                    back = 1;   /* the buffer not shown */
static SemaphoreHandle_t      frame_done;
static volatile uint32_t      frames_done;
static ppa_client_handle_t    srm;
static mcpwm_cmpr_handle_t    light_cmp;
static mcpwm_gen_handle_t     light_gen;

static bool IRAM_ATTR on_frame_done(esp_lcd_panel_handle_t panel, esp_lcd_dpi_panel_event_data_t *event, void *ctx)
{
    BaseType_t woken = pdFALSE;
    frames_done++;
    xSemaphoreGiveFromISR(frame_done, &woken);
    return woken == pdTRUE;
}

/* MCPWM: the LEDC driver of ESP-IDF 6.1 faulted on this chip. */
static void light_start(void)
{
    mcpwm_timer_handle_t timer;
    mcpwm_oper_handle_t  oper;
    ESP_ERROR_CHECK(mcpwm_new_timer(&(mcpwm_timer_config_t){.group_id = 0, .clk_src = MCPWM_TIMER_CLK_SRC_DEFAULT,
                                    .resolution_hz = 10'000'000, .period_ticks = LIGHT_PERIOD,
                                    .count_mode = MCPWM_TIMER_COUNT_MODE_UP}, &timer));
    ESP_ERROR_CHECK(mcpwm_new_operator(&(mcpwm_operator_config_t){.group_id = 0}, &oper));
    ESP_ERROR_CHECK(mcpwm_operator_connect_timer(oper, timer));
    ESP_ERROR_CHECK(mcpwm_new_comparator(oper, &(mcpwm_comparator_config_t){.flags.update_cmp_on_tez = 1}, &light_cmp));
    ESP_ERROR_CHECK(mcpwm_new_generator(oper, &(mcpwm_generator_config_t){.gen_gpio_num = PIN_BACKLIGHT}, &light_gen));
    ESP_ERROR_CHECK(mcpwm_generator_set_action_on_timer_event(
        light_gen, MCPWM_GEN_TIMER_EVENT_ACTION(MCPWM_TIMER_DIRECTION_UP, MCPWM_TIMER_EVENT_EMPTY, MCPWM_GEN_ACTION_HIGH)));
    ESP_ERROR_CHECK(mcpwm_generator_set_action_on_compare_event(
        light_gen, MCPWM_GEN_COMPARE_EVENT_ACTION(MCPWM_TIMER_DIRECTION_UP, light_cmp, MCPWM_GEN_ACTION_LOW)));
    ESP_ERROR_CHECK(mcpwm_generator_set_force_level(light_gen, 0, true));
    ESP_ERROR_CHECK(mcpwm_timer_enable(timer));
    ESP_ERROR_CHECK(mcpwm_timer_start_stop(timer, MCPWM_TIMER_START_NO_STOP));
}

const uint8_t *panel_shown(void)
{
    return fb[back ^ 1];
}

void panel_light(int percent)
{
    if (percent <= 0) {
        mcpwm_generator_set_force_level(light_gen, 0, true);
    } else if (percent >= 100) {
        mcpwm_generator_set_force_level(light_gen, 1, true);
    } else {
        mcpwm_comparator_set_compare_value(light_cmp, (uint32_t)percent * LIGHT_PERIOD / 100);
        mcpwm_generator_set_force_level(light_gen, -1, true);
    }
}

void panel_start(void)
{
    light_start();   /* dark until the first picture is there */
    frame_done = xSemaphoreCreateBinary();

    esp_ldo_channel_handle_t ldo;
    ESP_ERROR_CHECK(esp_ldo_acquire_channel(&(esp_ldo_channel_config_t){.chan_id = LDO_DSI_CHANNEL, .voltage_mv = LDO_DSI_MV}, &ldo));
    ESP_ERROR_CHECK(gpio_config(&(gpio_config_t){.pin_bit_mask = 1ULL << PIN_RESET, .mode = GPIO_MODE_OUTPUT}));
    gpio_set_level(PIN_RESET, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_RESET, 1);
    vTaskDelay(pdMS_TO_TICKS(170));

    esp_lcd_dsi_bus_handle_t bus;
    esp_lcd_dsi_bus_config_t bus_config = AXS15260_PANEL_BUS_DSI_2CH_CONFIG();
    ESP_ERROR_CHECK(esp_lcd_new_dsi_bus(&bus_config, &bus));
    esp_lcd_panel_io_handle_t io;
    esp_lcd_dbi_io_config_t io_config = AXS15260_PANEL_IO_DBI_CONFIG();
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_dbi(bus, &io_config, &io));
    esp_lcd_dpi_panel_config_t config = AXS15260_452_1280_PANEL_60HZ_DPI_CONFIG(LCD_COLOR_FMT_RGB888);
    config.dpi_clock_freq_mhz = PIXEL_CLOCK_MHZ;
    config.num_fbs = 2;
    axs15260_vendor_config_t vendor = {.mipi_config = {.dsi_bus = bus, .dpi_config = &config, .lane_num = 2},
                                       .flags = {.use_mipi_interface = 1}};
    esp_lcd_panel_dev_config_t device = {.reset_gpio_num = PIN_RESET, .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
                                         .bits_per_pixel = 24, .vendor_config = &vendor};
    esp_lcd_panel_handle_t panel;
    ESP_ERROR_CHECK(esp_lcd_new_panel_axs15260(io, &device, &panel));
    dpi = esp_lcd_axs15260_get_dpi_panel(panel);
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_get_frame_buffer(dpi, 2, (void **)&fb[0], (void **)&fb[1]));
    for (int i = 0; i < 2; i++) {
        memset(fb[i], 0, FRAME_BYTES);
        ESP_ERROR_CHECK(esp_cache_msync(fb[i], FRAME_BYTES, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED));
    }
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_register_event_callbacks(dpi,
                    &(esp_lcd_dpi_panel_event_callbacks_t){.on_frame_buf_complete = on_frame_done}, nullptr));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));
    ESP_ERROR_CHECK(ppa_register_client(&(ppa_client_config_t){.oper_type = PPA_OPERATION_SRM,
                                        .data_burst_length = PPA_DATA_BURST_LENGTH_128}, &srm));
}

void panel_copy(const void *src, int src_w, int src_h, int sx, int sy, int w, int h, int dx, int dy)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    ppa_srm_oper_config_t op = {
        .in = {.buffer = src, .pic_w = (uint32_t)src_w, .pic_h = (uint32_t)src_h, .block_w = (uint32_t)w, .block_h = (uint32_t)h,
               .block_offset_x = (uint32_t)sx, .block_offset_y = (uint32_t)sy, .srm_cm = PPA_SRM_COLOR_MODE_RGB888},
        .out = {.buffer = fb[back], .buffer_size = FRAME_BYTES, .pic_w = PANEL_W, .pic_h = PANEL_H,
                .block_offset_x = (uint32_t)dy, .block_offset_y = (uint32_t)(SCREEN_W - dx - w), .srm_cm = PPA_SRM_COLOR_MODE_RGB888},
        .rotation_angle = PPA_SRM_ROTATION_ANGLE_90,
        .scale_x = 1,
        .scale_y = 1,
        .mode = PPA_TRANS_MODE_BLOCKING,
    };
    esp_err_t err = ppa_do_scale_rotate_mirror(srm, &op);
    if (err != ESP_OK) {
        static int reported;
        if (reported++ < 5) {
            ESP_LOGE(TAG, "copy %d,%d %dx%d failed: %s", dx, dy, w, h, esp_err_to_name(err));
        }
    }
}

void panel_flip(void)
{
    static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    /* The driver takes the new buffer at the end of the frame being sent. Asking for it with interrupts off (the frame's
     * end interrupt runs on this core) means the next end counted is the one that switched. */
    portENTER_CRITICAL(&mux);
    /* One row only: the driver then switches buffers without writing the cache back over the whole picture (the PPA wrote
     * past the cache anyway). */
    esp_lcd_panel_draw_bitmap(dpi, 0, 0, PANEL_W, 1, fb[back]);
    uint32_t before = frames_done;
    portEXIT_CRITICAL(&mux);
    while (frames_done == before) {
        xSemaphoreTake(frame_done, pdMS_TO_TICKS(50));
    }
    back ^= 1;
}
