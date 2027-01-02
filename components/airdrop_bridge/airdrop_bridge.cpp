// ESP32Drop receiver integration for esp32-photoframe.
//
// coex (default main firmware): always-on background task that borrows the
// live ch6 Wi-Fi STA radio via APSTA so normal Wi-Fi (HTTP web UI, uploads,
// mDNS, Home Assistant, Tailscale, RuView CSI) and AirDrop run simultaneously.
// Automatically detaches if STA disconnects or changes channel, and re-attaches
// when STA returns to channel 6.
//
// switch (exclusive build): blocking single-file boot-time AirDrop window.
#include "airdrop_bridge.h"

#include <atomic>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

// Only the receive half of ESP32Drop is needed here. Including ESP32Drop.h
// would also pull the sender/BLE headers into this build.
#include "ESP32AWDL.h"
#include "airdrop/port/ad_port_esp32.h"
#include "driver/gpio.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "sdkconfig.h"
#if CONFIG_PM_ENABLE
#include "esp_pm.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

static const char *TAG = "airdrop";

// photoframe's image directory; see main/config.h (IMAGE_DIRECTORY).
#define AIRDROP_OUTPUT_DIR "/storage/images"

static std::atomic<bool> s_started{false};
static std::atomic<bool> s_service_running{false};
static std::atomic<bool> s_coex_stop{false};
static std::atomic<bool> s_transfer_active{false};
static std::atomic<uint8_t> s_sta_channel{0};
static TaskHandle_t s_coex_task = NULL;

static volatile bool s_ready = false;
static char s_path[160];
static uint32_t s_bytes = 0;

static char s_device_name[64];
static airdrop_bridge_file_cb_t s_file_cb = NULL;
static void *s_file_ctx = NULL;

#if CONFIG_PM_ENABLE
static esp_pm_lock_handle_t s_pm_lock = NULL;
static bool s_pm_lock_held = false;

static void airdrop_pm_acquire(void)
{
    if (!s_pm_lock) {
        esp_err_t err = esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "airdrop_awdl", &s_pm_lock);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "esp_pm_lock_create failed: %s", esp_err_to_name(err));
            return;
        }
    }
    if (!s_pm_lock_held && esp_pm_lock_acquire(s_pm_lock) == ESP_OK) {
        s_pm_lock_held = true;
    }
}

static void airdrop_pm_release(void)
{
    if (s_pm_lock && s_pm_lock_held) {
        esp_pm_lock_release(s_pm_lock);
        s_pm_lock_held = false;
    }
}
#else
static void airdrop_pm_acquire(void) {}
static void airdrop_pm_release(void) {}
#endif

bool airdrop_bridge_is_active(void) { return s_started; }

bool airdrop_bridge_is_awdl_addr(const uint8_t ip6[16])
{
    if (!ip6 || !s_started) {
        return false;
    }
    struct AwdlIdentity id;
    awdl_identity(&id);
    return memcmp(id.ll, ip6, sizeof(id.ll)) == 0;
}

bool airdrop_bridge_is_transfer_active(void) { return s_transfer_active; }

static bool airdrop_on_file(void *ctx, const struct AdFile *f)
{
    (void)ctx;

    const char *ext = NULL;
    if (f->type == AD_FILE_JPEG) {
        ext = "jpg";
    } else if (f->type == AD_FILE_PNG) {
        ext = "png";
    } else if (f->type == AD_FILE_APPLEDOUBLE) {
        // Finder metadata sidecar that rides along with every Mac transfer.
        return true;
    } else {
        ESP_LOGW(TAG, "ignoring %s: unsupported type %s", f->name, ad_cpio_type_name(f->type));
        return false;
    }

    if (s_ready) {
        // First displayable image in a single archive wins.
        ESP_LOGI(TAG, "ignoring additional file %s", f->name);
        return true;
    }

    mkdir(AIRDROP_OUTPUT_DIR, 0775);
    snprintf(s_path, sizeof(s_path), "%s/airdrop-%lu.%s", AIRDROP_OUTPUT_DIR,
             (unsigned long)(esp_timer_get_time() / 1000ULL), ext);

    FILE *fp = fopen(s_path, "wb");
    if (!fp) {
        ESP_LOGE(TAG, "cannot write %s", s_path);
        s_path[0] = '\0';
        return false;
    }
    size_t written = fwrite(f->data, 1, f->len, fp);
    fclose(fp);
    if (written != f->len) {
        ESP_LOGE(TAG, "short write to %s (%u of %u)", s_path, (unsigned)written, (unsigned)f->len);
        remove(s_path);
        s_path[0] = '\0';
        return false;
    }

    s_bytes = f->len;
    ESP_LOGI(TAG, "received %s (%u bytes) -> %s", f->name, (unsigned)f->len, s_path);
    s_ready = true;
    return true;
}

