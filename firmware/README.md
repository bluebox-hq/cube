# Firmware

ESP-IDF 5.5 + LVGL 9 on the Waveshare ESP32-S3-Touch-AMOLED-1.75, through the vendor BSP. The firmware renders `properties.desired.cube` from the IoT Hub twin and reports gestures; it decides nothing (AGENTS.md, rule 2).

```
main/
  main.c           app_main, event loop, cloud ↔ UI glue
  app_config.*     NVS: Wi-Fi, DPS identity, assigned hub
  cube_state.*     twin → struct (tolerant cJSON parser, contracts/cube-state.schema.json v1)
  net/wifi.*       station / access point, SNTP
  net/portal.*     setup page on the cube's own network (Wi-Fi + enrollment key)
  net/sas.*        shared access signatures (HMAC-SHA256)
  net/dps.*        Device Provisioning Service, symmetric-key individual enrollment
  net/iothub.*     MQTT 3.1.1 over TLS: twin GET/PATCH, reported, D2C events, C2D replies
  net/ota.*        firmware updates through the cloud, app-level rollback, panel routes (ADR 0006)
  hw/leds.*        WS2812B chain on GPIO16: side rings and the three top fields (see LEDs), patterns from the twin, ≤ 30 % brightness
  hw/motion.*      QMI8658: lift, put_down, orientation
  hw/sound.*       boot sound (ES8311 + speaker on SPK), synthesised into PSRAM then streamed, power-on only
  ui/              theme, logo (triangle canvas), widgets, screens, navigation
  ui/rotate.*      turns the UI to match the enclosure (CONFIG_CUBE_DISPLAY_ROTATION, NVS `rot`); auto-rotation
                   follows gravity when the cube rests on a side (NVS `arot`, upright pose `rotref`)
```

## Build

```sh
cd firmware
sh tools/seed-kconfig.sh   # once per clean checkout, see the comment inside
idf.py set-target esp32s3
idf.py build flash monitor
```

Without ESP-IDF: every release carries `bluebox-cube-vX.Y.Z.bin` (Releases page; cut one with Actions → Release → Run workflow); between releases, every CI run on `main` uploads a `firmware` artifact (Actions → run → Artifacts). Flash with esptool only.

## Updates

A cube that is set up updates itself through its cloud (`net/ota.c`, ADR 0006, `contracts/firmware.md`); it never holds a GitHub token. In the web panel, **Settings → Firmware**: **Check for update** shows the newer release and its notes, **Install** downloads it (the cube shows "Updating..." with the progress), checks size and SHA-256, switches to it and restarts. **Automatic updates** (on by default) does the same once a night between 03:00 and 05:00 local time (`CONFIG_CUBE_UPDATE_*`), only when nobody touched or moved the cube for 10 minutes. **Channel**: pre-releases (default; every release so far is one) or stable releases only.

A new version has to receive the twin and keep its screen running within 3 minutes of Wi-Fi coming up. If it does not, or it restarts more than twice before that, the cube switches back to the previous version and restarts; the panel shows the outcome under **Last update**. A version that was rolled back is never installed automatically again (Install in the panel still can), and the night counts as used. This is done by the app, not the bootloader: turning on the bootloader's rollback would need the merged image, which erases the settings. An image that crashes before `app_main` runs cannot roll itself back and needs a USB flash.

Only releases made with ADR 0006 in place carry the app image the cloud serves, so the first update-capable firmware goes on by USB once. A CI build reports a `git describe` version the cloud does not know; with automatic updates on, it is replaced by the newest release at night. Turn automatic updates off while testing a CI build.

### By USB

**After the first update over the air the cube may run from `ota_1`**: then flashing `bluebox-cube.bin` at `0x20000` writes the slot the cube does not boot from, and nothing changes. Use the web panel, or flash the merged image (below; it erases the settings). While the cube still runs from `ota_0` (the panel shows the slot next to the version), flashing just the app keeps Wi-Fi, the panel password and the pairing:

