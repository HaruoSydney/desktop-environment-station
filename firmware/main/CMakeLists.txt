idf_component_register(
    SRCS "hello_world_main.c"
    INCLUDE_DIRS "."
    REQUIRES
        esp_driver_gpio
        esp_driver_i2c
        nvs_flash
        esp_wifi
        esp_event
        esp_netif
        lwip
        mqtt
)
