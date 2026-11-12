# 12. Internal RAM is a budget; task stacks and buffers go to PSRAM first

Date: 2026-11-12 · Status: proposed

## Context

The ESP32-S3R8 has 8 MB of PSRAM and a few hundred KB of internal SRAM.
Between 2026-11-10 and 11-11 four features failed in a row because internal RAM ran out, never CPU or PSRAM:
the voice task's 8 KB internal stack starved esp-mqtt (PR #55); with v0.19.0 the largest free internal block was 7 680 bytes and esp-mqtt needs 8 KB, so the cube never reached IoT Hub (PR #64); the web panel's 8 KB server task then lost its block (PR #65); the boot sound task failed to start and said nothing (PR #65).
Some memory must stay internal: stacks of tasks that run while the flash cache is off (NVS, OTA, anything writing flash), display DMA buffers, Wi-Fi buffers, and tasks that libraries create with plain `xTaskCreate` (esp-mqtt, httpd).

## Decision

1. A task stack goes to PSRAM (`xTaskCreatePinnedToCoreWithCaps(..., MALLOC_CAP_SPIRAM)`) unless the task can run with the flash cache disabled; such tasks, and library tasks we cannot place, stay internal.
2. Large buffers (audio, answers, rotation, logs, TLS, MQTT receive) go to PSRAM, and Wi-Fi/lwIP buffers where the SDK allows it.
3. Every new task or internal allocation of 4 KB or more names its memory and the reason in [`docs/architecture/firmware.md`](../architecture/firmware.md) (task table).
4. A failed task creation or allocation is logged with free and largest internal block; it is never ignored.
5. The IoT Hub client starts before voice; esp-mqtt keeps a 6 KB fallback stack.

## Consequences

- Internal RAM is reviewed in every firmware PR (the `firmware-guardian` agent checks it).
- A memory report in Status and the boot log (internal free, largest block, PSRAM free, stack high-water) and a numeric budget (for example at least 30 KB internal free after boot) were proposed on 2026-11-11 and wait for the owner.
- PSRAM stacks are slightly slower; no task here has shown a timing problem from it.

## Evidence

PR #33 (TLS in PSRAM), #34 (fixed DMA flush buffer), #55, #64, #65, #69 (answer buffer in PSRAM); `firmware/sdkconfig.defaults`; `docs/architecture/firmware.md` → "Memory".
