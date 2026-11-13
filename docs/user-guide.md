# User guide

For someone who runs a cube and its cloud, not someone who changes the code.
Setting the cloud up for the first time is in [deploy.md](deploy.md); this guide covers what you do afterwards.

| Chapter | Status |
| --- | --- |
| [Pairing a cube](#pairing-a-cube) | written |
| Configuring the cube and its sources | to be written; until then [deploy.md](deploy.md) |
| [Updating the cloud to a new release](#updating-the-cloud-to-a-new-release-with-the-azure-cli) | written |

Placeholders: `<cloud-code>` is the three-character cloud code that `scripts/deploy.sh` printed, `<functions-host>` is `bbcube-<cloud-code>.azurewebsites.net`, `<code>` is a pairing code shown on the cube, `<device-id>` is the cube's id (`cube-` and twelve hex digits), `<cube-ip>` is the cube's address in your network.

## Pairing a cube

Pairing ties a new cube to your cloud and to your GitHub and Bluebox accounts.
The cube registers itself with the cloud (ADR 0014); you approve it on your phone.
The cube never sees a token: everything you type on the pairing page goes to the Key Vault of your cloud.

### Before you start

- The cloud is deployed and you know its cloud code (`CLOUD CODE: …` at the end of `scripts/deploy.sh`, [deploy.md, quick path](deploy.md#0-quick-path-scriptsdeploysh)).
- A phone with a camera and mobile data or another network, and the Wi-Fi network name and password the cube will use.
- A Microsoft (Entra ID) account in the tenant the cloud was deployed for.
- If you are not the account that ran `scripts/deploy.sh`, or it was run without install parameters: a Bluebox access token, your GitHub login and the GitHub App installation id ([deploy.md, step 8](deploy.md#8-pairing-walkthrough), "Where the inputs come from").

### 1. Power the cube on

A cube with no saved Wi-Fi shows **STEP 1/3 - WI-FI**: a QR code, "Scan with your phone" and "joins Bluebox-Cube-XXXX".
`XXXX` is four characters that differ from cube to cube.
The side LEDs breathe white.

**Try demo** under the QR shows sample screens with a DEMO badge.
The demo never talks to the cloud; saving the setup page in step 3 restarts the cube and ends it.

### 2. Join the cube's network

Scan the QR code with the phone's camera and join `Bluebox-Cube-XXXX`.
It is an open network that only reaches the cube.
The setup page **Bluebox Cube** ("Step 1 of 2 · pick your Wi-Fi") opens by itself; if it does not, open `http://192.168.4.1/` in the phone's browser.

### 3. Fill in the setup page

| Field | What to enter |
| --- | --- |
| **Wi-Fi network** | the network the cube scanned; **↻** scans again; **Other network…** shows **Network name** for a hidden network |
| **Wi-Fi password** | its password |
| **Your name (optional)** | the cube greets you with it at every start; up to 16 characters, Polish letters work |
| **Advanced → Cloud code** | optional: the cloud code, so the cube does not ask for it in step 4 |

Leave the other fields under **Advanced** (**DPS ID scope**, **Device id**, **Enrollment key**, **Pairing start URL**) empty: they are for a manual DPS identity ([deploy.md, step 7](deploy.md#7-dps-enrollment-for-the-first-cube)), which a normal cube does not need.
The card above **Advanced** says what the cube will do next: ask for the cloud code, or "Registers itself with <functions-host>".

Tap **Save and restart**.

### 4. Type the cloud code on the cube

The cube restarts, joins your Wi-Fi and checks the time.
If it does not know its cloud yet (no code under **Advanced**, none built into the firmware), it shows **YOUR CLOUD CODE** with a keyboard and the side LEDs breathe white.
Type the three characters and tap **OK**.
The keyboard has no I, L, O, 0 or 1, because cloud codes never use them.

### 5. Wait for the pairing code

The cube makes its own id and key and asks the cloud for a pairing code.
It shows **STEP 2/3 - PAIRING**: a QR code, the code as `XXX-XXX`, "sign in at <functions-host>" and "code valid m:ss".
The side LEDs breathe blue.
A code is valid for 10 minutes; when it runs out, the cube shows the next one by itself.

### 6. Open the pairing page and sign in

Scan the QR code on the cube with your phone (now on its normal network, not the cube's).
It opens `https://<functions-host>/api/pair?code=<code>`.
Sign in with your Microsoft account from the cloud's tenant.

The page is **Pair your cube** ("Step 2 of 3").
**Code on the cube** is already filled in; if you typed the address by hand, type the code from the screen.

### 7. Fill in the pairing page and pair

If you ran `scripts/deploy.sh` with install parameters, the page says "This cloud was installed with the Bluebox token and GitHub @<login>. Only the code is needed." and the other fields move under **Override the cloud defaults (optional)**.
Open it only to use a different token, installation or workspace for this cube.

Otherwise fill in:

| Field | What to enter |
| --- | --- |
| **Bluebox access token** | your Bluebox access token; it is stored for this cube only |
| **Your GitHub login** | used for "For you" and in the merge comment |
| **GitHub App installation id** | the number at the end of `github.com/settings/installations/<id>`, not the App ID |
| **Bluebox workspace (optional)** → **Workspace id**, **Workspace name** | only if the token reaches more than one workspace; empty uses the token's default |

Tap **Pair**.

The page has no Dynatrace field.
Dynatrace comes from the install parameters of `scripts/deploy.sh`, and only for cubes paired by the account that ran it.
Anyone else can add Dynatrace for one cube only through the claim API from a laptop ([deploy.md, step 8](deploy.md#8-pairing-walkthrough), `dynatraceUrl` and `dynatraceCredential`).

### What you should see

- The page: "Paired <device-id>. Look at the cube."
- The cube, within a few seconds: the start-up checklist again ("Connected to Azure", "Catching up on your signals", "Got your signals"), then "All caught up. Let's build." and the live screens.
- The screens fill in from the first refresh; the cloud polls every minute after that.

Below the pairing form, the same page has **Connect Claude Code** for the coding agents context; see [Configuring the cube and its sources](#configuring-the-cube-and-its-sources).
The cube's web panel links back to this page: **Status → Connection → Pairing page → Open the cloud pairing page**.

### If something is off

| Symptom | What to do |
| --- | --- |
| The cube shows **STEP 1/3 - WI-FI** again with amber LEDs, and the setup page says "Couldn't join "<network>". Check the network and password." | it could not join within 45 s; join `Bluebox-Cube-XXXX` again and fix the network or the password |
| **YOUR CLOUD CODE** comes back with "<name> did not answer - check the code" and amber LEDs | the cloud did not answer three times; check the code (`~/bbcube.env` in Cloud Shell keeps it) and type it again |
| The checklist says "Azure answered with an error - trying again in 15 s" | the cloud is reachable but fails; check the Function App (the "If something is off" table of [Updating the cloud](#updating-the-cloud-to-a-new-release-with-the-azure-cli)) |
| The checklist says "Azure isn't answering yet - trying again in 15 s" | the cube cannot reach the cloud; check that the Wi-Fi reaches the internet |
| "That code is not known or has expired. Use the code the cube shows now; it changes every ten minutes." | type the code the cube shows now |
| "gitHubInstallationId and gitHubLogin are required (…)" or "blueboxToken is required (…)" | the cloud has no defaults for your account; fill in the fields of step 7 |
| "GitHub does not know installation <id> of this app. …" | use the number from `github.com/settings/installations`, not the App ID |
| "The GitHub App has no repositories on that installation. …" | give the App at least one repository there, then pair again |
| "The GitHub App id is not set in the cloud yet (GitHub__AppId). …" or "The cloud could not sign in to GitHub as the app. …" | the cloud's GitHub App settings are incomplete; run `scripts/deploy.sh` again ([deploy.md, quick path](deploy.md#0-quick-path-scriptsdeploysh)) |
| "The cloud is not allowed to use its Key Vault, storage or IoT Hub. …" | right after a deployment the roles need up to ten minutes; wait and pair again |
| "Your sign-in has expired. Reload this page, sign in and pair again." | reload the page, sign in and pair with the code the cube shows then |
| "Paired …" with "The first data refresh failed; the cloud tries again every minute." | the cube is paired; wait a minute |
| The sign-in loops, or ends with an `AADSTS` error | [deploy.md, Troubleshooting](deploy.md#10-troubleshooting) |

### Pairing again, and a cube that changes hands

A paired cube does not show a pairing code again.
To pair it again (for example to give it its own Bluebox token, another GitHub installation or another owner), reset it:

1. Hold the **BOOT** button of the board for 5 s while the cube runs. The cube erases what it saved (Wi-Fi, its key and cloud address, the panel password, and the Screen, Carousel and sleep, Voice and Lights settings of the web panel) and restarts.
2. Go through steps 1–7 again.

The cube keeps its device id and makes a new key.
Until you approve the new key on the pairing page, the cloud keeps the old one; someone who only knows the device id cannot take the cube over.
If a different account pairs the cube, the cloud drops the Bluebox and Dynatrace credentials the previous owner stored for that cube.

To replace only the Bluebox token, a reset is not needed:

- The cloud-wide token of the install owner: run `scripts/deploy.sh` again and answer `n` to "Keep it?" ([deploy.md, Install parameters](deploy.md#install-parameters)).
- A token stored for one cube at pairing: overwrite the Key Vault secret `bluebox-token-<device-id>` ([deploy.md, Troubleshooting](deploy.md#10-troubleshooting)).

The next poll, within a minute, uses the new token.

### What pairing does not cover

- **Removing a cube from the cloud.** The cloud has no unpair action; a reset only clears the cube. The cube's identity in IoT Hub and its record in the cloud stay.
- **The manual DPS path** (a pairing start URL and an enrollment key typed under **Advanced**): [deploy.md, steps 7 and 8](deploy.md#7-dps-enrollment-for-the-first-cube).
- **Setting the cloud up**: [deploy.md](deploy.md).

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
