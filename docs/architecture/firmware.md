# Firmware

ESP-IDF 5.5 and LVGL 9 on the Waveshare BSP, in [`firmware/main`](../../firmware/main).
The firmware renders `desired.cube`, reports gestures and decides nothing (AGENTS.md rule 2).
Back to the [index](README.md).

## Tasks

Every task the application creates, with the numbers in the code.
"Internal" means the stack comes from internal SRAM (`xTaskCreate`, a static array, or a library that uses `xTaskCreate`); "PSRAM" means the code asks for external memory explicitly.

| Task | Created in | Stack | Priority | Core | Stack memory | Does |
| --- | --- | --- | --- | --- | --- | --- |
| main (`app_main`) | ESP-IDF | 20 480 (`CONFIG_ESP_MAIN_TASK_STACK_SIZE`) | IDF default (not verified) | IDF default (not verified) | internal | init, then the event loop |
| `net` | [`main.c`](../../firmware/main/main.c) | 8 192 | 5 | any | internal | SNTP, self-registration or DPS, starts the IoT Hub client and voice, then exits |
| `tick` | `main.c` | 2 048 | 1 | any | internal | posts `EV_TICK` every second |
| `reset` | `main.c` | 2 048 | 2 | any | internal | BOOT held 5 s erases Wi-Fi and identity |
| `motion` | [`hw/motion.c`](../../firmware/main/hw/motion.c) | 3 072 | 4 | any | internal | QMI8658: lift, put down, orientation, tilt, nudge, in hand |
| `leds` | [`hw/leds.c`](../../firmware/main/hw/leds.c) | 3 072 | 3 | any | internal | WS2812B patterns at 30 FPS |
| esp-mqtt client | [`net/iothub.c`](../../firmware/main/net/iothub.c) | 8 192, falls back to 6 144 | esp-mqtt default (not verified) | (not verified) | internal (esp-mqtt uses `xTaskCreate`) | MQTT, twin parsing in its callbacks |
| `voice` | [`net/voice.c`](../../firmware/main/net/voice.c) | 8 192 | 6 | 1 | **PSRAM** | record, upload, play, conversation loop |
| `sound` | [`hw/sound.c`](../../firmware/main/hw/sound.c) | 4 096 | 10 | 1 | **PSRAM** | boot sound, power-on only |
| `ota` (per job) | [`net/ota.c`](../../firmware/main/net/ota.c) | 8 192 | 4 | any | internal | check, download, verify, switch |
| `ota_sched` | `net/ota.c` | 4 096 | 2 | any | internal (static) | health check of a new image, nightly window |
| `ui_live` | [`ui/liveness.c`](../../firmware/main/ui/liveness.c) | 5 120 | 7 | any | internal (static) | restarts the cube if the LVGL task stops |
| LVGL task | esp_lvgl_adapter via `bsp_display_start_with_config` | 8 KB | adapter default (not verified) | (not verified) | **PSRAM** (`stack_in_psram`) | all drawing and input |
| LVGL draw threads × 2 | LVGL (`LV_DRAW_SW_DRAW_UNIT_CNT=2`) | adapter default (not verified) | (not verified) | (not verified) | **PSRAM** (`CONFIG_ESP_LVGL_ADAPTER_LVGL_THREAD_STACK_IN_PSRAM`) | software rendering |
| web panel httpd | [`net/webpanel.c`](../../firmware/main/net/webpanel.c) | 8 192 | httpd default | any | internal | LAN panel on port 80 (PBKDF2, cJSON) |
| setup portal httpd, `dns` | [`net/portal.c`](../../firmware/main/net/portal.c) | default, 3 072 | default, 4 | any | internal | only while the cube is an access point |
| `restart` | `webpanel.c`, `portal.c` | 2 048 | 5 | any | internal | short-lived, restarts after a reply |

The SAS token is renewed by an `esp_timer` callback (`sas`), and the UI runs several LVGL timers (carousel, voice, sleep animation, rotation) inside the LVGL task.

