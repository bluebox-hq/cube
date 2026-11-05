# 3. Use the Waveshare ESP32-S3-Touch-AMOLED-1.75 as the only board

Date: 2026-11-05 · Status: accepted

## Context

The first design used a Seeed XIAO ESP32-S3, a 1.28" GC9A01 display, an LIS3DH accelerometer, a charger module and, once voice was added, a ReSpeaker Lite and a boost converter — many modules, a lot of soldering and a small screen.

## Decision

One board: Waveshare ESP32-S3-Touch-AMOLED-1.75 (ESP32-S3R8, 466×466 AMOLED with touch, QMI8658 IMU, two microphones with ES7210 echo reference, ES8311 codec, AXP2101 power-path PMIC). External parts are limited to four WS2812B rings on GPIO16, the battery on the MX1.25 connector and the dock feeding 5 V into the header's VBUS pin.

## Consequences

- Nothing is soldered to the board; everything plugs into the header or the MX1.25 connectors.
- LED rings are powered from VBUS through a 1N4007 and therefore light only on the dock.
- Firmware is ESP-IDF with LVGL, built on the Waveshare BSP; Arduino and ESPHome are not used for this device.