```sh
pip install esptool
esptool.py --chip esp32s3 --port <COMx or /dev/ttyACM0> --baud 921600 write_flash 0x20000 bluebox-cube.bin
```

The app file is in the `firmware` CI artifact. For a new board, to start from scratch, or for a cube that runs from `ota_1`, flash the merged image. **This erases Wi-Fi, the panel password and the pairing**, so the cube has to be set up and paired again:

```sh
esptool.py --chip esp32s3 --port <COMx or /dev/ttyACM0> --baud 921600 write_flash 0x0 merged-binary.bin
```

If the board does not enumerate, hold BOOT while plugging USB-C in (download mode) and try again. Do not hold BOOT on a running cube: 5 s is a factory reset. A serial monitor at 115200 baud shows the log.

Managed components are resolved from the ESP Component Registry (`main/idf_component.yml`). CI builds with `espressif/esp-idf-ci-action` (`.github/workflows/ci.yml`). Format with `clang-format -i $(git ls-files 'firmware/**/*.[ch]')`.

## First boot

1. No Wi-Fi saved → the cube opens `Bluebox-Cube-XXXX` and shows a QR code to join it. The setup page (`net/portal.html`, `http://192.168.4.1/`) lists the networks the cube scanned; pick one and type its password, and optionally **Your name** for the greeting (below). Nothing else. If the cube cannot join within 45 s it reopens the setup page and says why.
2. Wi-Fi → SNTP → if the cube has no cloud address, it shows a keyboard for the **cloud code**: three characters that `scripts/deploy.sh` printed, meaning `https://bbcube-<code>.azurewebsites.net`. If that cloud does not answer three times the cube forgets the code and asks again.
3. **Self-registration**: the cube makes its own id (`cube-<mac>`) and a random 32-byte key, kept in NVS, and calls `POST <cloud>/api/devices/hello` (`net/cloud.c`). The cloud keeps the key in Key Vault and answers with a pairing code.
4. The screen shows the pairing code and a QR to `<cloud>/api/pair?code=…`. On the phone (normal internet) sign in, enter the Bluebox token and the GitHub installation, Pair. The cloud creates the device in IoT Hub with the cube's key; the next hello returns the hub and the cube connects over MQTT.
5. First `desired.cube` → greeting, then the live screens.

`<cloud>` is `CONFIG_CUBE_CLOUD_URL` (release builds take the repository variable `CUBE_CLOUD_URL`), the code typed on the cube, or the "Cloud code" field under Advanced on the setup page. All three accept the code, a host name or a full URL. A manual DPS identity (Advanced, or the QR from `scripts/cube-setup-qr.sh`) still works and skips self-registration.

Holding BOOT for 5 s erases Wi-Fi and identity.

## Start-up

Every start (power-on, restart, after an update) shows a greeting and a short checklist on the navy Bluebox background (`screen_boot`, driven by `ui_boot_*` from `main.c`): **"Hi, <name>!"**, or "Hi there!" without a name, and one row per step, appearing as the step starts, with a small spinner while it runs and a green check mark once done:

| Step | Running | Done |
| --- | --- | --- |
| display and hardware | Waking up | Awake |
| Wi-Fi | Connecting to Wi-Fi | Connected to `<SSID>` |
| SNTP | Checking the time | Time checked |
| cloud hello / DPS / IoT Hub | Reaching the control plane in Azure | Connected to Azure |
| first twin | Catching up on your signals | Got your signals |

Then "All caught up. Let's build." for 1.5 s (`UI_BOOT_FINAL_MS`) and the live screens. Nothing else waits: a fast start goes through the list as fast as the cube does. A step that has to retry turns amber with a plain line, e.g. "I can't reach Wi-Fi "x" yet - retrying", "The time server isn't answering yet - trying again", "Azure isn't answering yet - trying again in 10 s"; the technical reason goes to the log. The setup QR, the cloud-code keyboard and the pairing screens are unchanged; after them the checklist comes back where it was. The "Admin panel" address still shows at the bottom once Wi-Fi is up.