bool airdrop_bridge_boot_requested(void)
{
#if AIRDROP_BRIDGE_TRIGGER_GPIO < 0
    return false;
#else
    gpio_config_t cfg = {};
    cfg.pin_bit_mask = 1ULL << (int)AIRDROP_BRIDGE_TRIGGER_GPIO;
    cfg.mode = GPIO_MODE_INPUT;
    cfg.pull_up_en = AIRDROP_BRIDGE_TRIGGER_ACTIVE_LOW ? GPIO_PULLUP_ENABLE
                                                       : GPIO_PULLUP_DISABLE;
    cfg.pull_down_en = AIRDROP_BRIDGE_TRIGGER_ACTIVE_LOW ? GPIO_PULLDOWN_DISABLE
                                                         : GPIO_PULLDOWN_ENABLE;
    cfg.intr_type = GPIO_INTR_DISABLE;

    if (gpio_config(&cfg) != ESP_OK) {
        return false;
    }
    // Let the pull settle before sampling a mechanical button.
    vTaskDelay(pdMS_TO_TICKS(20));

    int level = gpio_get_level((gpio_num_t)AIRDROP_BRIDGE_TRIGGER_GPIO);
    bool held = AIRDROP_BRIDGE_TRIGGER_ACTIVE_LOW ? (level == 0) : (level != 0);
    if (held) {
        ESP_LOGI(TAG, "AirDrop boot window requested (GPIO %d)", (int)AIRDROP_BRIDGE_TRIGGER_GPIO);
    }
    return held;
#endif
}

static void airdrop_log_diagnostics(void)
{
    char line[200];
    while (ad_diag_read_line(line, sizeof(line))) {
        ESP_LOGI(TAG, "%s", line);
    }
    uint32_t dropped = ad_diag_dropped();
    if (dropped) {
        ESP_LOGW(TAG, "%u diagnostic lines dropped", (unsigned)dropped);
    }
}

static esp_err_t airdrop_prepare_networking(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        return err;
    }

    // ESP32Drop tolerates these already existing; photoframe may have
    // initialized some of them already.
    err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    return ESP_OK;
}

static bool airdrop_detach(void)
{
    if (!s_started) {
        airdrop_pm_release();
        s_transfer_active = false;
        return true;
    }
    // ad_end() may refuse while a blocking HTTP exchange is still finishing.
    // Keep s_started true so the caller can retry cleanly.
    if (ad_end() != 0) {
        ESP_LOGW(TAG, "AirDrop listener busy; retrying detach shortly");
        return false;
    }
    esp_err_t err = awdl_end();
    if (err == ESP_OK || awdl_netif() == NULL) {
        s_started = false;
        s_transfer_active = false;
        airdrop_pm_release();
        ESP_LOGI(TAG, "AWDL detached cleanly");
        return true;
    }
    ESP_LOGW(TAG, "awdl_end did not complete: %s", esp_err_to_name(err));
    return false;
}

void airdrop_bridge_abort(void) { (void)airdrop_detach(); }

static esp_err_t airdrop_attach(const char *name)
{
    esp_err_t err = airdrop_prepare_networking();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "network bring-up failed: %s", esp_err_to_name(err));
        return err;
    }

    s_ready = false;
    s_path[0] = '\0';

    // Hold full CPU frequency before bring-up so AWDL timing and ECDSA P-256
    // TLS signing stay well inside the ~52 ms ch6 availability window.
    airdrop_pm_acquire();

    err = awdl_begin();
    if (err != ESP_OK) {
        airdrop_pm_release();
        ESP_LOGE(TAG, "awdl_begin failed: %s", esp_err_to_name(err));
        return err;
    }
    s_started = true;

    ad_on_file(airdrop_on_file, NULL);
    int rc = ad_begin(name, AIRDROP_BRIDGE_MAX_RECEIVE_BYTES);
    if (rc == -2 && name && strcmp(name, AIRDROP_BRIDGE_NAME) != 0) {
        ESP_LOGW(TAG, "AirDrop name \"%s\" rejected; falling back to \"%s\"",
                 name, AIRDROP_BRIDGE_NAME);
        rc = ad_begin(AIRDROP_BRIDGE_NAME, AIRDROP_BRIDGE_MAX_RECEIVE_BYTES);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "ad_begin failed (%d)", rc);
        (void)airdrop_detach();
        return ESP_FAIL;
    }
    return ESP_OK;
}

