# Firmware: how we got here

The firmware discovery log, oldest first.
Each entry: symptom → what we tried → root cause → fix → lesson.
What the firmware does today is in [`firmware/README.md`](../../firmware/README.md) and [`docs/architecture/firmware.md`](../architecture/firmware.md); back to the [history index](README.md).

## Stack

ESP-IDF 5.5, LVGL 9.3, the Waveshare BSP and `esp_lvgl_adapter` (ADR [0003](../adr/0003-waveshare-esp32-s3-touch-amoled-1.75.md)).
No Arduino, no ESPHome.
The first build ran on the board on 2026-11-08 (PR #10: screen on the front, three rings).

## Features by PR

| Feature | PR |
| --- | --- |
| Front screen, three rings | #10 |
| Web panel with password, logs, settings | #11, #13, redesign #49 |
| Boot sound | #12, #15, #28 |
| Rotation and auto-rotation from the IMU | #14, #17, #18 |
| UI liveness watchdog | #32 |
| Legible screens (24 px floor) | #38 |
| Context colours, carousel, sleep | #39, #45 |
| OTA with rollback (ADR 0006) | #42 |
| Coding agents context (ADR 0007) | #43 |
| Waiting screen, icons, morph | #44, #46, #48 |
| Compact "ADMIN PANEL" notice | #52 |
| Push-to-talk (ADR 0008) | #53 |
| Wake on pickup | #54 |
| Conversation on pickup (ADR 0009) | #59 |
| Sleep clock | #60, #67 |
| Top LED fields (ADR 0010) | #61 |
| Lights tab: colours and brightness | #66 |
| Wi-Fi hostname `bluebox-cube` | #68 |
| Smooth, louder voice playback | #69 |
| Friendly boot checklist with the owner's name | #71 |
| Panel link to the pairing page | #73 |

## Discovery log

### Rotated screen full of noise (2026-11-08)

- **Symptom:** after rotating the UI to match the enclosure, the picture was noise.
- **Tried:** rotating in LVGL and in the flush callback.
- **Root cause:** the adapter needs the rotated row stride (`disp->buf_act->header.stride`), not the unrotated width.
- **Fix:** PR #14, #17.
- **Lesson:** check stride and buffer geometry first when a rotated picture breaks.

### Stacked web-panel PRs (2026-11-08)

- **Symptom:** #11/#12/#13 were stacked; merging them out of order left work behind.
- **Root cause:** branches based on other open branches.
- **Fix:** re-done on `main`.
- **Lesson:** base every PR on `main`; never stack.

### Boot sound stutters (2026-11-09)

- **Symptom:** the boot sound stuttered badly.
- **Tried:** larger I2S buffers.
- **Root cause:** the sound was synthesised per 512-frame block during playback (`sinf` with huge arguments), at the same priority as LVGL; closing the device cut the tail.
- **Fix:** PR #28: pre-render into PSRAM with recursive phasors, play from a priority-10 task on core 1, 80 ms drain.
- **Lesson:** render audio before playing it; give the player its own priority.

### UI freezes after the first real twin (2026-11-09)

- **Symptom:** the screen froze once the first state arrived after pairing.
- **Tried:** reading the code without hardware (the agent had none).
- **Root cause:** rotation changed from another task; PSRAM flush buffers forced a per-block internal DMA allocation (46.6 KB) that could fail; a slide animation leaked.
- **Fix:** PR #32 (rotation inside the LVGL task, static `ui_live` watchdog, panel answers 503 "screen busy" instead of waiting), PR #34 (fixed DMA flush buffer), PR #33 (TLS buffers in PSRAM).
- **Lesson:** only the LVGL task touches the display; ship only fixes you can prove from the source.

### Screens unreadable at desk distance (2026-11-09)

- **Symptom:** the owner could not read the screens from his chair.
- **Fix:** PR #38: four type sizes, floor 24 px, one-line rows, honest empty states.
- **Lesson:** the cube is read from a distance; the 24 px floor is a design-system rule.

### Compile rules of ESP-IDF (2026-11-09)

- **Symptom:** CI failed on `ESP_LOGI` with a non-literal format and on `-Wformat-truncation` for small URL buffers.
- **Fix:** in PR #39, #42, #53.
- **Lesson:** literal formats in `ESP_LOG*`; size buffers for the worst case.

### "Nothing yet" on the cube (2026-11-09)

- **Symptom:** the cube stayed on "Nothing yet" with a live cloud.
- **Root cause:** the twin carried `{"ValueKind":1}` (a cloud serialisation bug, see [cloud-and-web.md](cloud-and-web.md)).
- **Fix:** PR #47 (cloud).
- **Lesson:** look at the twin before debugging the renderer.

### Flashing wiped the settings (2026-11-09/10)

- **Symptom:** after a USB flash the cube had forgotten Wi-Fi, pairing and the panel password.
- **Root cause:** the merged image at 0x0 erases NVS. An agent report had claimed the opposite, and a wrong offset (0x1000) was nearly used.
- **Fix:** PR #35 documents "flash only the app at 0x20000"; OTA (PR #42) made USB flashing rare. After the first OTA the cube may boot from `ota_1`, where writing 0x20000 changes nothing; use the panel or the merged image then.
- **Lesson:** app image at 0x20000 keeps settings; merged image at 0x0 erases them. Say which, every time.

### Pickup does not wake the cube (2026-11-10)

- **Symptom:** picking the cube up did not wake it from sleep.
- **Root cause:** only a strict lift (0.40 g for 100 ms) woke it.
- **Fix:** PR #54, a separate nudge detector.
- **Lesson:** gestures need their own detectors with logged decisions for tuning.

### "IoT Hub client failed" with voice (2026-11-10)

- **Symptom:** v0.16.0 with voice never connected to IoT Hub; log `E mqtt_client: Error create mqtt task`.
- **Root cause:** the voice task's 8 KB internal stack starved esp-mqtt.
- **Fix:** PR #55: voice stack in PSRAM, voice starts after IoT Hub.
- **Lesson:** every new task costs internal RAM; voice was not tested on hardware before release.

### Side rings dark (2026-11-10)

- **Symptom:** the side rings went fully dark.
- **Root cause:** offline (because of the #55 bug) the firmware turned every LED off.
- **Fix:** PR #58: a 12 % neutral floor, never dark.
- **Lesson:** a dark cube looks dead; always show something.

### "PR merged" screen in navy (2026-11-10)

- **Symptom:** after a merge from the cube the result screen showed in the wrong context colour.
- **Root cause:** the webhook removed the PR from the twin before `merge_result` arrived.
- **Fix:** PR #56: keep the merge detail until `merge_result`.
- **Lesson:** cloud events race; the cube holds UI state until the answer.

### v0.19.0 still no IoT Hub (2026-11-10)

- **Symptom:** on the new cloud the cube still did not connect.
- **Tried:** checking the cloud configuration first (wrongly: the owner had re-paired and the hub name in the log was right).
- **Root cause:** the largest free internal block was 7 680 bytes; esp-mqtt needs 8 KB contiguous.
- **Fix:** PR #64: 6 KB fallback stack, Wi-Fi and lwIP buffers in PSRAM.
- **Lesson:** read the hub name and heap numbers in the log before blaming configuration.

### Web panel stops answering (2026-11-10)

- **Symptom:** after #64 the web panel did not load.
- **Root cause:** httpd needs an 8 KB internal stack; the IoT Hub client took the block.
- **Fix:** PR #65: LVGL task and draw threads on PSRAM stacks.
- **Lesson:** internal RAM is a budget; see ADR [0012](../adr/0012-internal-ram-budget-psram-first.md).

### No boot sound (2026-11-10/11)

- **Symptom:** the cube started silently.
- **Root cause:** two things: by design the sound plays only on power-on, USB or external reset; and the sound task's allocation failed silently.
- **Fix:** PR #65: sound task and buffer in PSRAM, a `sound: no memory…` log line.
- **Lesson:** a failed `xTaskCreate` or allocation is logged, never ignored.

### Sleep clock digits garbled (2026-11-11)

- **Symptom:** the 96 px clock digits were garbage on the cube.
- **Tried:** host renders, which looked fine.
- **Root cause:** a compressed (RLE) LVGL font renders on the host but not on the device.
- **Fix:** PR #67: an uncompressed 112 px font with the generation command in the file header.
- **Lesson:** generated fonts are uncompressed; a host render does not prove the device.

### Red looks pink (2026-11-11)

- **Symptom:** red on the rings looked pink.
- **Root cause:** red was RGB(255,40,40), no gamma, a 30 % cap and a 3V3 supply.
- **Fix:** PR #66: saturated defaults, gamma 2.2 on colour (not brightness), a Lights tab to tune colours.
- **Lesson:** tune LED colours on the real LEDs; let the owner tune them.

### Voice answer choppy and quiet (2026-11-11)

- **Symptom:** the answer played in bursts and too quietly.
- **Root cause:** streaming playback with a 250 ms buffer at −74 dBm Wi-Fi, with power save on.
- **Fix:** PR #69: download the whole answer into PSRAM first, power save off during a session, loudness normalisation up to +12 dB, codec at 100 % (ADR [0015](../adr/0015-voice-answer-played-after-download.md)).
- **Lesson:** on a weak link, buffer whole answers.

### Restart on first voice hold or pickup (2026-11-10, open)

- **Symptom:** the cube restarted on the first voice hold (reset reason 1) and once on pickup (reason not captured).
- **Suspects:** a supply dip when microphones and amplifier start, or internal RAM.
- **Next:** capture `liveness: reset reason N` from the panel log or the browser ESP Tool console; try a direct 5 V / 2 A charger.

## Proposed and not done

- A memory report in Status and the boot log (internal free, largest block, PSRAM free, per-task stack high-water) and an internal-RAM budget (asked 2026-11-11, no answer).
- Distinct voice errors for no network, a cloud HTTP error and voice not set up.
- Read aloud and Reply on the report screen, a wake word, battery level and dock detection, Routines ([`firmware/README.md`](../../firmware/README.md), "Not yet").