The name is set under **Your name** on the setup page or in the web panel (**Settings → Screen**; NVS key `ownername`, from the next start). Up to 16 characters: printable ASCII and the Polish letters. The built-in Montserrat has ASCII only, so the greeting uses `ui/font_greet_48.c` and `ui/font_greet_32.c` (generated, the 18 Polish letters only, about 15 KB of flash together, falling back to the built-in sizes for the rest; their headers have the command). A name too wide for 48 px at the top of the circle is shown at 32 px.

Coding-agent rows show the session title (ADR 0023) at 28 px, where the built-in Montserrat has ASCII only: a title uses `ui/font_greet_28.c` (generated like the others, the 18 Polish letters only, about 4 KB of flash, falling back to the built-in 28 px).

## Navigation

Swipe left/right within a context, up/down between Bluebox, GitHub and coding agents (ADR 0007; shown only while the twin has agent sessions), any swipe leaves a detail screen. Tap an investigation for its report (`get_report` → `report`), tap a PR for the merge screen; on a ready PR, hold 1.5 s (`issue_hold_token` → `hold_token` → `hold_merge` → `merge_result`). Cube on its side pauses auto-merge (reported property) and dims the UI. Reported properties go out on connect and when orientation or rotation changes; a screen change alone is reported at most every 5 minutes, because each twin patch counts against the hub's daily message quota.

## LEDs

One WS2812B chain on GPIO16, brightness capped at 30 % by default (web panel, below). The layout lives in one place, `hw/leds.c`; the Kconfig options are under *Bluebox Cube → LEDs*.

