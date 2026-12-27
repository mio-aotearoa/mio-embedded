// SPDX-License-Identifier: GPL-3.0-or-later
//
// Board glue for RuView's ESP32-S3 CSI collector and edge DSP.
//
// RuView is pinned in flake.lock and its csi_collector.c, stream_sender.c and
// edge_processing.c are compiled directly from third_party/RuView. This wrapper
// fills the small symbols those files expect from the standalone node's main.c
// and nvs_config.c. There is no aggregator, WASM runtime or mmWave sensor in
// this firmware, so those optional paths are hard-disabled here.
#include "ruview_sense.h"

#include "c6_sync_espnow.h"
#include "csi_collector.h"
#include "edge_processing.h"
#include "mmwave_sensor.h"
#include "nvs_config.h"
#include "wasm_runtime.h"

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"

static const char *TAG = "ruview_sense";

// RuView's CSI collector and DSP read the standalone node configuration. Only
// node_id, CSI channel and MAC-filter fields are used by this build.
nvs_config_t g_nvs_config;

static bool s_running = false;
static uint8_t s_node_id = 1;

// The standalone node defaults, from RuView firmware/esp32-csi-node/main/nvs_config.c.
static edge_config_t default_edge_config(void)
{
    edge_config_t cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.tier = 2;
    cfg.presence_thresh = 0.0f;  // 0 = auto-calibrate.
    cfg.fall_thresh = 15.0f;
    cfg.vital_window = 256;
    cfg.vital_interval_ms = 1000;
    cfg.top_k_count = 8;
    cfg.power_duty = 100;
    return cfg;
}

// ---- Optional RuView modules not included in this firmware -----------------

bool mmwave_sensor_get_state(mmwave_state_t *state)
{
    if (state) {
        memset(state, 0, sizeof *state);
    }
    return false;
}

void wasm_runtime_on_frame(const float *phases, const float *amplitudes,
                           const float *variances, uint16_t n_sc,
                           const edge_vitals_pkt_t *vitals)
{
    (void)phases;
    (void)amplitudes;
    (void)variances;
    (void)n_sc;
    (void)vitals;
}

// ESP-NOW/802.15.4 mesh sync is not part of this single-node build. The CSI
// collector still emits local timestamps and local vitals.
uint64_t c6_sync_espnow_get_epoch_us(void) { return (uint64_t)esp_timer_get_time(); }
int64_t c6_sync_espnow_get_offset_us(void) { return 0; }
int64_t c6_sync_espnow_get_offset_us_smoothed(void) { return 0; }
bool c6_sync_espnow_is_leader(void) { return false; }
bool c6_sync_espnow_is_valid(void) { return false; }

// ---- Lifecycle --------------------------------------------------------------

esp_err_t ruview_sense_start(uint8_t node_id)
{
    if (s_running) {
        return ESP_OK;
    }

    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK) {
        return ESP_ERR_INVALID_STATE;
    }

    memset(&g_nvs_config, 0, sizeof g_nvs_config);
    g_nvs_config.node_id = node_id;
    g_nvs_config.csi_channel = 0;  // Follow the connected AP channel.
    g_nvs_config.target_port = 5005;
    s_node_id = node_id;

    csi_collector_set_node_id(node_id);
    csi_collector_init();

    edge_config_t cfg = default_edge_config();
    esp_err_t err = edge_processing_init(&cfg);
    if (err != ESP_OK) {
        csi_collector_stop();
        return err;
    }

    s_running = true;
    ESP_LOGI(TAG, "RuView CSI sensing started (node=%u, DSP tier=2)", (unsigned)node_id);
    return ESP_OK;
}

void ruview_sense_stop(void)
{
    if (!s_running) {
        return;
    }
    csi_collector_stop();
    edge_processing_stop();
    s_running = false;
    ESP_LOGI(TAG, "RuView CSI sensing stopped");
}

bool ruview_sense_is_running(void) { return s_running; }

void ruview_sense_get_status(ruview_sense_status_t *out)
{
    if (!out) {
        return;
    }
    memset(out, 0, sizeof *out);
    out->running = s_running;
    out->node_id = s_node_id;
    if (!s_running) {
        return;
    }

    out->sample_rate_hz = edge_get_sample_rate_hz();
    edge_vitals_pkt_t pkt;
    if (!edge_get_vitals(&pkt)) {
        return;
    }
    out->has_data = true;
    out->presence = (pkt.flags & 0x01) != 0;
    out->fall = (pkt.flags & 0x02) != 0;
    out->motion = (pkt.flags & 0x04) != 0;
    out->persons = pkt.n_persons;
    out->breathing_bpm = (float)pkt.breathing_rate / 100.0f;
    out->heart_rate_bpm = (float)pkt.heartrate / 10000.0f;
    out->motion_energy = pkt.motion_energy;
    out->presence_score = pkt.presence_score;
    out->rssi = pkt.rssi;
    out->timestamp_ms = pkt.timestamp_ms;
}
