// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

// Local ESP32-S3 sensor bridge for RuView's CSI edge pipeline.
// It reuses RuView's CSI collector and Tier 2 DSP (presence, breathing,
// heart rate, fall and person count). The UDP aggregator and WASM/mmWave
// extensions are not started; readings stay on the device.
typedef struct {
    bool running;
    bool has_data;
    bool presence;
    bool fall;
    bool motion;
    uint8_t persons;
    uint8_t node_id;
    float breathing_bpm;
    float heart_rate_bpm;
    float motion_energy;
    float presence_score;
    float sample_rate_hz;
    int8_t rssi;
    uint32_t timestamp_ms;
} ruview_sense_status_t;

// Start CSI capture and the edge DSP. The WiFi station must be connected.
// Returns ESP_ERR_INVALID_STATE when WiFi is not ready.
esp_err_t ruview_sense_start(uint8_t node_id);

// Stop CSI capture and the edge DSP task. Safe to call when stopped.
void ruview_sense_stop(void);

bool ruview_sense_is_running(void);

// Read the latest RuView vitals snapshot. Always fills `out`.
void ruview_sense_get_status(ruview_sense_status_t *out);

#ifdef __cplusplus
}
#endif
