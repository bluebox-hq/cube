# 20. "For you" shows review requests first and each issue's type

Date: 2026-11-12 · Status: proposed

## Context

Screen set v2 (`docs/design/system`, issue #85) renames "Assigned to me" to FOR YOU. It lists review requests first, in amber, then issues with their type as a badge: BUG red, FEATURE blue, TASK and custom types neutral, and no badge (meta "issue") without a type.
The twin's issues have a kind (`assigned`, `review_requested`) and a severity from labels, but no type.
GitHub's native Issue Types come as `type.name` on the REST issue; most issues have none, and many repositories mark bugs and features with labels instead. Octokit 14, which the cloud uses, does not expose `type`.

## Decision

1. `github.issues[].type` (string, at most 20 characters, optional) in `contracts/cube-state.schema.json`: the Issue Type's name, or, without one, `Bug` / `Feature` / `Task` from the labels `bug`, `enhancement` or `feature`, `task`. Other labels (`code-fix`, `sre-investigation`) are not types. Review requests carry no type.
2. The cloud reads assigned issues from the REST JSON itself (`GET /repositories/{id}/issues` through Octokit's connection, parsed with System.Text.Json), so it sees `type` without a new dependency; still one call per repository.
3. The cloud sorts review requests first, then issues by severity and age.
4. The cube draws the type in caps, cut at 10 characters.

## Consequences

- Severity no longer has its own icon on the row; it still orders the list.
- The hero counts what the twin carries (at most 6 items, shown "6+"); exact totals would need another field.
