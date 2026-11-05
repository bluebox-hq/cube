# 5. Data sources: public APIs only — Bluebox MCP, optional Dynatrace, GitHub

Date: 2026-11-05 · Status: accepted (temporary)

**Revisit when** Bluebox MCP exposes routines, findings or environment metrics, or offers outbound webhooks. This ADR is expected to be superseded.

## Context

The screens in `docs/design` need investigations, findings, routines, environment metrics and a 30-day history. Bluebox has no outbound webhooks and no public REST API for these. It does have a publicly documented MCP server for coding agents, and the user may own the Dynatrace environment behind their workspace. This repository is public, so undocumented endpoints, scraping and recorded production payloads are out.

## Decision

The cloud reads three sources, all publicly documented:

1. **Bluebox MCP** (`https://app.bluebox.ai/v1/mcp`, Streamable HTTP, bearer token from *Account → Access tokens*, optional `X-Workspace-Id`). Read-only tools: `list_investigations`, `get_investigation`, `list_services`, `list_workspaces`. `ask` is not a data source. Polled on a timer; the token lives in Key Vault and never reaches the device.
2. **Dynatrace public APIs**, only when the user connected their own environment and can create a read token in it. Preferred: OAuth client or platform token with DQL on Grail; fallback: API token with `problems.read`, `metrics.read`, `entities.read`. Bluebox-managed connections hand out ingest-only tokens, so this tier is simply absent for those users — a normal configuration, not an error.
3. **GitHub** via a GitHub App: issues and PRs, review state, checks, merge, 30-day history, "while you were away" counts. Real-time through webhooks.

Two tiers follow, chosen at pairing:

| Screen / data | MCP only | MCP + own Dynatrace |
| --- | --- | --- |
| Investigations: status, title, root cause, fix, tracking issue | `get_investigation` | same |
| Findings: severity, entity, age | open investigations by severity | Davis problems |
| Entities needing attention | services only (`list_services has_problems=true`) | services, hosts, databases |
| Requests/min, telemetry events/min | unavailable | DQL / Metrics API |
| Routines | unavailable | unavailable |
| Last 30 days | GitHub + `list_investigations since=30d` | same |
| GitHub context, Assigned to me, merge | GitHub | GitHub |

Every field backed by Bluebox or Dynatrace carries an explicit `unavailable` state with a reason: `not_supported_by_source`, `dynatrace_not_connected` or `source_error`. The cube renders those states; it never guesses.

Details per source — endpoints, fields, poll intervals, failure handling — are in `contracts/sources.md`.

## Known limitations

| # | Limitation | Effect on the cube | Upstream fix |
| --- | --- | --- | --- |
| L1 | MCP has no routines tool | Routines screen shows unavailable | `list_routines` |
| L2 | MCP has no findings list | MCP-only users see investigations by severity | `list_findings` |
| L3 | No environment metrics in MCP | Requests/min and events/min only with own Dynatrace | `get_environment_summary` |
| L4 | Managed connections give ingest-only Dynatrace tokens | No Dynatrace read path for most users | solved by L2 + L3 |
| L5 | No outbound webhooks from Bluebox | Functions poll; Bluebox data lags by the poll interval, GitHub stays real-time | outbound webhooks |
| L6 | Access token is unscoped, full user identity | High-value secret: Key Vault only, revocable in Bluebox | read-only scoped token |
| L7 | Investigations are private to their owner | The cube shows what the token owner sees | none; say so in the pairing UI |
| L8 | MCP output shapes are documented but not versioned | Parsing may break on upstream change | tolerant parsing, contract tests on synthetic fixtures; versioned schemas upstream |
| L9 | Tracking issue and fix are markdown sections, possibly truncated | Parse the issue URL from markdown; show a short excerpt | structured `tracking_issue_url` |

Each limitation is tracked as an issue labelled `upstream` or `local`.

## Consequences

- The GitHub half of the product is complete on day one; the Bluebox half degrades gracefully by tier.
- `contracts/cube-state.schema.json` models availability per section, which the simulator and firmware must render.
- Pairing gains a required step (Bluebox token + workspace) and an optional one (Dynatrace).
- Fixtures in this repo are synthetic. Dynatrace scope names and token UI paths must be verified against current Dynatrace documentation before the Dynatrace tier is implemented.
