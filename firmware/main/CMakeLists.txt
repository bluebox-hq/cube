idf_component_register(
    SRCS
        "main.c"
        "demo.c"
        "app_config.c"
        "cube_state.c"
        "net/wifi.c"
        "net/portal.c"
        "net/logbuf.c"
        "net/logship.c"
        "net/webpanel.c"
        "net/sas.c"
        "net/dps.c"
        "net/cloud.c"
        "net/iothub.c"
        "net/ota.c"
        "net/voice.c"
        "hw/leds.c"
        "hw/motion.c"
        "hw/nudge.c" "hw/handheld.c"
        "hw/sound.c"
        "ui/theme.c"
        "ui/logo.c"
        "ui/github_mark.c"
        "ui/widgets.c"
        "ui/screens.c"
        "ui/rotate.c"
        "ui/liveness.c"
        "ui/voice_screen.c"
        "ui/font_clock_112.c"
        "ui/font_greet_48.c"
        "ui/font_greet_32.c"
        "ui/font_greet_28.c"
        "ui/ui.c"
    INCLUDE_DIRS "."
    EMBED_TXTFILES
        "net/portal.html"
        "net/webpanel.html"
        "../../contracts/examples/tier-mcp-dynatrace.json"
        "../../contracts/examples/incident.json"
        "../../contracts/examples/tier-mcp-only.json"
    REQUIRES
        nvs_flash
        esp_wifi
        esp_netif
        esp_event
        esp_http_client
        esp_http_server
        esp-tls
        mqtt
        mbedtls
        json
        esp_timer
        app_update
        esp_app_format
        esp_partition
        driver)

# Generated fonts (see their headers): they include "lvgl.h" the simple way only with this definition.
set_source_files_properties("ui/font_clock_112.c" "ui/font_greet_48.c" "ui/font_greet_32.c" "ui/font_greet_28.c"
    PROPERTIES COMPILE_DEFINITIONS LV_LVGL_H_INCLUDE_SIMPLE)
