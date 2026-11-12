# Screen set v2: what engineering needs

Design: [`../system/README.md`](../system/README.md) (Header, Ticker, Rows, Environment, Content rules) and the artboards in [`../system/src`](../system/src).
This brief lists, per screen, the data each element needs and whether the contract ([`contracts/cube-state.schema.json`](../../../contracts/cube-state.schema.json)), the cube parser (`firmware/main/cube_state.h`) and the cloud already have it.

**Any change under `contracts/` needs the owner's approval first** (CLAUDE.md). The rows marked "contract change" are proposals for that conversation, not decisions.

Legend: **have** = in the contract and parsed on the cube · **cloud only** = the cloud reads it but the contract does not carry it · **new** = nobody reads it yet.

## All screens

| Element | Needs | Status |
| --- | --- | --- |
| Context tag (BLUEBOX, REPO) | nothing; firmware text at `Y_CONTEXT` 20 | firmware only |
| Ticker on the first row | the row's full title | have (titles are `maxLength` 80; findings 120, the cube keeps 95 bytes in `CS_TITLE`) |
| Carousel dwell for a ticker | title width in px, measured on the cube | firmware only |
| "as of HH:MM" on empty and failing states (Freshness) | when the source last answered | have: `sources.<github,bluebox,dynatrace>.lastOkAt` (`cs_source_t.last_ok_at`). For coding agents: `agents.sources.*.lastOkAt` is in the contract but **not parsed** on the cube |
| "0" vs "–" vs hidden | answered-empty vs failing vs not connected | have: `sources.*.status` and the `unavailable` sections |
| Human reason on "–" ("Can't reach Dynatrace") | reason | have: `unavailable.reason` (three codes); the text is firmware copy. A finer reason (token rejected, timeout) would be a contract change |

## Bluebox: Environment (default screen)

| Element | Needs | Status |
| --- | --- | --- |
| Three service rows, worst first, not-measured skipped | a list of services with a status | **new**. Contract has only aggregates (`environment.attention.services` as n/of, `traffic.requestsPerMin`, one `traffic.sparkline`). Bluebox `list_services` gives `service_name`, `health`, `problem_count`, no metrics |
| Status dot | `ok` / `slow` / `failing` per service | **new** |
| Name | service name (cut to ~40) | cloud only (`BlueboxService.Name`) |
| Requests per minute | number | **new** per service |
| Error rate or p95 | error rate (%) and p95 (ms) per service; the cloud may send only the one to show | **new** |
| Sparkline, last hour | 12–24 points normalised 0–1 (reuse `$defs/sparkline`) of requests per minute | **new** per service; the cube keeps `CS_SPARK` 18 points |
| "+9 healthy" | count of measured services not shown | **new** (or reuse `attention.services.of`) |
| "as of 16:42" / amber "stale · 16:12" after 10 min | the timestamp of the newest data point behind the rows: the end of the Dynatrace series (last non-empty bucket), not the poll time | **new**. The contract has `environment.telemetry.lastEventAt` (telemetry only, not per-service metrics), `unavailable.asOf` (last successful read, only when unavailable) and `sources.dynatrace.lastOkAt` (when the cloud last reached Dynatrace, which can be newer than the data). Proposal: `environment.services` gains `asOf` (timestamp of the newest point across the three series). The cube compares it with its SNTP clock; no clock, no time shown |
| Hidden when Dynatrace is not connected | `sources.dynatrace.status` | have |

Contract change to propose: `environment.services: [{ name, status, requestsPerMin, errorRate, p95Ms, sparkline }]` (max 3, sorted by the cloud) plus `environment.healthy`. Source: Dynatrace (Grail timeseries for request count, failure rate and response time, last 60 min); the MCP-only tier has no metrics, so there the screen falls back to "–" with `not_supported_by_source`. Twin size: 3 × 24 numbers, fine.

## Bluebox: Findings

| Element | Needs | Status |
| --- | --- | --- |
| Hero "4 · 2 new" | `findings.total`, `findings.new` | have |
| Title (ticker on row 1) | `finding.title` | have |
| Category badge | category | have as free text (`finding.category`, cube `category[48]`), but values vary: examples carry "Error rate anomaly", "Error", "Slowdown"; Dynatrace sends `AVAILABILITY`, `ERROR`, `SLOWDOWN`, `RESOURCE_CONTENTION`, `CUSTOM_ALERT`, … The badge needs one of five words. Either the cloud normalises `category` to `availability|error|slowdown|resource|custom` (contract change: an enum) or the firmware maps free text (fragile). Proposal: enum, set by the cloud |
| Age "2d" | `finding.startedAt` | have |
| Entity line | `finding.entity` | have |
| Two rows instead of one featured finding | `findings.items` (max 4) | have |

## Bluebox: Investigations

