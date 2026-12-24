idf_component_register(SRCS "main.c" "tinyusb_net.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_wifi nvs_flash esp_tinyusb tinyusb)
