idf_component_register(SRCS "main.c" "panel.c" "glass.c" INCLUDE_DIRS "."
    PRIV_REQUIRES esp_driver_spi esp_driver_i2c esp_driver_gpio esp_timer esp_psram
    EMBED_FILES "trace.bin")
