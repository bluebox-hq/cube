# 2. All logic in Azure; the cube is a thin client

Date: 2026-11-05 · Status: accepted

## Context

The cube could call GitHub, Bluebox and Dynatrace itself, or receive a ready-made state from the cloud. The first option puts tokens on a device that sits on a desk and makes every new feature a firmware release.

## Decision

Azure Functions (C#) receive webhooks, compute the full cube state and write it to the IoT Hub device twin. The cube renders the twin and reports gestures as device-to-cloud events. The device holds only Wi-Fi credentials and its DPS identity. The state contract lives in `contracts/` and is the only coupling between the two sides. A browser simulator consumes the same twin and is the first client of every feature.

## Consequences

- New screens are mostly cloud and simulator work; firmware changes only when the contract changes.
- The cube is useless without connectivity; an offline screen shows the last known state with its timestamp.
- IoT Hub free tier limits (8 000 messages/day, twin ≤ 32 KB) shape the contract: patches only on change, state kept small.
