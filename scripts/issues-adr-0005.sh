#!/usr/bin/env bash
# Opens one issue per known limitation in ADR 0005. Run once: gh auth login && ./scripts/issues-adr-0005.sh
set -euo pipefail
REPO="${1:-pawel-siwek/bluebox-cube}"
gh label create upstream --repo "$REPO" --color 5319e7 --description "Needs a change in Bluebox" --force >/dev/null
gh label create local --repo "$REPO" --color 0e8a16 --description "Can be solved in this repo" --force >/dev/null

issue() { # id label title body
  gh issue create --repo "$REPO" --label "$2" --label contract --title "$1: $3" --body "$4

Tracked in [ADR 0005](docs/adr/0005-data-sources-public-apis-only.md), limitation $1." >/dev/null
  echo "  $1"
}

issue L1 upstream "MCP has no routines tool" "The Routines screen shows \`unavailable\` with \`not_supported_by_source\`. Needs \`list_routines\` (name, last run status, runs in window). Data already feeds the Bluebox overview tiles."
issue L2 upstream "MCP has no findings list" "MCP-only users see open investigations by severity instead of findings. Needs \`list_findings\` (severity, entity, started_at)."
issue L3 upstream "No environment metrics in MCP" "Requests/min and telemetry events/min are available only with an own Dynatrace connection. Needs \`get_environment_summary\`."
issue L4 upstream "Managed Dynatrace connections hand out ingest-only tokens" "Users on a Bluebox-managed connection have no Dynatrace read path. Solved upstream by L2 + L3; locally the cube must treat it as a normal configuration."
issue L5 upstream "No outbound webhooks from Bluebox" "Functions poll MCP on a timer; Bluebox-backed screens lag by the poll interval while GitHub stays real-time. Needs outbound webhooks for investigation / finding / routine state changes."
issue L6 upstream "Access token is unscoped and carries full user identity" "High-value secret: Key Vault only, revocable in Bluebox, never on the device. Needs a read-only scoped token for MCP."
issue L7 local "Investigations are private to their owner" "The cube shows what the token owner can see, not the whole workspace. Say so on the pairing screen and in the pairing web page."
issue L8 local "MCP tool output shapes are documented but not versioned" "Tolerant parsing in the MCP source implementation plus contract tests on synthetic fixtures. Upstream: versioned output schemas."
issue L9 local "Tracking issue and fix are markdown sections, possibly truncated" "Parse the issue URL from the \`tracking_issue\` markdown; show a short excerpt only. Upstream: structured \`tracking_issue_url\`."
echo "done"
