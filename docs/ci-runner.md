# CI on your own runner

Every workflow job runs on `${{ fromJSON(vars.CI_RUNS_ON || '"ubuntu-latest"') }}`:

| Repository variable `CI_RUNS_ON` | Jobs run on |
| --- | --- |
| not set (default) | GitHub-hosted `ubuntu-latest` |
| `["self-hosted","bbcube"]` | the runner VM below |

Switch with `gh variable set CI_RUNS_ON --body '["self-hosted","bbcube"]'` and back with `gh variable delete CI_RUNS_ON`.
A pull request picks the workflow up from its merge commit, so after switching, push to the PR (or update it from `main`) to start a run on the new runner; *Re-run* repeats the old run on the old runner.

## Why

GitHub-hosted minutes on a private repository are billed. When they stop (spending limit reached, a failed payment), no job starts: *"The job was not started because recent account payments have failed or your spending limit needs to be increased."*
Self-hosted runners do not use GitHub-hosted minutes.

## Create the runner VM

```sh
SUB="<subscription id or name>" bash scripts/runner/setup-runner.sh
```

Needs `az` (logged in) and `gh` (logged in as a repository admin). Optional: `RG` (default `rg-bbcube-runner`), `LOC` (`northeurope`), `SIZE` (`Standard_B2as_v2`), `RUNNERS` (2), `USE_IT=0` to create it without switching CI over.

What it does:

- Creates resource group `rg-bbcube-runner` with one Ubuntu 24.04 VM `bbcube-runner`, a 64 GB Standard SSD and a public IP for outbound traffic. **No inbound port is open.**
- Gets a runner registration token from GitHub (`gh api …/actions/runners/registration-token`). The token is valid for one hour and only registers runners. It goes to the VM in its custom data and is never printed.
- On first boot `scripts/runner/runner-init.sh` installs Docker, Azure CLI with Bicep, Python, pipx, jq and git. It registers `RUNNERS` runners named `bbcube-runner-N` with the label `bbcube` as systemd services under user `runner`.
- Sets `CI_RUNS_ON`.

The runner user has passwordless `sudo` and is in the `docker` group, as on GitHub-hosted runners. Jobs need this to install packages (`playwright install --with-deps`). A job-started hook gives the workspace back to `runner`, because the ESP-IDF Docker action writes files as root. Old Docker images are pruned weekly.

The VM holds no Azure or GitHub credentials beyond the runners' own registration. CI never deploys anything.

## Cost

`Standard_B2as_v2` running all month is roughly 50–60 EUR, plus the disk (about 5 EUR) and the public IP (about 3 EUR). Stop the VM when you don't need CI; a stopped (deallocated) VM costs only the disk and IP:

```sh
az vm deallocate -g rg-bbcube-runner -n bbcube-runner   # stop
az vm start      -g rg-bbcube-runner -n bbcube-runner   # start; the runners come back online by themselves
```

Jobs queued while the VM is stopped wait up to 24 h, then fail.

## Check and fix

- Runners: repository **Settings → Actions → Runners**, or `gh api repos/pawel-siwek/bluebox-cube/actions/runners -q '.runners[] | "\(.name) \(.status)"'`.
- First-boot log: `az vm run-command invoke -g rg-bbcube-runner -n bbcube-runner --command-id RunShellScript --scripts 'tail -80 /var/log/cloud-init-output.log'`.
- A runner offline after a restart: `az vm run-command invoke … --scripts 'cd /home/runner/r1 && ./svc.sh status'`.
- Disk full: `az vm run-command invoke … --scripts 'docker system prune -af'`.

## Remove

```sh
gh variable delete CI_RUNS_ON          # CI back to GitHub-hosted runners
az group delete -n rg-bbcube-runner --yes
```

Then remove the offline runners under **Settings → Actions → Runners**.
