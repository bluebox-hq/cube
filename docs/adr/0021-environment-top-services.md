# 21. Environment shows the top three services

Date: 2026-11-12 · Status: proposed

## Context

Screen set v2 (`docs/design/system`, issue #87) makes Environment the first Bluebox screen and gives it the three services that matter most: a status dot, the name, a sparkline of requests per minute over the last hour, requests per minute and one signal (error rate, or p95 when slow), and "+N healthy".
The twin has only aggregates: services needing attention as n of m, one traffic number and one sparkline for the whole environment.
Bluebox's `list_services` has health and a problem count but no metrics, so per-service numbers can only come from the owner's own Dynatrace (ADR 0005 tier); without it the screen is hidden (#83).

## Decision

1. **Source.** One DQL query per refresh: requests, failed requests and the 95th percentile response time per service, last hour, 5-minute steps, the 50 busiest (`DynatraceGrailSource.ServiceMetricsQuery`). A failure of this query alone does not fail the Dynatrace tier; the section becomes `source_error`.
2. **Status**, decided in the cloud (`CubeProjection.TopServices`): `failing` when at least 5 % of the hour's requests failed; `slow` when the p95 of the last complete 5 minutes is at least 1 s, or an open Davis problem affects the service; else `ok`. Services without requests in the hour are not measured and are skipped.
3. **Order:** failing, then slow, then by requests per minute; at most three. `healthy` counts the other measured services that are ok.
4. **Contract:** optional section `environment.services` (`ok` with `items` and `healthy`, or `unavailable`), each item `name`, `status`, `requestsPerMin`, `errorRate`, optional `p95Ms` and an 18-point `sparkline`.
5. The voice context lists the top services too.

## Consequences

- One more Grail query per refresh and cube (timeseries, no log scan).
- The thresholds are constants in `CubeProjection` (`FailingErrorRate`, `SlowP95Ms`); tuning them is a code change.
- The metric keys (`dt.service.request.failure_count`, `percentile(dt.service.request.response_time, 95)`) are from the semantic dictionary and not yet checked against the owner's environment.
- The cube keeps the section small (32-byte names, 0–255 sparkline): about 210 bytes in each of the three copies of the state in internal RAM (ADR 0012).
- An older cloud sends no `services`; the cube then shows the previous Environment layout.
