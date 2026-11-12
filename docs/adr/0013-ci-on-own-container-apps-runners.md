# 13. CI runs on the owner's own runners on Azure Container Apps

Date: 2026-11-12 · Status: proposed

## Context

On 2026-11-10 GitHub-hosted Actions stopped: the account's paid minutes were blocked by billing.
The firmware job alone needs ESP-IDF and minutes per run; the private repository gets no free hosted minutes beyond the plan.
The owner wanted the runners in his own Azure subscription and rejected an always-on VM.

## Decision

1. Self-hosted runners run as an **Azure Container Apps job** with the event-driven GitHub runner scaler: one ephemeral container per job (4 vCPU, 8 GB, up to 4 in parallel), label `bbcube`, in its own resource group.
2. The image is built on ESP-IDF 5.5 with the latest runner at build time and self-update on, stored in a Basic container registry and pulled with a managed identity.
3. Workflows pick the runner from the repository variable `CI_RUNS_ON` and fall back to `ubuntu-latest`, so hosted runners work again by clearing the variable.
4. The fine-grained PAT that registers runners lives only as a Container Apps secret, is exchanged for a one-hour registration token, and is never printed or stored elsewhere.

How to create, check and remove it: [`docs/ci-runner.md`](../ci-runner.md).

## Consequences

- No Docker inside the jobs: firmware builds with `idf.py` from the image; Python steps use their own venv because `python3` is ESP-IDF's.
- Runner versions expire: GitHub stops dispatching to an old runner, and jobs then "succeed" without running. The image must be rebuilt; a monthly rebuild was offered and is not set up.
- The PAT expires; the owner reruns `scripts/runner/setup-runner.sh` with a new one.
- Cost is per use plus the registry.
- Old branches keep running on whatever `CI_RUNS_ON` was when their run started; update them from `main`.

## Evidence

PR #62, #63 (flaky test fixed rather than re-run); `docs/architecture/ci-cd.md`; the debugging of 2026-11-10 in [`docs/history/cloud-and-web.md`](../history/cloud-and-web.md).
