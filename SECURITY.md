# Security

## Reporting a vulnerability

Please do not open a public issue. Use GitHub's private vulnerability reporting on this repository (**Security → Report a vulnerability**). You will get an acknowledgement within 7 days.

## Scope

- Cloud code in `src/` and `infra/` (webhook validation, token handling, merge authorisation, pairing).
- Firmware in `firmware/` (Wi-Fi provisioning, device identity, OTA).

Out of scope: the Bluebox product itself (report to Dynatrace), GitHub, Azure.

## Design notes

- The device never holds GitHub or Bluebox tokens; they live in Key Vault and are used only by the Functions.
- Merging requires a signed one-time token issued after a physical hold on the device; voice alone cannot merge.
- Webhooks are verified with their HMAC signatures before any processing.
