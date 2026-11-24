#!/usr/bin/env bash
# Repository settings that cannot live in files. Run as a repository admin:
#   gh auth login && ./scripts/repo-setup.sh [owner/repo]
#
# Safe to run again: settings are patched, rulesets are updated by name, labels are forced.
# The script does not change the visibility. Make the repository public in Settings when it is
# ready, then run the script again: secret scanning, push protection and private vulnerability
# reporting need either a public repository or GitHub Advanced Security.
#
# With one required review plus CODEOWNERS a sole maintainer cannot approve their own PRs;
# repository admins merge through the ruleset bypass (pull requests only).
set -euo pipefail
REPO="${1:-bluebox-hq/cube}"

echo "▸ repository settings"
gh api -X PATCH "repos/$REPO" \
  -F allow_squash_merge=true -F allow_merge_commit=false -F allow_rebase_merge=false \
  -f squash_merge_commit_title=PR_TITLE -f squash_merge_commit_message=PR_BODY \
  -F delete_branch_on_merge=true -F allow_update_branch=true \
  -F has_discussions=true -F has_wiki=false -F has_issues=true >/dev/null

echo "▸ actions: enabled, read-only token, workflows cannot approve pull requests"
gh api -X PUT "repos/$REPO/actions/permissions" -F enabled=true -f allowed_actions=all >/dev/null
gh api -X PUT "repos/$REPO/actions/permissions/workflow" \
  -f default_workflow_permissions=read -F can_approve_pull_request_reviews=false >/dev/null
if [ "$(gh api "repos/$REPO" --jq .private)" = "false" ]; then
  # Every outside contributor's first workflow run waits for a maintainer.
  gh api -X PUT "repos/$REPO/actions/permissions/fork-pr-contributor-approval" \
    -f approval_policy=all_external_contributors >/dev/null
fi

echo "▸ security features"
gh api -X PUT "repos/$REPO/vulnerability-alerts" >/dev/null
gh api -X PUT "repos/$REPO/automated-security-fixes" >/dev/null
if ! gh api -X PATCH "repos/$REPO" --input - >/dev/null 2>&1 <<'JSON'
{"security_and_analysis":{"secret_scanning":{"status":"enabled"},"secret_scanning_push_protection":{"status":"enabled"}}}
JSON
then
  echo "  secret scanning: not available yet (private without Advanced Security); run again once public"
fi
gh api -X PUT "repos/$REPO/private-vulnerability-reporting" >/dev/null 2>&1 \
  || echo "  private vulnerability reporting: not available yet; run again once public"

# Creates the ruleset, or replaces the one with the same name.
ruleset() { # $1 = name, stdin = ruleset JSON
  local body id
  body="$(cat)"
  id="$(gh api "repos/$REPO/rulesets" --jq ".[] | select(.name == \"$1\") | .id")"
  if [ -n "$id" ]; then
    gh api -X PUT "repos/$REPO/rulesets/$id" --input - <<<"$body" >/dev/null
  else
    gh api -X POST "repos/$REPO/rulesets" --input - <<<"$body" >/dev/null
  fi
}

echo "▸ old rulesets from the private repository"
for old in "branch naming" siwekR; do
  id="$(gh api "repos/$REPO/rulesets" --jq ".[] | select(.name == \"$old\") | .id")"
  [ -z "$id" ] || gh api -X DELETE "repos/$REPO/rulesets/$id" >/dev/null
done

# CodeQL skips itself while the repository is private, so its checks are required only once it is public.
# c-cpp joins this list after its first green run.
checks='[{ "context": "hygiene" }, { "context": "dotnet" }, { "context": "simulator" }, { "context": "firmware" }, { "context": "infra" }]'
if [ "$(gh api "repos/$REPO" --jq .private)" = "false" ]; then
  checks="$(jq -c '. + [{ "context": "analyze (csharp)" }, { "context": "analyze (javascript-typescript)" }, { "context": "analyze (actions)" }]' <<<"$checks")"
fi

echo "▸ ruleset: protect main"
jq --argjson checks "$checks" '.rules |= map(if .type == "required_status_checks" then .parameters.required_status_checks = $checks else . end)' <<'JSON' | ruleset main
{
  "name": "main",
  "target": "branch",
  "enforcement": "active",
  "conditions": { "ref_name": { "include": ["~DEFAULT_BRANCH"], "exclude": [] } },
  "rules": [
    { "type": "deletion" },
    { "type": "non_fast_forward" },
    { "type": "required_linear_history" },
    { "type": "pull_request", "parameters": {
        "required_approving_review_count": 1,
        "dismiss_stale_reviews_on_push": true,
        "require_code_owner_review": true,
        "require_last_push_approval": false,
        "required_review_thread_resolution": true,
        "allowed_merge_methods": ["squash"] } },
    { "type": "required_status_checks", "parameters": {
        "strict_required_status_checks_policy": true,
        "required_status_checks": [] } }
  ],
  "bypass_actors": [ { "actor_id": 5, "actor_type": "RepositoryRole", "bypass_mode": "pull_request" } ]
}
JSON

echo "▸ ruleset: branch names are <type>/<short-name>"
ruleset "branch names" <<'JSON'
{
  "name": "branch names",
  "target": "branch",
  "enforcement": "active",
  "conditions": { "ref_name": { "include": ["~ALL"], "exclude": [
    "~DEFAULT_BRANCH", "refs/heads/feat/*", "refs/heads/fix/*", "refs/heads/docs/*", "refs/heads/chore/*",
    "refs/heads/refactor/*", "refs/heads/test/*", "refs/heads/ci/*", "refs/heads/dependabot/**" ] } },
  "rules": [ { "type": "creation" } ],
  "bypass_actors": []
}
JSON

echo "▸ ruleset: release tags cannot be moved or deleted"
ruleset tags <<'JSON'
{ "name": "tags", "target": "tag", "enforcement": "active",
  "conditions": { "ref_name": { "include": ["refs/tags/v*"], "exclude": [] } },
  "rules": [ { "type": "deletion" }, { "type": "non_fast_forward" }, { "type": "update" } ],
  "bypass_actors": [ { "actor_id": 5, "actor_type": "RepositoryRole", "bypass_mode": "always" } ] }
JSON

echo "▸ labels"
while IFS='|' read -r name color desc; do
  gh label create "$name" -R "$REPO" --color "$color" --description "$desc" --force >/dev/null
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
LABELS

echo "done."
