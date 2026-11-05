#!/usr/bin/env bash
# One-time repository settings that cannot live in files. Run once as the repo owner:
#   gh auth login && ./scripts/repo-setup.sh
#
# Notes for a solo owner: with one required review plus CODEOWNERS you cannot
# approve your own PRs — merge through the admin bypass or set the count to 0.
# `CodeQL` joins the required checks when the repo goes public (code scanning
# needs Advanced Security while private). Secret scanning / push protection and
# private vulnerability reporting are likewise public-only without GHAS.
set -euo pipefail
REPO="${1:-pawel-siwek/bluebox-cube}"

echo "▸ repository settings (private until the data-source question in docs/HANDOFF.md is answered)"
gh api -X PATCH "repos/$REPO" \
  -F private=true \
  -F allow_squash_merge=true -F allow_merge_commit=false -F allow_rebase_merge=false \
  -F squash_merge_commit_title=PR_TITLE -F squash_merge_commit_message=PR_BODY \
  -F delete_branch_on_merge=true -F has_discussions=true -F allow_update_branch=true >/dev/null

echo "▸ security features"
gh api -X PATCH "repos/$REPO" --input - >/dev/null <<'JSON'
{"security_and_analysis":{"secret_scanning":{"status":"enabled"},"secret_scanning_push_protection":{"status":"enabled"}}}
JSON
gh api -X PUT "repos/$REPO/vulnerability-alerts" >/dev/null
gh api -X PUT "repos/$REPO/automated-security-fixes" >/dev/null
gh api -X PUT "repos/$REPO/private-vulnerability-reporting" >/dev/null

echo "▸ ruleset: protect main"
gh api -X POST "repos/$REPO/rulesets" --input - >/dev/null <<'JSON'
{
  "name": "main",
  "target": "branch",
  "enforcement": "active",
  "conditions": { "ref_name": { "include": ["~DEFAULT_BRANCH"], "exclude": [] } },
  "rules": [
    { "type": "deletion" },
    { "type": "non_fast_forward" },
    { "type": "required_linear_history" },
    { "type": "required_signatures" },
    { "type": "pull_request", "parameters": {
        "required_approving_review_count": 1,
        "dismiss_stale_reviews_on_push": true,
        "require_code_owner_review": true,
        "require_last_push_approval": false,
        "required_review_thread_resolution": true,
        "automatic_copilot_code_review_enabled": true,
        "allowed_merge_methods": ["squash"] } },
    { "type": "required_status_checks", "parameters": {
        "strict_required_status_checks_policy": true,
        "required_status_checks": [
          { "context": "hygiene" }, { "context": "dotnet" }, { "context": "firmware" }, { "context": "infra" } ] } }
  ],
  "bypass_actors": [ { "actor_id": 5, "actor_type": "RepositoryRole", "bypass_mode": "pull_request" } ]
}
JSON

echo "▸ ruleset: tags are created by release-please only"
gh api -X POST "repos/$REPO/rulesets" --input - >/dev/null <<'JSON'
{ "name": "tags", "target": "tag", "enforcement": "active",
  "conditions": { "ref_name": { "include": ["refs/tags/v*"], "exclude": [] } },
  "rules": [ { "type": "deletion" }, { "type": "non_fast_forward" }, { "type": "update" } ],
  "bypass_actors": [ { "actor_id": 5, "actor_type": "RepositoryRole", "bypass_mode": "always" } ] }
JSON

echo "▸ labels"
while IFS='|' read -r name color desc; do
  gh label create "$name" --color "$color" --description "$desc" --force >/dev/null
done <<'LABELS'
bug|d73a4a|Something is broken
enhancement|a2eeef|New capability
contract|0052ff|Changes the cloud ↔ cube state contract
cloud|1d76db|Functions, Core, relay
simulator|5319e7|Browser cube
firmware|e99695|ESP-IDF / LVGL
hardware|fbca04|Enclosure, dock, wiring
infra|c2e0c6|Bicep, Azure
docs|0075ca|Documentation, ADRs
security|b60205|Security-relevant
good first issue|7057ff|Small and well-scoped
dependencies|ededed|Dependabot
autorelease: pending|ededed|release-please
LABELS

echo "done. Still manual: Settings → Actions → Workflow permissions: read-only + allow GitHub Actions to create PRs (release-please)."
