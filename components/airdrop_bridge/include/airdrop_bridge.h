// airdrop_bridge.h -- AirDrop receiver integration for esp32-photoframe.
//
// CONFIG_AIRDROP_COEX=y (main firmware default):
//   Always-on background service that runs AWDL/AirDrop concurrently with
//   Wi-Fi STA whenever the 2.4 GHz router is on channel 6 (the 2.4 GHz AWDL
//   social channel). Automatically attaches on ch6, receives unlimited photos
//   without blocking HTTP or buttons, detaches cleanly if STA leaves ch6 or
//   disconnects, and re-attaches automatically when STA returns to ch6.
//
// CONFIG_AIRDROP_COEX=n (switch build):
//   Exclusive boot-time receive window — hold wake/select at power-on to run
//   ESP32Drop alone without Wi-Fi.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Fallback AirDrop share-sheet name when no device name is provided.
#ifndef AIRDROP_BRIDGE_NAME
#define AIRDROP_BRIDGE_NAME "reTerminal"
#endif

// Receive window length for the exclusive boot-time switch build.
#ifndef AIRDROP_BRIDGE_WINDOW_MS
#define AIRDROP_BRIDGE_WINDOW_MS (180 * 1000)
#endif

// The 2.4 GHz AWDL social channel; concurrent Wi-Fi + AirDrop requires the
// 2.4 GHz router to be configured on this channel.
#ifndef AIRDROP_COEX_CHANNEL
#define AIRDROP_COEX_CHANNEL 6
#endif

// Upper bound on the decoded transfer held in PSRAM. 0 keeps ESP32Drop's own
// default (6 MiB); the panel only needs a few hundred KB, so this is set lower
// to leave PSRAM for photoframe's image buffers.
#ifndef AIRDROP_BRIDGE_MAX_RECEIVE_BYTES
#define AIRDROP_BRIDGE_MAX_RECEIVE_BYTES (4u * 1024u * 1024u)
#endif

// Boot-mode trigger for the exclusive switch build: hold at power-on.
#ifndef AIRDROP_BRIDGE_TRIGGER_GPIO
#include "board_hal.h"
#define AIRDROP_BRIDGE_TRIGGER_GPIO BOARD_HAL_WAKEUP_KEY
#endif
#ifndef AIRDROP_BRIDGE_TRIGGER_ACTIVE_LOW
#define AIRDROP_BRIDGE_TRIGGER_ACTIVE_LOW 1
#endif

typedef void (*airdrop_bridge_file_cb_t)(const char *path, void *ctx);

typedef struct {
    bool coex_enabled;
    bool service_running;
    bool active;
    bool awdl_locked;
    bool rx_active;
    uint8_t sta_channel;
    uint8_t required_channel;
    uint16_t peers;
    uint32_t files_ok;
    uint32_t rx_bytes;
    char device_name[64];
} airdrop_bridge_status_t;

// True when the device should enter the exclusive AirDrop boot window instead
// of normal photoframe operation. Reads the trigger pin; safe before Wi-Fi.
bool airdrop_bridge_boot_requested(void);

// Blocking single-file receive window (used by the exclusive switch build).
esp_err_t airdrop_bridge_receive_to_file(char *out_path, size_t out_path_cap, uint32_t timeout_ms);

// Start the persistent concurrent Wi-Fi + AirDrop background service (coex).
// Watches Wi-Fi STA and automatically attaches AWDL on channel 6, calling
// `on_file` for each received JPEG/PNG. Safe to call once after HTTP startup.
esp_err_t airdrop_bridge_start_coex(const char *device_name, airdrop_bridge_file_cb_t on_file,
                                    void *ctx);

// Stop the background coex service (if running) and cleanly release AWDL.
// Safe to call before entering deep sleep.
void airdrop_bridge_stop(void);

// True while AWDL is attached to the radio.
bool airdrop_bridge_is_active(void);

// True when `ip6` (16 bytes) is this device's AWDL link-local address, so
// servers can refuse connections that arrive over the AirDrop link.
bool airdrop_bridge_is_awdl_addr(const uint8_t ip6[16]);

// True while an AirDrop transfer is actively receiving or being displayed.
bool airdrop_bridge_is_transfer_active(void);

// Snapshot of AirDrop coex / AWDL status for diagnostics and /api/airdrop.
void airdrop_bridge_get_status(airdrop_bridge_status_t *out);

// Release the radio if an exclusive window was started and not finished.
void airdrop_bridge_abort(void);

#ifdef __cplusplus
}
#endif