```mermaid
flowchart TB
    subgraph core1["Pinned to core 1, PSRAM stacks"]
        voice["voice<br/>prio 6"]
        sound["sound<br/>prio 10"]
    end
    subgraph lvgl["LVGL, PSRAM stacks"]
        lv["LVGL task"]
        draw["2 draw threads"]
    end
    subgraph internal["Internal stacks, any core"]
        main["main event loop<br/>queue of 16 events"]
        net["net prio 5<br/>exits after start"]
        mqtt["esp-mqtt<br/>8 KB or 6 KB"]
        motion["motion prio 4"]
        leds["leds prio 3"]
        tick["tick prio 1"]
        reset["reset prio 2"]
        ota["ota worker prio 4"]
        sched["ota_sched prio 2"]
        live["ui_live prio 7"]
        httpd["web panel httpd"]
    end
    net -- "starts" --> mqtt
    net -- "voice_start" --> voice
    lv --- draw
    live -. "watches" .-> lv
    sched -- "starts a job" --> ota
    httpd -- "Install / Check" --> ota
```

## Event flow

Everything that changes what the cube shows goes through one queue into the main loop (`handle()` in [`main.c`](../../firmware/main/main.c)).
UI handlers run in the LVGL task and must not block, so they only post; the voice task is the exception with its own queue, and talks back to the UI through `ui_voice_post`, which stores the value for an LVGL timer instead of taking the display lock.

```mermaid
flowchart LR
    subgraph producers["Producers"]
        mq["esp-mqtt callbacks<br/>on_desired, on_message,<br/>on_hub_connected"]
        mo["motion task<br/>on_motion"]
        wf["Wi-Fi events<br/>on_wifi"]
        ui["LVGL task<br/>ui_handlers_t"]
        nt["net task"]
        tk["tick task"]
    end

    q[("main queue<br/>ev_t × 16")]
    loop["main loop<br/>handle(ev)"]

    subgraph outputs["Consumers"]
        uiapi["ui_* (takes the LVGL lock)"]
        ledapi["leds_all, leds_fields"]
        d2c["iothub: D2C events,<br/>reported properties"]
        panel["web panel start"]
    end

    vq[("voice queue × 8")]
    vt["voice task"]
    ota["ota: health check,<br/>activity"]

    mq -- "EV_STATE, EV_PAIRING, EV_REPORT,<br/>EV_HOLD_TOKEN, EV_MERGE_RESULT, EV_HUB" --> q
    mq -- "ota_note_cloud" --> ota
    mo -- "EV_MOTION" --> q
    wf -- "EV_WIFI" --> q
    ui -- "EV_GET_REPORT, EV_HOLD_*,<br/>EV_SCREEN, EV_SLEEP, EV_CLOUD_CODE" --> q
    nt -- "EV_SELF_PAIRING, EV_NEED_CLOUD_CODE,<br/>EV_SELF_APPROVED" --> q
    tk -- "EV_TICK" --> q
    q --> loop
    loop --> uiapi & ledapi & d2c & panel
    ui -- "on_voice: press, release,<br/>cancel, pickup, put down" --> vq --> vt
    loop -- "in hand / out of hand<br/>via ui_voice_hand" --> uiapi
    vt -- "ui_voice_post, level, progress" --> uiapi
```

Gestures that leave the cube: `lift`, `put_down`, `orientation` (side pauses auto-merge), `get_report`, `issue_hold_token`, `hold_merge` ([`contracts/cube-state.schema.json`](../../contracts/cube-state.schema.json), `events`).
Warnings and errors leave the cube too: `net/logship.c` picks the `W` and `E` lines out of `net/logbuf.c` and sends them as one `log` event at most every 5 minutes, up to 2 KB of text; the cloud writes them to Dynatrace (ADR [0025](../adr/0025-telemetry-to-dynatrace-over-otlp.md)). A voice question carries a `traceparent`, and a failed one logs its trace id.
A nudge and in-hand / out-of-hand stay on the device.

## UI state

