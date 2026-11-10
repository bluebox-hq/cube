#!/usr/bin/env bash
# A self-hosted GitHub Actions runner VM for this repository, in your own Azure subscription.
# Use it when GitHub-hosted minutes are not available (spending limit, failed payment) or too slow.
# docs/ci-runner.md explains what it creates, what it costs and how to switch CI back.
#
# Needs: az (logged in), gh (logged in as a repository admin), bash 3.2+ (macOS default works).
# Settings (environment variables):
#   SUB      subscription id or name (required)
#   RG       resource group (default rg-bbcube-runner)
#   LOC      region (default northeurope)
#   SIZE     VM size (default Standard_B2as_v2: 2 vCPU, 8 GB)
#   RUNNERS  runners on the VM, i.e. jobs at the same time (default 2)
#   REPO     owner/repo (default: the repository this checkout belongs to)
#   USE_IT   1 (default) also sets the repository variable CI_RUNS_ON so CI uses the runner
set -euo pipefail

: "${SUB:?set SUB to the subscription id or name}"
RG="${RG:-rg-bbcube-runner}"
LOC="${LOC:-northeurope}"
SIZE="${SIZE:-Standard_B2as_v2}"
RUNNERS="${RUNNERS:-2}"
REPO="${REPO:-$(gh repo view --json nameWithOwner -q .nameWithOwner)}"
USE_IT="${USE_IT:-1}"
VM="bbcube-runner"
here="$(cd "$(dirname "$0")" && pwd)"

command -v az >/dev/null || { echo "az CLI is missing" >&2; exit 1; }
command -v gh >/dev/null || { echo "gh CLI is missing" >&2; exit 1; }
az account show >/dev/null 2>&1 || { echo "az is not logged in: run 'az login'" >&2; exit 1; }
gh auth status >/dev/null 2>&1 || { echo "gh is not logged in: run 'gh auth login'" >&2; exit 1; }

az account set --subscription "$SUB"
echo "Subscription: $(az account show --query name -o tsv); repository: $REPO"

# A registration token is valid for one hour and only registers runners; the runners then hold
# their own credentials. It is passed to the VM in its custom data and never printed here.
TOKEN="$(gh api -X POST "repos/$REPO/actions/runners/registration-token" -q .token)"
init="$(mktemp)"
trap 'rm -f "$init"' EXIT
sed -e "s|@REPO@|$REPO|g" -e "s|@TOKEN@|$TOKEN|g" -e "s|@RUNNERS@|$RUNNERS|g" "$here/runner-init.sh" > "$init"

az group create -n "$RG" -l "$LOC" --tags project=bluebox-cube role=ci-runner -o none
if az vm show -g "$RG" -n "$VM" >/dev/null 2>&1; then
    echo "VM $VM already exists in $RG. Delete it first (docs/ci-runner.md) to rebuild it." >&2
    exit 1
fi
# No inbound port: the runners only connect out to GitHub. A public IP gives them outbound access
# (new Azure subnets have no default outbound). Manage the VM with 'az vm run-command'.
az vm create -g "$RG" -n "$VM" --image Ubuntu2404 --size "$SIZE" \
    --os-disk-size-gb 64 --storage-sku StandardSSD_LRS \
    --admin-username azureuser --generate-ssh-keys \
    --public-ip-sku Standard --nsg-rule NONE \
    --custom-data "$init" --tags project=bluebox-cube role=ci-runner -o none
echo "VM created; installing tools and registering $RUNNERS runner(s) (about 5 minutes)..."

for _ in $(seq 1 60); do
    online="$(gh api "repos/$REPO/actions/runners" -q '[.runners[] | select(.name | startswith("'"$VM"'")) | select(.status=="online")] | length')"
    [ "$online" -ge "$RUNNERS" ] && break
    sleep 15
done
gh api "repos/$REPO/actions/runners" -q '.runners[] | "\(.name)\t\(.status)\t\([.labels[].name] | join(","))"'
if [ "${online:-0}" -lt "$RUNNERS" ]; then
    echo "Not all runners are online yet. Check: az vm run-command invoke -g $RG -n $VM --command-id RunShellScript --scripts 'tail -50 /var/log/cloud-init-output.log'" >&2
    exit 1
fi

if [ "$USE_IT" = "1" ]; then
    gh variable set CI_RUNS_ON --repo "$REPO" --body '["self-hosted","bbcube"]'
    echo "CI now runs on the VM (repository variable CI_RUNS_ON). Re-run the failed checks of open PRs."
fi
