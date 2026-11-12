# 19. A finding's category is one of five badges

Date: 2026-11-12 · Status: proposed

## Context

Screen set v2 (`docs/design/system`, issue #86) gives every finding row a category badge, like Bluebox's web app: AVAILABILITY red, ERROR amber, SLOWDOWN, RESOURCE and CUSTOM neutral.
`findings[].category` in the contract is free text (`maxLength` 40). The cloud copies Dynatrace's `event.category` into it (`AVAILABILITY`, `ERROR`, `SLOWDOWN`, `RESOURCE_CONTENTION`, `CUSTOM_ALERT`, `MONITORING_UNAVAILABLE`, `INFO`, ...), and the examples carried words like "Error rate anomaly".
Mapping free text on the cube would be fragile, and AGENTS.md rule 2 keeps such decisions out of the firmware.

## Decision

`category` becomes an enum: `availability`, `error`, `slowdown`, `resource`, `custom`.
The cloud folds what the source says into it (`CubeProjection.Category`): availability or unavailable → `availability`, error or failure → `error`, slow, latency or response time → `slowdown`, resource or saturation → `resource`, anything else that is not empty → `custom`, nothing → absent (no badge).
Findings from Bluebox investigations (the MCP-only tier) have no category and so no badge.

## Consequences

- A finding row is title, then badge, age and entity on one line; the design's three-line row does not fit two rows above "+N more" on the 466 px circle.
- The cube still maps free text by the same words, for twins from an older cloud.
- A new Dynatrace category shows as CUSTOM until the mapping learns it.