| Element | Needs | Status |
| --- | --- | --- |
| Hero "7 · 3 new" | `investigations.total`, `.new` | have |
| Status icon, "running" / "report ready" | `item.status` (`investigating`, `resolved`, `needs_you`) | have |
| Title (ticker), age | `item.title`, `item.updatedAt` | have |

## Repo: Pull requests

| Element | Needs | Status |
| --- | --- | --- |
| Hero "6 open" | number of open PRs | have as list length (max 6, shown "6+"); a real total would be a contract change |
| Checks "✓ 4/4" | passed / total | have: `prs[].checks` (ratio) → `checks_n/checks_of`; cloud reads `ChecksPassed/ChecksTotal` |
| Checks colour: green / amber running / red failing | whether a check failed | partly: `status` has `running` and `ready` but no "failing". `checks.n < checks.of` with status not `running` is ambiguous. Proposal: `prs[].checksState: passing|running|failing` (contract change); the cloud already knows `ChecksFailed` for agents |
| Comment count (bubble + 2, hidden at 0) | issue comments + review comments | **new**. GitHub REST: `comments` and `review_comments` on `GET /repos/{owner}/{repo}/pulls/{n}` (not on the list endpoint), or `comments` on the issues list for the PR's issue. Contract change: `prs[].comments` |
| `repo #n` | `repo`, `number` | have |
| Hint "tap, then hold to merge" | first PR `status == ready` | have |

## Repo: For you

| Element | Needs | Status |
| --- | --- | --- |
| Header "FOR YOU" | nothing | firmware only |
| Hero "5 · 1 review" (total, reviews as the word) | total assigned + review requests, and the review count | partly: list length (max 6) and `issues[].kind == review_requested`. Exact totals above 6 would need `github.issuesTotal` / `github.reviewsTotal` (contract change) |
| Reviews first, amber "review · repo #n" | `kind`, sort order | have (`kind`); the sort belongs in the cloud |
| Issue type badge: BUG / FEATURE / TASK / custom, none = "issue" | issue type name | **new**. GitHub's native Issue Types come as `type.name` on the REST issue (`GET /repos/{owner}/{repo}/issues`); orgs and repos can define their own; many issues have none. Fallback from labels: `bug` → Bug, `enhancement`/`feature` → Feature, `task` → Task; `code-fix`, `sre-investigation` stay labels, not types. The cloud reads issues with Octokit (`GitHubAppSource`, `Issue.GetAllForRepository`); check whether the pinned Octokit exposes `type`, otherwise read the raw REST JSON with the installation token. Contract change: `issues[].type` (string, max 20; the cube shows up to 10 characters in caps) |
| Severity | `issues[].severity` | have; no longer drawn on the row (the type badge replaces the warning icon) |

## Coding agents

No change to data. Empty state uses `agents.total == 0` with `agents.state == ok`; "as of HH:MM" needs `agents.sources.*.lastOkAt` parsed on the cube.

## Sleep clock: news since you last looked (variant A)

| Element | Needs | Status |
| --- | --- | --- |
| Icon grey vs accent, dot | per source: is there anything new since the last pickup | have on the cube: `is_new` per investigation, PR and issue, `findings.new` / `investigations.new` counts, and `cube_state_agent_needs_owner()` for agents |
| "+2" next to a counter | number of new items per source | have for Bluebox (`investigations.new`, `findings.new`); Repo only by counting `is_new` in the lists (max 6). A `github.new` count would be a contract change |
| "Since the last pickup" | when the owner last looked | `pickup.away.since` ("last time the cube was lifted or tapped") is what `new` and `isNew` are measured from. **Keep it** when the Pickup screen goes, or move it (e.g. `seenAt`). The cube can also keep a local "seen" mark reset on pickup, so the cue clears at once without a round trip |
| Amber on the robot | an agent waits for the owner | have (`agents.waiting`) |
| One hop on arrival | the moment a new item appears | firmware: compare with the previous twin |
| Top LED field pulse (option) | same flags | firmware and cloud decide (ADR 0010); not part of this design |

## Removed screens

Pickup, Routines and History leave the screen set. Their contract sections (`pickup`, `routines`, `history`) can be deprecated in a later contract version, with one catch: the sleep clock's GitHub counter reads `history.prsOpen` (`screens.c`, falling back to the PR list length). Keep `history.prsOpen`, or move it to `github.prsOpen`, before dropping `history`. `sources.workspace` was only shown on Pickup. `pickup.away.since` must stay (see the sleep clock).

## Firmware notes (no contract change)

- `theme.h`: `Y_CONTEXT 20`; neutral badge fill on Repo `C_CTX_GH_DOT_OFF` (#2E3038), on Bluebox `C_LINE`.
- One ticker per screen, `lv_anim` on `translate_x`, 60 px/s, 1.5 s delay and repeat delay; off with reduced motion and night dimming.
- Badge: a label with `bg_opa` cover, radius 6, padding 0 8, `T_BODY` (the built-in Montserrat 24 is one weight, Medium; the design accepts it for badges).
