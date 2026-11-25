# 25. Telemetry goes to Dynatrace over OpenTelemetry, not to Application Insights

Date: 2026-11-25 · Status: accepted (owner, 2026-11-25)

## Context

The cloud wrote its logs and traces to Application Insights and a Log Analytics workspace in the installer's resource group. That is a second place to look next to Dynatrace, which the cube already reads, and its SDK pinned the Functions to Application Insights 2.x (3.x crashed the worker on start).
The cube's logs live only in a RAM ring buffer behind its web panel, and a voice question cannot be followed from the cube through the Functions to the speech and chat calls.

## Decision

1. The Functions export logs, metrics and spans with OpenTelemetry over OTLP/HTTP (protobuf) to the Dynatrace environment's `/api/v2/otlp`, with delta metric temporality and `service.name` `bluebox-cube-functions` (`Infrastructure/Telemetry.cs`). Spans cover Functions invocations and outgoing HTTP calls.
2. The ingest token is an access token with `logs.ingest`, `metrics.ingest` and `openTelemetryTrace.ingest`, separate from the read-only platform token of ADR 0005. It and the OTLP endpoint are Key Vault secrets (`dynatrace-ingest-token`, `dynatrace-otlp-endpoint`) that `scripts/deploy.sh` stores and the app reads through Key Vault references.
3. Without both values, or while a reference is unresolved, the app runs without export and says so on start. Telemetry is optional, like the Dynatrace source.
4. Application Insights, the Log Analytics workspace and the Monitoring Metrics Publisher role are removed from `infra/`.
5. The cube's warnings and errors reach Dynatrace through the cloud over the existing MQTT connection, and the cube sends `traceparent` so a voice question is one trace. Both are separate changes under this decision.

## Consequences

- Only the worker exports. The Functions host runs with `telemetryMode: OpenTelemetry` but gets no OTLP settings, so host-level failures (the worker not starting, binding errors) show only in the Function App's log stream, not in Dynatrace.
- An install without a Dynatrace environment has no telemetry store at all; the log stream is what remains.
- A rotated ingest token takes effect after a restart of the Function App, or when App Service refreshes Key Vault references (within a day).
- Existing clouds keep their Application Insights and Log Analytics resources until they are deleted by hand (`docs/deploy.md`, section 4).
