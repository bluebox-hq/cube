# CI on your own runners (Azure Container Apps)

> **Private forks only.** Do not set `CI_RUNS_ON` on a public repository. `ci.yml` runs on `pull_request`, so a pull request from any fork would run its code on your runners, in your Azure subscription. Public repositories get GitHub-hosted minutes for free.

Every workflow job runs on `${{ fromJSON(vars.CI_RUNS_ON || '"ubuntu-latest"') }}`:

| Repository variable `CI_RUNS_ON` | Jobs run on |
| --- | --- |
| not set (default) | GitHub-hosted `ubuntu-latest` |
| `["self-hosted","bbcube"]` | ephemeral runners in your Azure subscription, as below |

Switch with `gh variable set CI_RUNS_ON --body '["self-hosted","bbcube"]'`, back with `gh variable delete CI_RUNS_ON`.
A pull request takes the workflow from its merge commit. After switching, push to the PR (or update it from `main`) to start a run on the new runners; *Re-run* repeats the old run where it ran before.

## Why

GitHub-hosted minutes on a private repository are billed. When they stop (spending limit reached, a failed payment), no job starts: *"The job was not started because recent account payments have failed or your spending limit needs to be increased."*
Self-hosted runners do not use those minutes.

## How it works

- A **Container Apps job** (`bbcube-runner`, event-triggered) watches the repository's queue of jobs labelled `bbcube` (KEDA `github-runner` scaler, every 20 s).
- Each queued job starts one container. The container registers an **ephemeral** runner, runs that one job, and exits. With nothing queued, nothing runs.
- Each container gets 4 vCPU and 8 GiB. At most 4 run at once (`MAX`).
- **Image** (`scripts/runner/Dockerfile`): ESP-IDF v5.5 as the base. On top of it:
  - the GitHub Actions runner, Node 22, Azure CLI with Bicep, gh, pipx;
  - gitleaks and the Chromium libraries for Playwright.

  It lives in a Basic Azure Container Registry in the same resource group, and the job pulls it with a managed identity (AcrPull). No registry password exists.
- **No Docker inside Container Apps.** Where a workflow uses Docker on hosted runners, it does the same thing directly when `runner.environment == 'self-hosted'`:
  - firmware: `idf.py build` instead of `espressif/esp-idf-ci-action`;
  - secrets scan: the gitleaks binary instead of the container;
  - Playwright: browsers only, because the system libraries are already in the image.

## GitHub token

The scaler and the registration need a **fine-grained personal access token**, limited to this repository:

| Permission | Access |
| --- | --- |
| Administration | Read and write (runner registration tokens) |
| Actions | Read (queued jobs) |
| Metadata | Read |

It is stored only as the Container Apps secret `github-pat`.
`scripts/runner/start.sh` reads it as root, exchanges it for a one-hour registration token, and drops it.
It then starts the runner as user `runner` from an environment that never contained the token, so workflow steps cannot read it.
Jobs run without root; the image's `sudo` only runs the command as the same user.
When the token expires, runners stop starting. Create a new one and run the setup script again: it updates the secret and the image.

## Create or update

```sh
SUB="<subscription id or name>" bash scripts/runner/setup-runner.sh
```

Needs `az` (logged in) and `gh` (logged in as a repository admin). The script asks for the token, or reads it from `GITHUB_PAT`. Optional settings: `RG` (default `rg-bbcube-runner`), `LOC` (`northeurope`), `MAX` (4), `USE_IT=0` to set it up without switching CI.

It does the following:

1. Creates the resource group, the registry and the identity.
2. Builds the image with ACR Tasks, about 10 minutes. If the subscription does not allow ACR Tasks, it builds with local Docker instead (`linux/amd64`).
3. Creates the Container Apps environment (Consumption, no Log Analytics) and the job.
4. Sets `CI_RUNS_ON`.

Running it again rebuilds the image under a new tag and points the job at it.

## Cost

| Resource | Cost |
| --- | --- |
| Container Apps | Only while a job runs. 4 vCPU and 8 GiB cost roughly 0.4 EUR per hour, after the monthly free grant (180 000 vCPU-seconds). A typical CI run is a few minutes per job. |
| Container Registry Basic | about 5 EUR a month |
| Container Apps environment, identity | free |

## Check and fix

- **Executions:**

  ```sh
  az containerapp job execution list -g rg-bbcube-runner -n bbcube-runner -o table
  ```

  Each execution is one job. Runners show up briefly under **Settings → Actions → Runners** as `aca-…`.
- **A job waits for a runner:**
  - the label must be `bbcube`;
  - `CI_RUNS_ON` must be set;
  - the token must not have expired. Run `az containerapp job show -g rg-bbcube-runner -n bbcube-runner --query properties.configuration.eventTriggerConfig`.
- **A container fails at start:** see the execution's log stream in the portal (Container Apps job → Execution history → Logs), or add Log Analytics to the environment.
- **Executions finish in a minute as *Succeeded* but the jobs stay queued:** the runner in the image is too old, and GitHub no longer sends jobs to it. Run the setup script again to rebuild the image with the latest runner. Containers also self-update when needed, at the cost of a slower start.
- **Slow first start:** the image is several GB (ESP-IDF). Each execution pulls it, which takes about a minute, and the job time comes on top.

## Remove

```sh
gh variable delete CI_RUNS_ON          # CI back to GitHub-hosted runners
az group delete -n rg-bbcube-runner --yes
```

Revoke the token on GitHub (Settings → Developer settings → Fine-grained tokens).
