# CI/CD

Four workflows in [`.github/workflows`](../../.github/workflows), optionally on self-hosted runners in Azure, and a release path that ends in the cube's OTA update.
Cloud deployment is manual ([`scripts/deploy.sh`](../../scripts/deploy.sh)) and never part of a workflow.
Back to the [index](README.md).

## Workflows

```mermaid
flowchart TB
    pr["pull_request"]
    push["push to main"]
    cron["schedule, Mondays"]
    manual["workflow_dispatch"]
    tag["push tag v*"]

    subgraph ci["CI (ci.yml)"]
        hygiene["hygiene<br/>EditorConfig, gitleaks,<br/>lychee Markdown links,<br/>contract examples vs schema"]
        dotnet["dotnet<br/>format, build -warnaserror, test"]
        sim["simulator<br/>Playwright smoke"]
        fw["firmware<br/>clang-format, idf.py build merge-bin,<br/>artifact firmware"]
        infra["infra<br/>az bicep build"]
    end

    codeql["CodeQL (codeql.yml)<br/>csharp, javascript-typescript, actions<br/>skipped while the repo is private"]

    subgraph rm["Release manager (release-manager.yml)"]
        decide["decide<br/>commits since last tag,<br/>GitHub Models + .github/release-manager.md,<br/>rule-based fallback, hard gates"]
    end

    rel["Release (release.yml)<br/>build, tag, GitHub release,<br/>merged image, app image, SHA256SUMS"]

    pr --> ci
    push --> ci
    pr --> codeql
    push --> codeql
    cron --> codeql
    ci -- "workflow_run completed on main (push)" --> decide
    manual --> decide
    decide -- "release = true, minor or patch" --> rel
    manual --> rel
    tag --> rel
```

| Workflow | Trigger | Jobs and gates |
| --- | --- | --- |
| [`ci.yml`](../../.github/workflows/ci.yml) | every PR, push to `main` | five jobs above; a PR merges only when CI is green and one review approved (AGENTS.md) |
| [`codeql.yml`](../../.github/workflows/codeql.yml) | PR, push, weekly | runs only when the repository is public (Advanced Security) |
| [`release-manager.yml`](../../.github/workflows/release-manager.yml) | after CI on `main`, or by hand | releases only when CI is green and the bump is `minor` or `patch`; the model cannot override those gates; without a model answer it applies rules 1-3 and 5 of the policy itself |
| [`release.yml`](../../.github/workflows/release.yml) | called by the release manager, by hand, or a `v*` tag | one build at a time (`release-build` concurrency) |

## Self-hosted runners on Azure Container Apps

Every job uses `runs-on: ${{ fromJSON(vars.CI_RUNS_ON || '"ubuntu-latest"') }}`.
Without the repository variable jobs run on GitHub-hosted runners; with `CI_RUNS_ON = ["self-hosted","bbcube"]` they run in the owner's subscription ([`docs/ci-runner.md`](../ci-runner.md)).

```mermaid
flowchart LR
    subgraph gh["GitHub"]
        queue["Actions job queue<br/>label bbcube"]
        reg["runner registration API"]
    end

    subgraph rg["Runner resource group"]
        acr["Container Registry Basic<br/>image bbcube-runner:TAG"]
        id["user-assigned identity<br/>AcrPull"]
        subgraph env["Container Apps environment, Consumption"]
            job["Container Apps job, event-triggered<br/>KEDA github-runner scaler, every 20 s<br/>at most 4 at once, 4 vCPU / 8 GiB each"]
            ex["execution = one container<br/>start.sh"]
        end
    end

    job -- "polls queue length<br/>secret github-pat" --> queue
    job -- "one per queued job" --> ex
    id -. "pull" .-> acr
    acr --> ex
    ex -- "as root: PAT to 1 h registration token,<br/>then drop the PAT" --> reg
    ex -- "as user runner: config.sh --ephemeral,<br/>run one job, exit" --> queue
```

- **Image** ([`scripts/runner/Dockerfile`](../../scripts/runner/Dockerfile)): ESP-IDF v5.5 as the base, plus the Actions runner, Node 22, Azure CLI with Bicep, gh, pipx, gitleaks and the Chromium libraries for Playwright.
- **No Docker inside Container Apps**, so the workflows branch on `runner.environment == 'self-hosted'`: `idf.py build` instead of the ESP-IDF action, the gitleaks binary instead of its container, Playwright browsers without system packages, and the schema check in its own venv.
- **Token**: a fine-grained PAT limited to the repository (Administration read/write, Actions read, Metadata read), stored only as the job secret; job steps never see it ([`scripts/runner/start.sh`](../../scripts/runner/start.sh)).
- **Setup and update**: [`scripts/runner/setup-runner.sh`](../../scripts/runner/setup-runner.sh) creates the registry, identity, environment and job, builds the image with ACR Tasks (local Docker as fallback) and sets `CI_RUNS_ON`.

## From release to the cube

```mermaid
flowchart TB
    rel["release.yml"] --> ver["set FIRMWARE_VERSION<br/>and firmware/version.txt"]
    ver --> url["CUBE_CLOUD_URL variable<br/>into sdkconfig.defaults, if set"]
    url --> build["idf.py build merge-bin"]
    build --> merged["bluebox-cube-vX.Y.Z.bin<br/>merged, USB at 0x0"]
    build --> app["bluebox-cube-vX.Y.Z-app.bin<br/>app only, at most 6 MB"]
    merged & app --> sums["SHA256SUMS"]
    sums --> ghr["GitHub release<br/>pre-release for v0.* and -suffix"]
    ghr --> proxy["Functions: FirmwareCheck / FirmwareImage<br/>GitHub App installation token"]
    proxy -- "channel prerelease (default) or stable" --> cube["Cube OTA<br/>panel or nightly 03:00-05:00"]
```

- Every version below 1.0 is a pre-release, so the cube's default channel is `prerelease` (ADR [0006](../adr/0006-firmware-updates-through-the-cloud.md)).
- Releases made before ADR 0006 have no app image and are never offered.
- Between releases each CI run uploads a `firmware` artifact (merged and app images, bootloader, partition table) for USB flashing ([`firmware/README.md`](../../firmware/README.md)).
- A CI build reports a `git describe` version; with automatic updates on, the cube replaces it with the newest release at night.

## Sources

- [`.github/workflows`](../../.github/workflows), [`.github/release-manager.md`](../../.github/release-manager.md)
- [`docs/ci-runner.md`](../ci-runner.md), [`scripts/runner`](../../scripts/runner)
- [`contracts/firmware.md`](../../contracts/firmware.md), ADR [0006](../adr/0006-firmware-updates-through-the-cloud.md)
