#!/bin/bash
# One Container Apps job execution = one GitHub Actions job (docs/ci-runner.md).
# As root: read GITHUB_PAT, get a one-hour registration token, drop GITHUB_PAT. Then register and run
# an ephemeral runner as user "runner" with an environment that never contained the PAT, so job
# steps cannot read it (not from their environment, not from /proc/1/environ after the final exec).
set -euo pipefail
: "${GITHUB_PAT:?}" "${REPO:?}"
LABELS="${LABELS:-bbcube}"

token="$(curl -fsSL -X POST \
    -H "Authorization: Bearer ${GITHUB_PAT}" -H "Accept: application/vnd.github+json" \
    "https://api.github.com/repos/${REPO}/actions/runners/registration-token" | jq -r .token)"
unset GITHUB_PAT

cd /actions-runner
setpriv --reuid=runner --regid=runner --init-groups env HOME=/home/runner USER=runner \
    ./config.sh --unattended --ephemeral --disableupdate --replace \
    --url "https://github.com/${REPO}" --token "$token" \
    --labels "$LABELS" --name "aca-$(hostname)" --work /home/runner/_work
exec setpriv --reuid=runner --regid=runner --init-groups env HOME=/home/runner USER=runner ./run.sh
