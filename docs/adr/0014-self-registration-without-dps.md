# 14. Cubes self-register in IoT Hub; DPS only on the manual path

Date: 2026-11-12 · Status: accepted (by the owner, 2026-11-13)

## Context

ADR [0002](0002-logic-in-azure-cube-is-a-thin-client.md) says the device holds "only Wi-Fi credentials and its DPS identity", and `AGENTS.md` rule 3 says "its own DPS key".
The code went another way: the cube asks for the 3-character cloud code, calls `POST /api/devices/hello` with a random device key it made itself, and after the owner approves it on the pairing page the Functions create the identity **directly in IoT Hub** and return the hub to connect to.
DPS is used only by the manual `pair/start` path, which needs a function key.
`docs/architecture/cloud.md` (PR #70) found the mismatch.

## Decision

Supersedes the "DPS identity" clause of ADR 0002; the rest of ADR 0002 stands.

1. The normal path is self-registration: device key generated on the cube, its hash stored by the cloud on approval, identity created in IoT Hub by the Functions.
2. The cube holds its Wi-Fi credentials, its own device id and key, and local settings (panel password record, preferences). Never a token for any service (ADR 0006).
3. DPS stays deployed for the manual path; it is not required for a cube to work.

## Consequences

- Device routes (firmware, voice) authenticate with the same device key hash.
- A factory reset creates a new identity; the cloud recovers soft-deleted Key Vault secrets (PR #31).
- `AGENTS.md` rule 3 says "its own device identity and key" (changed when the owner accepted this ADR, 2026-11-13).
- Whether DPS is removed later is a separate decision.

## Evidence

PR #16, #30, #31, #70; `firmware/main/net/cloud.c`; `src/Cube.Functions` (DeviceHello, PairingClaim).
