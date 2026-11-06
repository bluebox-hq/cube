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
  hw/leds.*        4 × 8 WS2812B on GPIO16, patterns from the twin, ≤ 30 % brightness
  hw/motion.*      QMI8658: lift, put_down, orientation
  ui/              theme, logo (triangle canvas), widgets, screens, navigation
```

## Build

```sh
cd firmware
sh tools/seed-kconfig.sh   # once per clean checkout, see the comment inside
idf.py set-target esp32s3
idf.py build flash monitor
```

Without ESP-IDF: every release carries `bluebox-cube-vX.Y.Z.bin` (Releases page; cut one with Actions → Release → Run workflow); between releases, every CI run on `main` uploads a `firmware` artifact (Actions → run → Artifacts). Flash the merged image with esptool only:

```sh
pip install esptool
esptool.py --chip esp32s3 --port <COMx or /dev/ttyACM0> --baud 921600 write_flash 0x0 merged-binary.bin
```

If the board does not enumerate, hold BOOT while plugging USB-C in (download mode) and try again. A serial monitor at 115200 baud shows the log.

Managed components are resolved from the ESP Component Registry (`main/idf_component.yml`). CI builds with `espressif/esp-idf-ci-action` (`.github/workflows/ci.yml`). Format with `clang-format -i $(git ls-files 'firmware/**/*.[ch]')`.

## First boot

1. No Wi-Fi saved → the cube opens `Bluebox-Cube-XXXX` and shows a QR code to join it. The setup page (`net/portal.html`, served at `http://192.168.4.1/`) lists the networks the cube scanned; pick one and type its password. The device identity (DPS ID scope, registration id, enrollment key, pairing start URL) comes from the setup QR printed by `scripts/cube-setup-qr.sh`, scanned with the same phone, or can be typed by hand.
2. Wi-Fi → SNTP → DPS → IoT Hub. The assigned hub is cached in NVS.
3. Empty twin → pairing screen with the code the cloud writes to `desired.pairing`. The optional `pairingUrl` from the enrollment payload is shown as a QR code and used to request a code.
4. First `desired.cube` → greeting, then the live screens.

Holding BOOT for 5 s erases Wi-Fi and identity.

## Navigation

Swipe left/right within a context, up/down between Bluebox and GitHub, any swipe leaves a detail screen. Tap an investigation for its report (`get_report` → `report`), tap a PR for the merge screen; on a ready PR, hold 1.5 s (`issue_hold_token` → `hold_token` → `hold_merge` → `merge_result`). Cube on its side pauses auto-merge (reported property) and dims the UI.

## Not yet

- Voice (Read aloud / Reply / Ask): buttons present, relay comes with the next phase.
- Battery level and dock detection (AXP2101): `reported.docked` is always true, LEDs always enabled.
- Routines: rendered as unavailable until the contract carries them (ADR 0005, L1).
