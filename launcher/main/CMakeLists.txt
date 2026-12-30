idf_component_register(SRCS "main.c" "board.c" "panel.c" "ui.c" "glass.c" "weather.c" "net.c" "logins.c" "radio.c" "sound.c" "speaker.c" "card.c" "sdcard.c" "package.c" "zones.c" "release.c" "updater.c" "talk.c" "talk_read.c" "json.c" "tape.c" "clear.c" "recorder.c" INCLUDE_DIRS "." "../../sdk"
    PRIV_REQUIRES esp_mm esp_driver_spi esp_driver_i2c esp_driver_gpio esp_driver_i2s esp_timer esp_psram nvs_flash esp_wifi esp_netif esp_event esp_http_client mbedtls lwip app_update esp_partition esp_app_format bootloader_support fatfs sdmmc esp_driver_sdmmc tcp_transport opus
    EMBED_FILES "assets.bin" "keys.bin")
# The clock starts from the build time if the board's clock was never set. Hours from UTC:
set(UTC_OFFSET -6 CACHE STRING "Local time zone, hours from UTC")
string(TIMESTAMP BUILD_UTC "%s" UTC)
math(EXPR BUILD_LOCAL "${BUILD_UTC} + ${UTC_OFFSET} * 3600")
target_compile_definitions(${COMPONENT_LIB} PRIVATE BUILD_TIME=${BUILD_LOCAL} UTC_OFFSET=${UTC_OFFSET})