| Chain index | Enclosure v4.2 (default) | Twin |
| --- | --- | --- |
| 0–7 | left ring | `leds.left` |
| 8–15 | right ring | `leds.right` |
| 16–18 | CODING field (right; the strip's DIN end) | `leds.fields.coding` |
| 19–21 | REPO field (middle) | `leds.fields.repo` |
| 22–24 | OBSERVE field (left) | `leds.fields.observe` |

- `CUBE_LED_TOP_RING=y` is for a cube that still has the top ring: left 0–7 → top 8–15 (twin `front`) → right 16–23, the strip, if fitted, from 24.
- `CUBE_LED_FIELDS_OFFSET` moves the strip in the chain; `CUBE_LED_FIELDS_DIN_AT_CODING=n` is for a strip turned round (OBSERVE first).
- `CUBE_LED_FIELDS=n` drops the strip.

The fields show `leds.fields` (ADR 0010). A field with `alt` alternates its two colours, about 1.2 s each with a smooth fade; `grey` is a dim neutral glow.
Before the first state, offline, or when the cloud writes no fields, all three glow dim neutral. In an incident they breathe red like the rings; lying on its side the cube holds REPO amber.
The side rings never go fully dark: with nothing to show they glow the same dim neutral.

### Colours and brightness (web panel, Lights)

The web panel's **Lights** tab tunes the LEDs on the device itself; everything sits behind the panel sign-in.

- **Try a colour**: a colour picker and a level slider. Every change goes to the cube within about 100 ms and shows on all LEDs, the side rings, one ring, the top fields or one field. Nothing is saved; **Stop preview**, leaving the tab, or 60 s without a change brings the normal rendering back.
- **State colours**: one colour per LED colour of the twin (blue, white, green, amber, red, grey for the fields) plus `neutral`, the side rings' floor glow. **Show** plays a colour with its usual pattern (grey and neutral at the floor level); **Save** stores the palette in NVS, **Reset to defaults** removes it.
- **Brightness**: the LED cap (5–60 %, default 30 %) and the awake screen (10–100 %, default 80 %). The sliders show at once (a screen asleep wakes) and fall back after 60 s; **Save** keeps them. The sleep screen dims to 25 %, or to the awake level if that is lower.

Colours are picked as a browser shows them and gamma-corrected (2.2) per channel before they are scaled, so mixed colours like amber keep their hue. Pattern levels, the floor and the cap stay linear in PWM, as tuned before (gamma after scaling would push the 12 % floor to black).
Defaults: blue `#0028ff`, white `#ffdcb4`, green `#00ff1e`, amber `#ff5a00`, red `#ff0000`, grey and neutral `#ffc896`. White and neutral hold back green and blue, which on WS2812B are far brighter per mA than red and make an even mix look cold.

| Endpoint | Body | |
| --- | --- | --- |
| `POST /api/leds/preview` | `{"rgb":"#rrggbb","level":0-100,"target":"all\|rings\|fields\|left\|right\|top\|observe\|repo\|coding","pattern":"solid\|breathe\|pulse\|spin"}`, `{"ledMax":5-60}`, `{"screen":10-100}` (any mix) | try, not saved |
| `POST /api/leds/preview/stop` | `{}` | back to normal |
| `GET /api/leds/palette` | | `{"palette":{...},"defaults":{...}}` |
| `PUT /api/leds/palette` | `{"palette":{"red":"#ff0000",...}}` (missing colours stay) or `{"reset":true}` | saves, ends a preview |
| `POST /api/settings` | `ledBrightness`, `screenBrightness` | saved, applied at once |

NVS keys (namespace `cube`): `ledpal` (blob, 7 × RGB in the order above), `ledmax`, `scrbri` (u8 percent).

## Sleep

After `sleep_min` minutes (web panel; 15 by default) without news, touch or movement the cube dims to 25 % and shows the sleep clock (`screen_sleep`, design SleepClockA): weekday, HH:MM in local time (`CONFIG_CUBE_UPDATE_TZ`), date ("10 November") and three counters on black: active investigations, open PRs and coding-agent sessions waiting for you (amber; the cell is left out without an agent source). A source that is not ok shows its icon and "-" in grey; before SNTP has set the clock the time reads "--:--" without day and date. The counters follow the twin while asleep. Against burn-in one LVGL timer every 2.5 s moves the digits through the colour wheel (90 s round), lets day and date drift in lightness and the icons breathe, and once a minute shifts the whole layout a few px. The digits use a generated font, `ui/font_clock_112.c` (its header has the command). Touch, a nudge or picking the cube up wakes it; with "Wake on new event" on, news that needs you does too.

## Talking to the cube

Hold the screen anywhere live (not on the merge screen, where a hold merges) for 0.4 s: "Listening" appears; speak, then let go (at most 15 s). The cube posts the recording to `POST <cloud>/api/devices/<id>/voice` with its device key (`contracts/voice.md`, ADR 0008), shows "Thinking", then plays the answer while "Speaking". Tap to stop or to close an error ("Didn't catch that", "Voice not set up", "Cloud unreachable", "Cloud busy"). Talking wakes the cube and counts as activity; the previous screen comes back afterwards. Start speaking once "Listening" shows: the first 0.4 s of the hold are not recorded.

Or pick the cube up (ADR 0009): after about a second in the hand it chimes and shows "Listening" with "Put down to stop". Speak; 0.7 s of quiet sends the question, the answer plays, and the cube listens again. Put it down to stop listening: what you said so far is sent and an answer on its way still plays. Nothing said for 6 s, or a tap, closes it. The microphone is on only while the cube is in a hand. The web panel's "Talk when picked up" turns this off (hold to talk stays). The log shows `motion: in hand` / `out of hand` and `voice: conversation turn …` for tuning the detection (`hw/handheld.c`) and the speech detection (`net/voice.c`, `VAD_*`).

## Not yet

- Voice: "Read aloud" and "Reply" on the report screen; a wake word; a realtime (streaming) conversation.
- Battery level and dock detection (AXP2101): `reported.docked` is always true, LEDs always enabled.
- Routines: rendered as unavailable until the contract carries them (ADR 0005, L1).
