# RuView on-device sensing bridge (ESP-IDF / reTerminal E1002).
# The upstream C DSP and CSI collector are pinned as the ruview flake input and
# compiled directly from third_party/RuView (no source copy here).
set(RUVIEW_MAIN "${CMAKE_CURRENT_LIST_DIR}/../../third_party/RuView/firmware/esp32-csi-node/main")

idf_component_register(
    SRCS
        "ruview_sense.c"
        "${RUVIEW_MAIN}/csi_collector.c"
        "${RUVIEW_MAIN}/stream_sender.c"
        "${RUVIEW_MAIN}/edge_processing.c"
    INCLUDE_DIRS
        "."
        "${RUVIEW_MAIN}"
    REQUIRES
        esp_event
        esp_netif
        esp_timer
        esp_wifi
        freertos
        lwip
        nvs_flash
)

# RuView's csi_collector.c expects these Kconfig symbols from its standalone
# project. The channel is only the fallback; the collector follows the AP.
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    CONFIG_CSI_WIFI_CHANNEL=6
    "CONFIG_CSI_TARGET_IP=\"192.168.1.100\""
    CONFIG_CSI_TARGET_PORT=5005
)
