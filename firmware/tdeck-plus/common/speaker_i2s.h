// SPDX-License-Identifier: GPL-3.0-or-later
//
// The T-Deck Plus speaker: a MAX98357A I2S amp on GPIO 7 (BCK), 5 (WS) and
// 6 (DOUT), with no MCLK and no codec. wadamesh's own notification-chime code
// (UITask.cpp) installs the same port for the length of a tone; this is the
// sustained version an app needs: begin, write blocks, end.
//
// The speaker shares I2S0 with those chimes, so an app must hold this for as
// long as it makes sound and release it when it closes.
#pragma once

#include <stdint.h>
#include <stddef.h>

namespace speaker
{

// Install the I2S port for PCM playback at `rate` Hz. False when the driver
// did not start (the port is busy or out of memory).
bool begin(uint32_t rate);

// Write mono 16-bit frames. Blocks until the DMA has them.
bool write(const int16_t *frames, size_t count);

// Drain and uninstall the port. Safe to call when not open.
void end();

// True while the port is installed by this module.
bool isOpen();

}  // namespace speaker