Phases come from `ui_phase_t` in [`ui/ui.h`](../../firmware/main/ui/ui.h); the live part (contexts, detail screens, overlays, sleep) from [`ui/ui.c`](../../firmware/main/ui/ui.c).

```mermaid
stateDiagram-v2
    direction TB
    [*] --> Boot
    Boot --> SetupWifi: no Wi-Fi
    Boot --> Connecting: Wi-Fi saved
    SetupWifi --> [*]: saved, restart
    Connecting --> SetupWifi: join timeout
    Connecting --> CloudCode: no cloud
    CloudCode --> Connecting: code typed
    Connecting --> Pairing: pending
    Pairing --> Connecting: approved
    Pairing --> Paired: first state
    Connecting --> Live: first state
    Paired --> Live: greeting done
```

Inside `Live`:

```mermaid
stateDiagram-v2
    direction LR
    [*] --> Context
    Context --> Detail: tap a row
    Detail --> Context: swipe
    Context --> Voice: hold or pickup
    Detail --> Voice: hold (not merge)
    Voice --> Context: done
    Context --> Sleep: idle sleep_min
    Sleep --> Context: wake
    Context --> Incident: incident mode
    Incident --> Context: cleared
```

- **Sleep** starts after `sleep_min` minutes without news, touch or motion; touch, a nudge, a pickup or (with "Wake on new event") urgent news wakes it.
- **Voice** ends when the answer is done, on a tap, or when the cube is put down; it is never offered on the merge screen.
- **Incident** stays until the cloud clears `mode: incident`.

The contexts:

```mermaid
stateDiagram-v2
    state "Bluebox context" as BB
    state "GitHub context" as GHC
    state "Coding agents context" as AG
    [*] --> BB
    BB --> GHC: swipe up/down
    GHC --> AG: swipe, only with agent sessions
    AG --> BB: swipe
    note right of BB
        Environment (only with Dynatrace),
        Findings, Investigations
        (screens without data are skipped)
    end note
    note right of GHC
        Pull requests, Assigned to me
        tap a PR for Merge, hold 1.5 s merges
    end note
```

- **Carousel**: after 10 s still and untouched the screens advance on their own, across contexts; any motion stops it.
- **Header**: every Bluebox and GitHub screen has its context tag (`BLUEBOX`, `REPO`) above the label (`theme_context_header`).
- **Empty and failing**: "0" only when the source answered, with what is counted and "updated N min ago"; a failing source shows "-", the reason and "last data N min ago".
- **Detail**: report loading, report, merge, message (`detail_t`).
- **Overlays**: offline (no Wi-Fi or hub after a grace period, last state with its time), paused (cube on its side, UI dimmed, REPO amber).
- **Sleep**: the sleep clock with three counters, panel at 25 %, slow animation against burn-in.

## A voice conversation

[`net/voice.c`](../../firmware/main/net/voice.c), `conversation_run` and `session_run`; thresholds in [`net/voice_vad.h`](../../firmware/main/net/voice_vad.h); detection of the hand in [`hw/handheld.c`](../../firmware/main/hw/handheld.c).

```mermaid
stateDiagram-v2
    direction LR
    [*] --> Idle
    Idle --> Listening: pickup or hold
    Listening --> Thinking: end of speech
    Listening --> Idle: silence, put down
    Thinking --> Speaking: answer arrives
    Thinking --> Error: HTTP error
    Speaking --> Listening: still in hand
    Speaking --> Idle: hold done, put down, tap
    Error --> Idle: tap
```

- **Pickup or hold**: picked up (two-note chime) with "Talk when picked up" on, or the screen held for 0.4 s.
- **End of speech**: 0.7 s of quiet after speech in a conversation, or letting go after a hold. About 100 ms of speech starts a question; 0.3 s of silence is kept on each side.
- **Silence, put down**: 6 s with nothing said, or put down before any speech; a tap cancels too.
- **Answer arrives**: playback starts with 250 ms buffered; no answer within 35 s, a 4xx or a 5xx shows an error screen per code.

