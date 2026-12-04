idf_component_register(
    SRCS "main.c"
         "config.c"
         "datalog.c"
         "display.c"
         "energy.c"
         "logo.c"
         "net.c"
         "source.c"
         "touch.c"
         "ui.c"
         "vscp_frame.c"
    INCLUDE_DIRS "."
    REQUIRES esp_wifi esp_netif esp_event nvs_flash esp_driver_gpio esp_driver_spi
             esp_driver_ledc esp_lcd esp_timer esp_app_format fatfs sdmmc esp_driver_sdmmc mbedtls)
