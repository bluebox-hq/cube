// Talking to the cube (docs/adr/0008, contracts/voice.md).
//
// While the owner holds the screen the cube records 16 kHz mono 16-bit PCM from the two front
// microphones (ES7210) into PSRAM, at most 15 s. On release it POSTs the recording as a WAV to
// <cloud>/api/devices/<id>/voice with its own device key (X-Cube-Key), the same proof as for firmware
// updates; it holds no other key or token. The answer is a WAV in the same format, played on the
// speaker (ES8311) as it arrives. Nothing is stored and nothing of the audio is logged.
#pragma once

#include <stdint.h>

#include "ui/ui.h"

// Call once after ui_init() and sound_init(): allocates the buffers and starts the voice task.
void voice_start(void);
// ui_handlers_t.on_voice: hands the event to the voice task. Never blocks.
void voice_event(ui_voice_event_t event, uint32_t session);
