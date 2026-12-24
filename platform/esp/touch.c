/* The touch controller of the AXS15260D (I2C 0x3B, interrupt GPIO27). A task reads it when it signals, so a short tap is
 * not lost while the UI task draws. Its own x runs down the screen and its y from right to left. TP_RST stays
 * unconnected: the line that resets the panel resets it too. */
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "internal.h"

static const char *TAG = "touch";

#define PIN_SDA   28
#define PIN_SCL   29
#define PIN_INT   27
#define ADDRESS   0x3B
#define QUIET_US  60'000   /* no signal for this long: the finger is off */
#define QUEUE     16

typedef struct {
    int16_t x, y;
    bool    pressed;
} touch_t;

static i2c_master_dev_handle_t device;
static TaskHandle_t            task;
static portMUX_TYPE            mux = portMUX_INITIALIZER_UNLOCKED;
static touch_t                 queue[QUEUE];
static int                     head, count;
static touch_t                 last;   /* what LVGL was told last */

/* Keeps every press and release; of the moves between them only the newest. */
static void push(touch_t t)
{
    portENTER_CRITICAL(&mux);
    touch_t *tail = count > 0 ? &queue[(head + count - 1) % QUEUE] : nullptr;
    touch_t *prior = count > 1 ? &queue[(head + count - 2) % QUEUE] : &last;
    if (tail != nullptr && tail->pressed && t.pressed && prior->pressed) {
        *tail = t;
    } else if (count < QUEUE) {
        queue[(head + count++) % QUEUE] = t;
    }
    portEXIT_CRITICAL(&mux);
}

static void IRAM_ATTR signalled(void *arg)
{
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(task, &woken);
    portYIELD_FROM_ISR(woken);
}

/* False when the reply made no sense; nothing is changed then. */
static bool read_point(touch_t *t)
{
    static const uint8_t ASK[11] = {0xB5, 0xAB, 0xA5, 0x5A, 0, 0, 0, 8};
    uint8_t r[8] = {};
    if (i2c_master_transmit_receive(device, ASK, sizeof ASK, r, sizeof r, 20) != ESP_OK) {
        return false;
    }
    int points = r[1] & 0x0F;
    if (r[0] > 0x0F || points > 5) {
        return false;
    }
    if (points == 0 || (r[2] >> 6) == 1) {
        t->pressed = false;
        return true;
    }
    int px = (r[2] & 0x0F) << 8 | r[3], py = (r[4] & 0x0F) << 8 | r[5];
    if (px >= PANEL_W || py >= PANEL_H) {
        return false;
    }
    *t = (touch_t){.x = (int16_t)(SCREEN_W - 1 - py), .y = (int16_t)px, .pressed = true};
    return true;
}

static void run(void *arg)
{
    (void)arg;
    touch_t now = {};
    int64_t active_until = 0;
    while (true) {
        bool signal = ulTaskNotifyTake(pdTRUE, now.pressed ? pdMS_TO_TICKS(10) : portMAX_DELAY) > 0;
        if (signal || gpio_get_level(PIN_INT) == 0) {
            active_until = board_us() + QUIET_US;
        }
        touch_t t = now;
        if (board_us() > active_until) {
            t.pressed = false;
        } else if (!read_point(&t)) {
            continue;
        }
        if (t.pressed != now.pressed || (t.pressed && (t.x != now.x || t.y != now.y))) {
            now = t;
            push(t);
        }
    }
}

void touch_inject(int x, int y, bool pressed)
{
    push((touch_t){.x = (int16_t)x, .y = (int16_t)y, .pressed = pressed});
}

static void read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    portENTER_CRITICAL(&mux);
    if (count > 0) {
        last = queue[head];
        head = (head + 1) % QUEUE;
        count--;
    }
    bool more = count > 0;
    portEXIT_CRITICAL(&mux);
    data->point = (lv_point_t){last.x, last.y};
    data->state = last.pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    data->continue_reading = more;
}

void touch_start(lv_display_t *disp)
{
    i2c_master_bus_handle_t bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&(i2c_master_bus_config_t){.i2c_port = 1, .sda_io_num = PIN_SDA, .scl_io_num = PIN_SCL,
                                       .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
                                       .flags.enable_internal_pullup = true}, &bus));
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &(i2c_device_config_t){.dev_addr_length = I2C_ADDR_BIT_LEN_7,
                                              .device_address = ADDRESS, .scl_speed_hz = 400'000}, &device));
    xTaskCreate(run, "touch", 4096, nullptr, configMAX_PRIORITIES - 5, &task);
    ESP_ERROR_CHECK(gpio_config(&(gpio_config_t){.pin_bit_mask = 1ULL << PIN_INT, .mode = GPIO_MODE_INPUT,
                                                 .pull_up_en = GPIO_PULLUP_ENABLE, .intr_type = GPIO_INTR_NEGEDGE}));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_isr_handler_add(PIN_INT, signalled, nullptr));
    ESP_LOGI(TAG, "ready");

    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, read_cb);
    lv_indev_set_display(indev, disp);
}
