# platform/esp/ as an ESP-IDF component. The measuring build's made-up radio is the portable fake of platform/sim/.
set(PLATFORM ${CMAKE_CURRENT_LIST_DIR}/../../../platform)
if(CONFIG_DASH_SAMPLE)
    set(FAKE_RADIO ${PLATFORM}/sim/wifi_sim.c)
endif()
idf_component_register(SRCS ${PLATFORM}/esp/panel.c ${PLATFORM}/esp/display.c ${PLATFORM}/esp/touch.c ${PLATFORM}/esp/slide.c
                            ${PLATFORM}/esp/kv.c ${PLATFORM}/esp/services.c ${PLATFORM}/esp/run.c ${PLATFORM}/esp/probe.c
                            ${PLATFORM}/esp/axs15260/esp_lcd_axs15260.c
                            ${PLATFORM}/esp/wifi.c ${PLATFORM}/esp/http.c ${PLATFORM}/esp/sntp.c
                            ${PLATFORM}/esp/web_server.c
                            ${PLATFORM}/esp/card.c ${PLATFORM}/esp/logtask.c ${PLATFORM}/esp/secure.c ${PLATFORM}/esp/tls.c ${FAKE_RADIO}
                       INCLUDE_DIRS ${PLATFORM} ${PLATFORM}/esp ${PLATFORM}/sim
                       PRIV_INCLUDE_DIRS ${PLATFORM}/esp/axs15260
                       REQUIRES lvgl
                       PRIV_REQUIRES dash_core
                                     esp_lcd esp_driver_ppa esp_driver_gpio esp_driver_mcpwm esp_driver_i2c esp_timer esp_psram esp_mm
                                     esp_hw_support nvs_flash esp_driver_usb_serial_jtag vfs heap log
                                     esp_event esp_netif esp_wifi esp_wifi_remote esp_hosted esp-tls mbedtls http_parser lwip esp_http_server mdns
                                     fatfs sdmmc esp_driver_sdmmc)
