# 24. The Repo list of issues and review requests is headed ISSUES

Date: 2026-11-13 · Status: accepted (owner, 2026-11-13)

## Context

ADR 0020 and screen set v2 head the Repo screen with review requests and assigned issues FOR YOU.
Every context screen carries a two-line header: the context tag (`REPO`, `BLUEBOX`) above the screen's name.
Read together, "REPO FOR YOU" does not say what the screen lists; the owner asked for "REPO ISSUES".

## Decision

1. The screen's header is `ISSUES` (firmware `screen_issues`, simulator, design system). With the tag it reads REPO / ISSUES.
2. Nothing else changes: review requests still come first, issues follow with their type badge (ADR 0020), and the twin contract is the same.

## Consequences

- Firmware and simulator only; an older cube keeps showing FOR YOU until it updates.
- The exported screenshot `docs/design/system/screens/GitHubIssues.png` still shows FOR YOU until the design is exported again.
- The empty state's wording ("Nothing for you") is unchanged.
