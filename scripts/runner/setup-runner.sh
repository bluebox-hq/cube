#!/usr/bin/env bash
# GitHub Actions runners as an Azure Container Apps job in your own subscription (docs/ci-runner.md):
# event-driven, one container per queued job, scaled to zero when nothing runs.
#
# Needs: az (logged in), gh (logged in as a repository admin), bash 3.2+ (macOS default works).
# Docker only if ACR Tasks are not available in the subscription (fallback build).
# Settings (environment variables):
#   SUB         subscription id or name (required)
#   GITHUB_PAT  fine-grained token for this repository only: Administration read/write, Actions read,
#               Metadata read (required; asked for if not set; stored only as a Container Apps secret)
#   RG          resource group (default rg-bbcube-runner)
#   LOC         region (default northeurope)
#   REPO        owner/repo (default: the repository this checkout belongs to)
#   MAX         jobs at the same time (default 4)
#   USE_IT      1 (default) also sets the repository variable CI_RUNS_ON so CI uses the runners
set -euo pipefail
trap 'echo "setup-runner.sh: failed at line $LINENO: $BASH_COMMAND" >&2' ERR

: "${SUB:?set SUB to the subscription id or name}"
RG="${RG:-rg-bbcube-runner}"
LOC="${LOC:-northeurope}"
REPO="${REPO:-$(gh repo view --json nameWithOwner -q .nameWithOwner)}"
MAX="${MAX:-4}"
USE_IT="${USE_IT:-1}"
OWNER="${REPO%%/*}"
NAME="${REPO#*/}"
ENVNAME="bbcube-runner-env"
JOB="bbcube-runner"
IDENTITY="bbcube-runner-id"
TAG="$(date +%Y%m%d%H%M)"
here="$(cd "$(dirname "$0")" && pwd)"

command -v az >/dev/null || { echo "az CLI is missing" >&2; exit 1; }
command -v gh >/dev/null || { echo "gh CLI is missing" >&2; exit 1; }
az account show >/dev/null 2>&1 || { echo "az is not logged in: run 'az login'" >&2; exit 1; }
gh auth status >/dev/null 2>&1 || { echo "gh is not logged in: run 'gh auth login'" >&2; exit 1; }
if [ -z "${GITHUB_PAT:-}" ]; then
    printf 'Fine-grained GitHub token for %s (Administration RW, Actions R, Metadata R): ' "$REPO"
    read -rs GITHUB_PAT
    echo
fi
code="$(curl -s -o /dev/null -w '%{http_code}' -X POST -H "Authorization: Bearer $GITHUB_PAT" \
    "https://api.github.com/repos/$REPO/actions/runners/registration-token")"
[ "$code" = "201" ] || { echo "The token cannot create runner registration tokens for $REPO (HTTP $code)." >&2; exit 1; }

az account set --subscription "$SUB"
echo "Subscription: $(az account show --query name -o tsv); repository: $REPO"
echo "Azure CLI extension containerapp..."
az extension add --name containerapp --upgrade --yes
for p in Microsoft.App Microsoft.ContainerRegistry Microsoft.ManagedIdentity; do
    echo "Resource provider $p..."
    az provider register -n "$p" --wait -o none
done

az group create -n "$RG" -l "$LOC" --tags project=bluebox-cube role=ci-runner -o none

# Registry: Basic, no admin user; the job pulls with its managed identity.
ACR="$(az acr list -g "$RG" --query '[0].name' -o tsv)"
if [ -z "$ACR" ]; then
    ACR="bbcuberunner$(printf '%04x%04x' "$RANDOM" "$RANDOM")" # registry names are global
    az acr create -g "$RG" -n "$ACR" --sku Basic --admin-enabled false -o none
fi
SERVER="$(az acr show -n "$ACR" --query loginServer -o tsv)"
IMAGE="$SERVER/bbcube-runner:$TAG"

echo "Building the runner image (ESP-IDF base, about 10 minutes)..."
if ! az acr build -r "$ACR" -t "bbcube-runner:$TAG" --platform linux/amd64 "$here"; then
    echo "ACR Tasks failed (some subscriptions don't allow them); building with local Docker instead." >&2
    command -v docker >/dev/null || { echo "Docker is not installed either; install Docker Desktop and run again." >&2; exit 1; }
    az acr login -n "$ACR"
    docker buildx build --platform linux/amd64 -t "$IMAGE" --push "$here"
fi

az identity create -g "$RG" -n "$IDENTITY" -o none
ID="$(az identity show -g "$RG" -n "$IDENTITY" --query id -o tsv)"
PRINCIPAL="$(az identity show -g "$RG" -n "$IDENTITY" --query principalId -o tsv)"
az role assignment create --assignee-object-id "$PRINCIPAL" --assignee-principal-type ServicePrincipal \
    --role AcrPull --scope "$(az acr show -n "$ACR" --query id -o tsv)" -o none 2>/dev/null || true

if ! az containerapp env show -g "$RG" -n "$ENVNAME" >/dev/null 2>&1; then
    az containerapp env create -g "$RG" -n "$ENVNAME" -l "$LOC" --logs-destination none -o none
fi

echo "Waiting a minute for the AcrPull role to take effect..."
sleep 60

job_args=(
    --image "$IMAGE" --registry-server "$SERVER" --registry-identity "$ID"
    --cpu 4 --memory 8Gi
    --secrets "github-pat=$GITHUB_PAT"
    --env-vars "GITHUB_PAT=secretref:github-pat" "REPO=$REPO" "LABELS=bbcube"
    --replica-timeout 3600 --replica-retry-limit 0 --replica-completion-count 1 --parallelism 1
    --min-executions 0 --max-executions "$MAX" --polling-interval 20
    --scale-rule-name github-runner --scale-rule-type github-runner
    --scale-rule-metadata "githubAPIURL=https://api.github.com" "owner=$OWNER" "runnerScope=repo"
        "repos=$NAME" "targetWorkflowQueueLength=1" "labels=bbcube"
    --scale-rule-auth "personalAccessToken=github-pat"
)
if az containerapp job show -g "$RG" -n "$JOB" >/dev/null 2>&1; then
    az containerapp job secret set -g "$RG" -n "$JOB" --secrets "github-pat=$GITHUB_PAT" -o none
    az containerapp job update -g "$RG" -n "$JOB" --image "$IMAGE" -o none
    echo "Updated $JOB to $IMAGE."
else
    az containerapp job create -g "$RG" -n "$JOB" --environment "$ENVNAME" --trigger-type Event \
        --mi-user-assigned "$ID" "${job_args[@]}" -o none
    echo "Created $JOB."
fi
unset GITHUB_PAT

if [ "$USE_IT" = "1" ]; then
    gh variable set CI_RUNS_ON --repo "$REPO" --body '["self-hosted","bbcube"]'
    echo "CI now runs on Container Apps (repository variable CI_RUNS_ON). Push to a PR to start a run."
fi
