# Cloud and web: how we got here

The discovery log of the Azure side, the cube's web panel and CI, oldest first.
Each entry: symptom → what we tried → root cause → fix → lesson.
What exists today is in [`docs/architecture/cloud.md`](../architecture/cloud.md), [`docs/deploy.md`](../deploy.md) and [`docs/ci-runner.md`](../ci-runner.md); back to the [history index](README.md).

Host names, subscription names, cloud codes and identifiers are left out on purpose; a cloud code appears as `<code>`.

## Shape

All logic runs in Azure Functions (C#, .NET isolated, Flex Consumption) and the cube renders the IoT Hub device twin (ADR [0002](../adr/0002-logic-in-azure-cube-is-a-thin-client.md)).
Sources are Bluebox MCP, optional Dynatrace Grail and a GitHub App (ADR [0005](../adr/0005-data-sources-public-apis-only.md)), plus Claude Code hooks and the Copilot coding agent (ADR [0007](../adr/0007-coding-agents-on-the-cube.md)).
`scripts/deploy.sh` creates everything in one resource group of the owner's Azure subscription.

## Cloud discovery log

### Pairing could be claimed by anyone signed in (2026-11-08)

- **Symptom:** Copilot's review of PR #16 found that any Microsoft account passing Easy Auth could pair with install defaults.
- **Fix:** in PR #16: only `Owner__ObjectId` may pair "code only" with the install defaults.
- **Lesson:** automated reviews find real security holes; fix each with a test.

### Flex plan already has a site (2026-11-08)

- **Symptom:** a redeploy failed: Flex Consumption allows one site per plan.
- **Fix:** PR #20: `deploy.sh` frees the plan first. PR #20 was stacked on #16, which caused trouble again.
- **Lesson:** do not stack PRs.

### First deploy: 404 on every route (2026-11-09)

- **Symptom:** the Function App answered 404 on every route; the GitHub App id and the webhook secret were empty.
- **Tried:** listing functions, re-deploying the package, checking Application Insights, in Cloud Shell one line at a time.
- **Root causes and fixes:** the worker crashed on an Application Insights 3.x vs 2.x integration (PR #22); settings with `__` were looked up literally (PR #27); the Functions identity lacked Key Vault Secrets Officer (PR #29); pairing errors were bare HTTP 500 (PR #30).
- **Lesson:** a deploy needs a verification checklist ([`docs/manual-setup.md`](../manual-setup.md), section 9).

### Re-registering after a factory reset failed (2026-11-09)

- **Symptom:** a reset cube could not register again.
- **Root cause:** its old Key Vault secret was soft-deleted and blocked the new one.
- **Fix:** PR #31: `VaultSecrets.SetAsync` recovers a deleted secret on 409 (5 retries, 2 s apart).
- **Lesson:** Key Vault soft delete is on; code for it.

### GitHub screens empty (2026-11-09)

- **Symptom:** the owner saw "something", but no GitHub and no coding agents.
- **Root cause:** the projection threw on empty GitHub data, and one failed GitHub poll froze the whole twin.
- **Fix:** PR #37: `LastGoodCache` per device and source, keyed by owner, installation, workspace and login (review fix); a newer snapshot wins.
- **Lesson:** one source failing must not stop the others.

### Twin written as ValueKind 1 (2026-11-09)

- **Symptom:** the cube showed "Nothing yet" with a working cloud.
- **Root cause:** the IoT Hub SDK serialises with Newtonsoft; a `System.Text.Json` `JsonElement` became `{"ValueKind":1}`.
- **Fix:** PR #47: build a `TwinCollection` from the JSON string; the change hash is SHA-256 of `"twin-v2:"` + JSON so every twin was rewritten once.
- **Lesson:** never hand STJ types to the IoT Hub SDK; version the change hash when the format changes.

### Firmware updates without a token on the cube (2026-11-09)

- **Symptom:** every update needed USB; a GitHub token on the cube was considered.
- **Decision:** the owner chose "a proxy through a Function, and auto-update".
- **Fix:** PR #40 (cloud) and #42 (firmware), ADR [0006](../adr/0006-firmware-updates-through-the-cloud.md).
- **Lesson:** the cube never holds a token; merge the cloud side first.

### Resources in the wrong subscription (2026-11-10)

- **Symptom:** the owner found the first cloud in a subscription he did not mean to use.
- **Tried:** moving resources; Cloud Shell lost `~/bbcube.env` and its `az login` and then hung.
- **Fix:** recreate everything with `deploy.sh` in the right subscription, carry the secrets over (the GitHub App key, tokens) instead of generating new ones, update the GitHub App webhook URL and secret, factory-reset and re-pair the cube, delete the old resource group only after the new one works (ADR [0016](../adr/0016-cloud-is-recreated-not-moved.md)). Deploys now run from a local terminal (zsh), not Cloud Shell; a zsh alias clashed with a helper name, and `deploy.sh` needs bash 4.
- **Lesson:** the cloud is disposable; the secrets are not. Check the hub name in the cube's log before blaming its configuration (Claude insisted the cube still talked to the old cloud; it did not).

### Merge race (2026-11-10)

- **Symptom:** see [firmware.md](firmware.md), "PR merged screen in navy".
- **Root cause:** `DeviceEvents.MergeAsync` merges, comments, then sends `merge_result`; the `pull_request` webhook can refresh the twin first.
- **Fix:** PR #56 on the cube side.

### Hook from cloud Claude Code sessions (2026-11-10/11)

- **Symptom:** the cube saw only laptop sessions.
- **Fix:** PR #57: the repo's `.claude/settings.json` runs `docs/hooks/cube-hook.sh`; without `CUBE_HOOK_URL` and `CUBE_HOOK_TOKEN` it does nothing. Claude.ai chats have no hooks; only Claude Code sessions do.
- **Open:** on 2026-11-11 the Function domain was reachable from a cloud session (401 without a token) but the token in use had been pasted into a chat, rotated, and was rejected; a new one comes from the pairing page.
- **Lesson:** a token pasted into a chat is exposed; replace it.

## CI discovery log

### Actions minutes blocked (2026-11-10)

- **Symptom:** every workflow failed: "recent account payments have failed or your spending limit needs to be increased".
- **Tried:** a VM runner (rejected by the owner: he wanted runners in his Azure, without a VM).
- **Fix:** PR #62: an Azure Container Apps job with the event-driven GitHub runner scaler, one ephemeral container per job, picked by the repo variable `CI_RUNS_ON` (ADR [0013](../adr/0013-ci-on-own-container-apps-runners.md)).
- **Debugging until green (17:50 → 20:08):** a stale local branch ran the old VM script (SKU capacity error); the PAT needed Administration **read and write** (403); the script exited silently (added a `trap`); `tr </dev/urandom | head -c 6` under `pipefail` killed it (`$RANDOM` now); jobs "Succeeded" after a minute without running because the pinned runner 2.329.0 was too old for GitHub to dispatch to (now the latest runner at build time with self-update); `pip install` into the image's root-owned ESP-IDF Python failed (job-local venv now); no Log Analytics on the environment, so only live logs.
- **Lesson:** runner versions expire; Python on the runner belongs to ESP-IDF; never print the PAT.

### Other CI lessons

- A commit pushed by a bot (Copilot) needs "Approve and run workflows" from the owner (PR #41, #54).
- CodeQL is skipped on a private repository.
- Old PR branches run on the old runner type until they are updated from `main`.
- A flaky async hook test was fixed rather than re-run (PR #63).
- A secret pasted into the chat (a runner PAT, a hook token) was treated as exposed and the owner was told to regenerate it.

## Web panel

The cube serves one self-contained page on the LAN (`firmware/main/net/webpanel.c`, `webpanel.html`).

| Step | What | PR |
| --- | --- | --- |
| First panel | password set with a 6-digit code shown on the screen, PBKDF2 record in NVS, `X-Cube: 1` header on every API call, logs with secrets masked | #11, #13 |
| Saves are atomic | Wi-Fi, password and cloud URL saved together; a failed save returns an error and does not restart | review fixes on #11 |
| Screen busy | the panel never waits for the display; 503 "screen busy" after 2 s | #32 |
| Cube look | the owner did not want it to "look like a cheap IP camera": navy, Montserrat, rounded cards, status chips per source; artboards in the design system | #49 |
| Boot notice | a compact "ADMIN PANEL" pill with the IP for 15 s once per boot instead of a big card | #52 |
| Lights tab | try a colour on a target, state colours, LED and screen brightness | #66 |
| Your name | under Settings → Screen, and in the setup portal | #71 |
| Pairing link | Status links to the cloud pairing page | #73 |

### Panel not loading after #64 (2026-11-10)

- **Symptom:** the panel did not answer.
- **Root cause:** httpd needs an 8 KB internal stack and lost it to the IoT Hub client.
- **Fix:** PR #65 (LVGL stacks to PSRAM).
- **Lesson:** if the IP changes, read it on the boot screen or find the host `bluebox-cube` (PR #68) in the router.

## Still open

- `deploy.sh`: a clear error when `az` is not logged in (today it says "cloud code taken"), no new code invented when a cloud exists, macOS compatibility.
- Deleting the old resource group after the move: not confirmed.
- The GitHub App webhook URL and secret on the new cloud: not confirmed.
- Fine-grained PAT for the runners expires; rerun `scripts/runner/setup-runner.sh` with a new one.
- Voice with a full owner-state snapshot and tools, and a CNN-style ticker line: approved 2026-11-11, not built; needs an ADR changing ADR 0008 point 4 and a contract change.
- Monthly runner-image rebuild: offered, not done.
- Dynatrace log-scan cost decision and the GitHub App `contents: write` / `actions: read` check on the first real merge (handoff of 2026-11-09): unclear whether settled.