#if CONFIG_AIRDROP_COEX
static void airdrop_coex_task(void *arg)
{
    (void)arg;
    const char *name = s_device_name[0] ? s_device_name : AIRDROP_BRIDGE_NAME;
    uint8_t logged_wrong_ch = 0;
    uint32_t last_logged_bytes = 0;
    TickType_t last_ps_check = 0;
    TickType_t last_status_log = 0;

    ESP_LOGI(TAG,
             "AirDrop coex service started (device=\"%s\", requires 2.4 GHz Wi-Fi on ch%d)",
             name, AIRDROP_COEX_CHANNEL);

    while (!s_coex_stop) {
        wifi_ap_record_t sta = {};
        bool sta_ok = (esp_wifi_sta_get_ap_info(&sta) == ESP_OK);
        s_sta_channel = sta_ok ? sta.primary : 0;

        if (!s_started) {
            if (sta_ok && sta.primary == AIRDROP_COEX_CHANNEL) {
                wifi_mode_t mode = WIFI_MODE_NULL;
                if (esp_wifi_get_mode(&mode) == ESP_OK && mode == WIFI_MODE_STA) {
                    if (airdrop_attach(name) == ESP_OK) {
                        logged_wrong_ch = 0;
                        last_logged_bytes = 0;
                        last_ps_check = xTaskGetTickCount();
                        last_status_log = last_ps_check;
                        ESP_LOGI(TAG,
                                 "Wi-Fi STA + AirDrop concurrent on ch%d as \"%s\" (RSSI %d dBm)",
                                 AIRDROP_COEX_CHANNEL, name, (int)sta.rssi);
                        continue;
                    }
                    // Back off before retrying a failed attach.
                    vTaskDelay(pdMS_TO_TICKS(2000));
                    continue;
                }
            } else if (sta_ok && sta.primary != AIRDROP_COEX_CHANNEL) {
                if (logged_wrong_ch != sta.primary) {
                    logged_wrong_ch = sta.primary;
                    ESP_LOGW(TAG,
                             "Wi-Fi STA is on channel %u; set your 2.4 GHz router to channel %d "
                             "to enable simultaneous Wi-Fi + AirDrop",
                             (unsigned)sta.primary, AIRDROP_COEX_CHANNEL);
                }
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        // Attached: detach cleanly if Wi-Fi left channel 6 or disconnected so
        // STA reconnection / channel moves stay undisturbed.
        if (!sta_ok || sta.primary != AIRDROP_COEX_CHANNEL) {
            ESP_LOGW(TAG, "Wi-Fi STA left ch%d (connected=%d ch=%u); detaching AWDL",
                     AIRDROP_COEX_CHANNEL, (int)sta_ok, (unsigned)(sta_ok ? sta.primary : 0));
            if (!airdrop_detach()) {
                vTaskDelay(pdMS_TO_TICKS(500));
            }
            continue;
        }

        TickType_t now = xTaskGetTickCount();
        if ((TickType_t)(now - last_ps_check) >= pdMS_TO_TICKS(1000)) {
            last_ps_check = now;
            esp_wifi_set_ps(WIFI_PS_NONE);
        }

        ad_poll();
        airdrop_log_diagnostics();

        struct AdStatus st;
        ad_stats_read(&st);
        s_transfer_active = st.rx_active || s_ready;
        if (st.rx_active) {
            if (st.rx_bytes < last_logged_bytes ||
                st.rx_bytes - last_logged_bytes > (256u * 1024u)) {
                last_logged_bytes = st.rx_bytes;
                ESP_LOGI(TAG, "AirDrop receiving: %u KB", (unsigned)(st.rx_bytes / 1024));
            }
        } else {
            last_logged_bytes = 0;
        }

        if (s_ready) {
            char received[sizeof(s_path)];
            strlcpy(received, s_path, sizeof(received));
            uint32_t bytes = s_bytes;
            s_ready = false;
            s_path[0] = '\0';
            s_bytes = 0;

            s_transfer_active = true;
            ESP_LOGI(TAG, "AirDrop image ready (%u bytes): %s", (unsigned)bytes, received);
            if (s_file_cb) {
                s_file_cb(received, s_file_ctx);
            }
            s_transfer_active = false;
        }

        if ((TickType_t)(now - last_status_log) >= pdMS_TO_TICKS(30000)) {
            last_status_log = now;
            struct AwdlStatus ast;
            awdl_status_read(&ast);
            ESP_LOGI(TAG,
                     "coex ch%d: STA rssi=%d AWDL locked=%d peers=%u files=%u rx=%u B",
                     AIRDROP_COEX_CHANNEL, (int)sta.rssi, (int)ast.locked,
                     (unsigned)ast.peers, (unsigned)st.files_ok, (unsigned)st.rx_bytes);
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }

    (void)airdrop_detach();
    s_coex_task = NULL;
    s_service_running = false;
    vTaskDelete(NULL);
}
#endif

esp_err_t airdrop_bridge_start_coex(const char *device_name, airdrop_bridge_file_cb_t on_file,
                                    void *ctx)
{
#if !CONFIG_AIRDROP_COEX
    (void)device_name;
    (void)on_file;
    (void)ctx;
    return ESP_ERR_NOT_SUPPORTED;
#else
    if (s_service_running) {
        return ESP_OK;
    }
    if (device_name && device_name[0] != '\0') {
        strlcpy(s_device_name, device_name, sizeof(s_device_name));
    } else {
        strlcpy(s_device_name, AIRDROP_BRIDGE_NAME, sizeof(s_device_name));
    }
    s_file_cb = on_file;
    s_file_ctx = ctx;
    s_coex_stop = false;
    s_service_running = true;

    // Core 0 at priority 2 leaves core 1 unobstructed for awdl_proc (prio 3),
    // awdl_cad (prio 2) and tcp_listen (prio 2). 12 KB matches httpd's stack
    // so JPEG/PNG decoding in on_file has full headroom.
    if (xTaskCreatePinnedToCore(airdrop_coex_task, "airdrop_coex", 12288, NULL, 2,
                                &s_coex_task, 0) != pdPASS) {
        s_service_running = false;
        s_coex_task = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
#endif
}

void airdrop_bridge_stop(void)
{
    if (!s_service_running) {
        (void)airdrop_detach();
        return;
    }
    s_coex_stop = true;
    for (int i = 0; i < 250 && s_service_running; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (s_service_running) {
        ESP_LOGW(TAG, "AirDrop coex task still busy during stop");
    }
}

void airdrop_bridge_get_status(airdrop_bridge_status_t *out)
{
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
#if CONFIG_AIRDROP_COEX
    out->coex_enabled = true;
#else
    out->coex_enabled = false;
#endif
    out->service_running = s_service_running;
    out->active = s_started;
    out->required_channel = AIRDROP_COEX_CHANNEL;
    uint8_t ch = s_sta_channel;
    if (ch == 0) {
        wifi_ap_record_t sta = {};
        if (esp_wifi_sta_get_ap_info(&sta) == ESP_OK) {
            ch = sta.primary;
        }
    }
    out->sta_channel = ch;
    strlcpy(out->device_name, s_device_name[0] ? s_device_name : AIRDROP_BRIDGE_NAME,
            sizeof(out->device_name));

    if (s_started) {
        struct AwdlStatus ast;
        awdl_status_read(&ast);
        struct AdStatus st;
        ad_stats_read(&st);
        out->awdl_locked = ast.locked;
        out->peers = (ast.peers > 0) ? (uint16_t)ast.peers : 0;
        out->rx_active = st.rx_active || s_transfer_active;
        out->files_ok = st.files_ok;
        out->rx_bytes = st.rx_bytes;
    }
}

esp_err_t airdrop_bridge_receive_to_file(char *out_path, size_t out_path_cap, uint32_t timeout_ms)
{
    if (!out_path || out_path_cap == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    out_path[0] = '\0';
    if (s_started || s_service_running) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = airdrop_attach(AIRDROP_BRIDGE_NAME);
    if (err != ESP_OK) {
        return err;
    }

    ESP_LOGI(TAG, "listening as \"%s\" for %u s", AIRDROP_BRIDGE_NAME,
             (unsigned)(timeout_ms / 1000));

    const TickType_t started_at = xTaskGetTickCount();
    uint32_t last_logged_bytes = 0;
    while (!s_ready && (TickType_t)(xTaskGetTickCount() - started_at) < pdMS_TO_TICKS(timeout_ms)) {
        ad_poll();
        airdrop_log_diagnostics();

        struct AdStatus st;
        ad_stats_read(&st);
        s_transfer_active = st.rx_active || s_ready;
        if (st.rx_active && st.rx_bytes - last_logged_bytes > (256u * 1024u)) {
            last_logged_bytes = st.rx_bytes;
            ESP_LOGI(TAG, "receiving: %u KB", (unsigned)(st.rx_bytes / 1024));
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    if (!s_ready) {
        ESP_LOGW(TAG, "no AirDrop transfer within the window");
        airdrop_bridge_abort();
        return ESP_ERR_TIMEOUT;
    }

    // Let the archive finish so the sender is told the transfer succeeded
    // instead of watching its progress bar die at the last block.
    const TickType_t grace = xTaskGetTickCount();
    while ((TickType_t)(xTaskGetTickCount() - grace) < pdMS_TO_TICKS(3000)) {
        struct AdStatus st;
        ad_stats_read(&st);
        if (!st.rx_active) {
            break;
        }
        ad_poll();
        airdrop_log_diagnostics();
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    airdrop_bridge_abort();

    if (strlen(s_path) + 1 > out_path_cap) {
        return ESP_ERR_INVALID_SIZE;
    }
    strcpy(out_path, s_path);
    ESP_LOGI(TAG, "AirDrop image ready: %s (%u bytes)", out_path, (unsigned)s_bytes);
    return ESP_OK;
}
