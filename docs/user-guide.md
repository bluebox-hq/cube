# User guide

For someone who runs a cube and its cloud, not someone who changes the code.
Setting the cloud up for the first time is in [deploy.md](deploy.md); this guide covers what you do afterwards.

| Chapter | Status |
| --- | --- |
| Pairing a cube | to be written; until then [deploy.md, step 8](deploy.md#8-pairing-walkthrough) |
| Configuring the cube and its sources | to be written; until then [deploy.md](deploy.md) |
| [Updating the cloud to a new release](#updating-the-cloud-to-a-new-release-with-the-azure-cli) | written |

## Updating the cloud to a new release with the Azure CLI

Every [GitHub release](https://github.com/pawel-siwek/bluebox-cube/releases) carries `bbcube-functions-vX.Y.Z.zip`: the Functions built from the same commit as that release's firmware.
Uploading it replaces the code of your Function App.
You need the Azure CLI only, no .NET SDK and no `func`.

Use the release whose firmware your cubes run, or a newer one.
The `.bin` files in the same release are cube firmware and are not part of this procedure.

### 1. Sign in and find your Function App

```sh
az login
az functionapp list --query "[].{name:name, rg:resourceGroup, sku:sku}" -o table
```

Note the name and the resource group of the cube's app (the one `scripts/deploy.sh` created, `FlexConsumption`).
If you have several subscriptions, pick the right one first with `az account set -s <subscription>`.

### 2. Download the package

From the release page, download `bbcube-functions-vX.Y.Z.zip` and `SHA256SUMS`.
Or, with the GitHub CLI:

```sh
v=vX.Y.Z
gh release download "$v" -R pawel-siwek/bluebox-cube -p "bbcube-functions-$v.zip" -p SHA256SUMS
```

Safari on macOS unpacks a downloaded zip by default and leaves a folder.
The upload needs the archive itself: download it again with *Settings → General → Open "safe" files after downloading* switched off, or use `gh`.

### 3. Check the checksum

In the directory with both files:

```sh
grep "bbcube-functions-$v.zip" SHA256SUMS | shasum -a 256 -c -   # macOS
grep "bbcube-functions-$v.zip" SHA256SUMS | sha256sum -c -       # Linux, Cloud Shell
```

It must print `OK`.
The release page also shows the same SHA-256 next to each asset.

### 4. Upload

```sh
az functionapp deployment source config-zip -g <rg> -n <functions-name> --src "bbcube-functions-$v.zip"
```

`--src` takes any path, for example `~/Downloads/bbcube-functions-vX.Y.Z.zip`.

### 5. Verify

```sh
az functionapp function list -g <rg> -n <functions-name> --query "[].name" -o tsv
```

The list must contain at least `DeviceEvents`, `GitHubWebhook`, `PairingClaim`, `PairingStart` and `PollTimer`.
The cube shows fresh state within a minute, after the next poll.

### If something is off

| Symptom | What to do |
| --- | --- |
| The function list is empty, or every route answers 404 | `az functionapp restart -g <rg> -n <functions-name>`, wait a minute and list again; if still empty, upload again |
| The upload printed a warning (for example about a host key) | judge by the function list in step 5, not by the warning |
| Functions are listed but the cube gets no data | Application Insights of the app: `traces \| where severityLevel >= 3`; then the table in [deploy.md, Troubleshooting](deploy.md#10-troubleshooting) |
| Commands pasted into Cloud Shell do nothing | paste them one line at a time, without the Markdown code fence |

### What this does not update

- **Infrastructure and settings.** A release that changes Bicep or app settings says so in its notes; run `scripts/deploy.sh` again for those ([deploy.md](deploy.md#0-quick-path-scriptsdeploysh)).
- **Cube firmware.** The cloud offers the release's firmware to the cube (ADR 0006); the zip does not flash anything.

### Going back

Upload the zip of the previous release the same way.
