// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sustained I2S output on the T-Deck Plus speaker (MAX98357A). The install
// mirrors wadamesh's own chime path in UITask.cpp (tdeckAudioInstallRate), so
// both agree on the port, the pin mapping and the mono-only-left format; the
// difference is that an app keeps it open while it plays.
#include "speaker_i2s.h"

#include <Arduino.h>
#include <driver/i2s.h>

#ifndef PIN_I2S_BCK
#define PIN_I2S_BCK 7
#endif
#ifndef PIN_I2S_WS
#define PIN_I2S_WS 5
#endif
#ifndef PIN_I2S_DOUT
#define PIN_I2S_DOUT 6
#endif

namespace speaker
{
namespace
{
constexpr i2s_port_t kPort = I2S_NUM_0;  // the port the chimes use too
bool s_open = false;
}  // namespace

bool begin(uint32_t rate)
{
    if (s_open) return true;

    i2s_config_t cfg = {};
    cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
    cfg.sample_rate = rate;
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;  // MAX98357A is mono
    cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    cfg.intr_alloc_flags = 0;
    cfg.dma_buf_count = 6;
    cfg.dma_buf_len = 256;  // ~35 ms of cushion at 44.1 kHz
    cfg.use_apll = false;
    cfg.tx_desc_auto_clear = true;  // an underrun sends silence, not the last block
    if (i2s_driver_install(kPort, &cfg, 0, nullptr) != ESP_OK) return false;

    i2s_pin_config_t pins = {};
    pins.mck_io_num = I2S_PIN_NO_CHANGE;
    pins.bck_io_num = PIN_I2S_BCK;
    pins.ws_io_num = PIN_I2S_WS;
    pins.data_out_num = PIN_I2S_DOUT;
    pins.data_in_num = I2S_PIN_NO_CHANGE;
    if (i2s_set_pin(kPort, &pins) != ESP_OK) {
        i2s_driver_uninstall(kPort);
        return false;
    }
    i2s_zero_dma_buffer(kPort);
    s_open = true;
    return true;
}

bool write(const int16_t *frames, size_t count)
{
    if (!s_open || !frames || !count) return false;
    size_t written = 0;
    const size_t bytes = count * sizeof(int16_t);
    if (i2s_write(kPort, frames, bytes, &written, pdMS_TO_TICKS(500)) != ESP_OK) return false;
    return written == bytes;
}

void end()
{
    if (!s_open) return;
    static const int16_t silence[256] = {};
    size_t written = 0;
    i2s_write(kPort, silence, sizeof silence, &written, pdMS_TO_TICKS(200));
    i2s_zero_dma_buffer(kPort);
    i2s_driver_uninstall(kPort);
    s_open = false;
}

bool isOpen() { return s_open; }

}  // namespace speaker
