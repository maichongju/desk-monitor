# platform/esp/ as an ESP-IDF component, with the portable fake of platform/sim/ that stands in until stage 3: the radio
# (wifi_sim.c).
set(PLATFORM ${CMAKE_CURRENT_LIST_DIR}/../../../platform)
idf_component_register(SRCS ${PLATFORM}/esp/panel.c ${PLATFORM}/esp/display.c ${PLATFORM}/esp/touch.c ${PLATFORM}/esp/slide.c
                            ${PLATFORM}/esp/kv.c ${PLATFORM}/esp/services.c ${PLATFORM}/esp/run.c ${PLATFORM}/esp/probe.c
                            ${PLATFORM}/esp/axs15260/esp_lcd_axs15260.c
                            ${PLATFORM}/sim/wifi_sim.c
                       INCLUDE_DIRS ${PLATFORM} ${PLATFORM}/esp ${PLATFORM}/sim
                       PRIV_INCLUDE_DIRS ${PLATFORM}/esp/axs15260
                       REQUIRES lvgl
                       PRIV_REQUIRES esp_lcd esp_driver_ppa esp_driver_gpio esp_driver_mcpwm esp_driver_i2c esp_timer esp_psram esp_mm
                                     esp_hw_support nvs_flash esp_driver_usb_serial_jtag vfs heap log)