- Speech detection is energy against a running noise floor, on the cube.
- Putting the cube down stops the microphone at once; what was said is still sent, and an answer on its way still plays.
- Each pickup gets a new random conversation id, sent as `X-Cube-Conversation` (ADR [0009](../adr/0009-conversation-on-pickup.md)).
- Voice is not offered on the merge screen, where a hold merges (ADR [0004](../adr/0004-merge-requires-a-physical-hold.md)).

## Memory: internal RAM and PSRAM

The ESP32-S3R8 has 8 MB of octal PSRAM and a few hundred KB of internal SRAM.
Internal RAM ran out in practice: with v0.19.0 the IoT Hub client asked for an 8 KB stack while the largest free internal block was 7 680 bytes, so the cube never connected (commit "IoT Hub client starts with the internal RAM there is").
Then the web panel's 8 KB server task lost its block, which moved the LVGL stacks to PSRAM (commit "LVGL task and draw thread stacks in PSRAM"), and the boot sound task followed.
The rule the code now follows: a task stack may live in PSRAM when the task never runs with the flash cache disabled; libraries that create their own tasks with `xTaskCreate` (esp-mqtt, httpd) get internal RAM, so everything else is moved out of their way.

```mermaid
flowchart LR
    subgraph int["Internal SRAM (scarce)"]
        direction TB
        i1["esp-mqtt task stack<br/>8 KB, or 6 KB fallback"]
        i2["web panel httpd stack 8 KB"]
        i3["xTaskCreate stacks:<br/>net, motion, leds, tick, reset, ota"]
        i4["static stacks: ota_sched, ui_live"]
        i5["SPI DMA bounce for each<br/>46.6 KB display block"]
        i6["rotation buffer, DMA<br/>(PSRAM if no room)"]
        i7["4 KB reserved for<br/>internal-only allocations"]
    end
    subgraph ps["PSRAM 8 MB"]
        direction TB
        p1["LVGL task + draw thread stacks"]
        p2["voice and sound stacks"]
        p3["recording 15 s, about 480 KB<br/>answer 60 s, about 1.9 MB"]
        p4["MQTT receive buffer 20 KB"]
        p5["mbedTLS buffers"]
        p6["Wi-Fi and lwIP buffers where possible"]
        p7["display flush buffers"]
        p8["log ring 16 KB, boot sound samples"]
    end
```

Settings: [`firmware/sdkconfig.defaults`](../../firmware/sdkconfig.defaults) (`CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`, `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC`, `CONFIG_ESP_LVGL_ADAPTER_LVGL_THREAD_STACK_IN_PSRAM`, `CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM`, `CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL=4096`) and the allocations in `main.c`, `net/iothub.c`, `net/voice.c`, `hw/sound.c`, `ui/rotate.c`, `net/logbuf.c`.
The web panel's status shows free internal heap and free PSRAM.

## Flash layout

[`firmware/partitions.csv`](../../firmware/partitions.csv), 16 MB flash:

| Partition | Offset | Size |
| --- | --- | --- |
| `nvs` | 0x9000 | 24 KB (Wi-Fi, identity, cloud, panel password, settings) |
| `otadata` | 0xF000 | 8 KB |
| `phy_init` | 0x11000 | 4 KB |
| `ota_0` | 0x20000 | 6 MB |
| `ota_1` | 0x620000 | 6 MB |

## Sources

- [`firmware/README.md`](../../firmware/README.md), [`firmware/main/main.c`](../../firmware/main/main.c), [`firmware/main/ui/ui.h`](../../firmware/main/ui/ui.h), [`firmware/main/net`](../../firmware/main/net), [`firmware/main/hw`](../../firmware/main/hw)
- ADRs [0003](../adr/0003-waveshare-esp32-s3-touch-amoled-1.75.md), [0006](../adr/0006-firmware-updates-through-the-cloud.md), [0008](../adr/0008-talking-to-the-cube.md), [0009](../adr/0009-conversation-on-pickup.md), [0010](../adr/0010-top-led-fields.md), [0011](../adr/0011-voice-briefing.md)
