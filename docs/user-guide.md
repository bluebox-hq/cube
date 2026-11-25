# User guide

For someone who runs a cube and its cloud, not someone who changes the code.
Setting the cloud up for the first time is in [deploy.md](deploy.md); this guide covers what you do afterwards.

1. [Pairing a cube](#pairing-a-cube)
2. [Configuring the cube and its sources](#configuring-the-cube-and-its-sources)
3. [Updating the cloud to a new release](#updating-the-cloud-to-a-new-release-with-the-azure-cli)

Placeholders: `<cloud-code>` is the three-character cloud code that `scripts/deploy.sh` printed, `<functions-host>` is `bbcube-<cloud-code>.azurewebsites.net`, `<code>` is a pairing code shown on the cube, `<device-id>` is the cube's id (`cube-` and twelve hex digits; web panel **Status → Device id**), `<cube-ip>` is the cube's address in your network.

## Pairing a cube

Pairing ties a new cube to your cloud and to your GitHub and Bluebox accounts.
The cube registers itself with the cloud; you approve it on your phone.
The cube never sees your Bluebox, GitHub or Dynatrace token: everything you type on the pairing page goes to the Key Vault of your cloud.

### Before you start

- The cloud is deployed and you know its cloud code (`CLOUD CODE: …` at the end of `scripts/deploy.sh`, [deploy.md, Deploy](deploy.md#12-deploy)).
- A phone with a camera and mobile data or another network, and the Wi-Fi network name and password the cube will use.
- A Microsoft (Entra ID) account in the tenant the cloud was deployed for.
- If you are not the account that ran `scripts/deploy.sh`, or it was run without install parameters: a Bluebox access token, your GitHub login and the GitHub App installation id ([manual-setup.md, step 8](manual-setup.md#8-pairing-walkthrough), "Where the inputs come from").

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

Leave the other fields under **Advanced** (**DPS ID scope**, **Device id**, **Enrollment key**, **Pairing start URL**) empty: they are for a manual DPS identity ([manual-setup.md, step 7](manual-setup.md#7-dps-enrollment-for-the-first-cube-manual-path-only)), which a normal cube does not need.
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
Anyone else can add Dynatrace for one cube only through the claim API from a laptop ([manual-setup.md, step 8](manual-setup.md#8-pairing-walkthrough), `dynatraceUrl` and `dynatraceCredential`).

### What you should see

- The page: "Paired <device-id>. Look at the cube."
- The cube, within a few seconds: the start-up checklist again ("Connected to Azure", "Catching up on your signals", "Got your signals"), then "All caught up. Let's build." and the live screens.
- The screens fill in from the first refresh; the cloud polls every minute after that.

| Reaching Azure | All caught up |
| --- | --- |
| ![Start-up checklist while the cube reaches the control plane in Azure](design/system/firmware/boot-2-azure.png) | ![Start-up checklist done: "All caught up. Let's build."](design/system/firmware/boot-5-final.png) |

The pictures are rendered from the firmware; your cube greets you by your name and shows your Wi-Fi.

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
| "The GitHub App id is not set in the cloud yet (GitHub__AppId). …" or "The cloud could not sign in to GitHub as the app. …" | the cloud's GitHub App settings are incomplete; run `scripts/deploy.sh` again ([deploy.md, Deploy](deploy.md#12-deploy)) |
| "The cloud is not allowed to use its Key Vault, storage or IoT Hub. …" | right after a deployment the roles need up to ten minutes; wait and pair again |
| "Your sign-in has expired. Reload this page, sign in and pair again." | reload the page, sign in and pair with the code the cube shows then |
| "Paired …" with "The first data refresh failed; the cloud tries again every minute." | the cube is paired; wait a minute |
| The sign-in loops, or ends with an `AADSTS` error | [deploy.md, Troubleshooting](deploy.md#43-troubleshooting) |

### Pairing again, and a cube that changes hands

A paired cube does not show a pairing code again.
To pair it again (for example to give it its own Bluebox token, another GitHub installation or another owner), reset it:

1. Hold the **BOOT** button for 5 s while the cube runs: a paper clip through its slot in the bottom of the enclosure ([assembly guide, Close the cube](hardware/assembly.md#8-close-the-cube)). The cube erases what it saved (Wi-Fi, its key and cloud address, the panel password, and the Screen, Carousel and sleep, Voice and Lights settings of the web panel) and restarts.
2. Go through steps 1–7 again.

The cube keeps its device id and makes a new key.
Until you approve the new key on the pairing page, the cloud keeps the old one; someone who only knows the device id cannot take the cube over.
If a different account pairs the cube, the cloud drops the Bluebox and Dynatrace credentials the previous owner stored for that cube.

To replace only the Bluebox token, a reset is not needed:

- The cloud-wide token of the install owner: run `scripts/deploy.sh` again and answer `n` to "Keep it?" ([deploy.md, Install parameters](deploy.md#41-install-parameters)).
- A token stored for one cube at pairing: overwrite the Key Vault secret `bluebox-token-<device-id>`. Only an account with the **Key Vault Secrets Officer** role on the vault can, which `scripts/deploy.sh` gives the account that ran it ([manual-setup.md, Key Vault secrets](manual-setup.md#5-key-vault-secrets)).

The next poll, within a minute, uses the new token.

### What pairing does not cover

- **Removing a cube from the cloud.** The cloud has no unpair action; a reset only clears the cube. The cube's identity in IoT Hub and its record in the cloud stay.
- **The manual DPS path** (a pairing start URL and an enrollment key typed under **Advanced**): [manual-setup.md, steps 7 and 8](manual-setup.md#7-dps-enrollment-for-the-first-cube-manual-path-only).
- **Setting the cloud up**: [deploy.md](deploy.md).

## Configuring the cube and its sources

The cube's own settings live in its web panel, served by the cube in your network.
What the cube shows comes from the sources connected in the cloud: Bluebox, GitHub, Dynatrace (optional) and coding agents.
How each screen looks is in the [design system](design/system/README.md); this chapter covers what you can set.

### 1. Find the panel's address

At every start, once the cube has joined Wi-Fi, it shows "Admin panel" and its address for 15 s.
Open `http://<cube-ip>/` in a browser on a computer or phone in the same network.
The panel is plain `http` and is served only inside your network: the password travels unencrypted, so open the panel only on a Wi-Fi you trust.

### 2. Set the panel password (first time only)

The panel opens on **First start** ("Set a panel password").

1. Tap **Show a code on the cube**. The cube shows "Web panel code" with six digits for 5 minutes.
2. Type them into **Code from the screen**.
3. Type a password into **New password (8 characters or more)** (up to 64) and tap **Set password**.

The cube shows "password set" and the panel opens on **Status**.
A code can be tried once; after a wrong guess ask for a new one.

### 3. Sign in

Later visits open on **Cube panel** ("Sign in to this cube"): **Password**, then **Sign in**.
A sign-in lasts 12 hours; **Sign out** ends it.
After five wrong passwords the panel refuses for a minute ("too many attempts - wait a minute").

![The web panel's sign-in page](design/system/screens/PanelSignIn.png)

### What you should see

At the top: the screen the cube shows now, **Device**, **Firmware** and **Up**, and a chip per source, **Bluebox**, **GitHub** and **Coding agents**, each `ok`, `error`, `not connected` or `no data yet`.
Below, four tabs: **Status**, **Logs**, **Lights** and **Settings**.

| On a computer | On a phone |
| --- | --- |
| ![The web panel's Status tab](design/system/screens/PanelStatus.png) | ![The web panel on a phone](design/system/screens/PanelPhone.png) |

The pictures can differ in details from your panel; the labels in this guide follow the firmware.

### Status

Read-only.

- **Connection**: **Wi-Fi** (with signal strength), **IP address**, **IoT Hub**, **Cloud**, and **Pairing page** with the link **Open the cloud pairing page** (pairing and **Connect Claude Code**).
- **Device**: **Firmware** (and **Last update**), **Device id**, **Screen**, **Orientation**, **Rotation now**, **Uptime**, **Free memory**.

### Logs

The cube's log, live, newest at the bottom, with `I` info, `W` warning and `E` error lines.
**Pause** / **Resume** stops the view, **Copy** copies it, **Clear view** empties the view (not the cube's log).
Copy the log when you report a problem.

![The web panel's live log](design/system/screens/PanelLogs.png)

### Lights

| Card | Control | What it does |
| --- | --- | --- |
| **Try a colour** | **Colour**, **Level**, **Show on** (**All LEDs**, **Side rings**, **Left ring**, **Right ring**, **All top fields**, **OBSERVE field**, **REPO field**, **CODING field**) | shows the colour on the cube at once; nothing is saved; **Stop preview**, leaving the tab or a minute without a change brings the normal LEDs back |
| **Brightness** | **LED brightness** (5–60 %, default 30 %), **Screen brightness** (10–100 %, default 80 %) | the sliders show at once; **Save** keeps them; the sleep screen dims to 25 %, or lower if the screen is set lower |
| **State colours** | one colour per LED state: blue, white, green, amber, red, grey, neutral | **Show** plays the colour with its usual pattern on the LEDs picked under **Show on**; **Save** keeps the colours on the cube; **Reset to defaults** goes back to the defaults |

What each LED state means, and the default palette, is in the design system's [LED language](design/system/README.md#led-language).
The cloud decides which state the LEDs show; the panel only changes how a state looks.

### Settings

The cards **Screen**, **Carousel and sleep**, **Voice** and **Network** are one form: change what you need, then tap **Save** at the bottom of **Network**.
The panel says "Saved.", "Nothing changed." or, after a Wi-Fi or cloud change, "Saved. The cube restarts; reload this page in a minute."

![The web panel's Settings tab](design/system/screens/PanelSettings.png)

| Card | Setting | Choices | What it does |
| --- | --- | --- | --- |
| **Screen** | **Your name** | up to 16 characters, Polish letters work | the start-up greeting "Hi, <name>!", from the next start; empty: "Hi there!" |
| | **Screen rotation** | 0°, 90° (v2 enclosure), 180°, 270° | set it while the cube stands upright; it also teaches the cube its upright pose |
| | **Auto-rotation** | **Follow gravity**, **Follow gravity, mirrored**, **Fixed** | turns the picture when the cube rests on its left or right side; pick "mirrored" if it turns the wrong way |
| | **Boot sound** | **Off**, **Low**, **Medium**; **Play** tries it | plays after a power-on only |
| **Carousel and sleep** | **Carousel** | **On** (default), **Off** | when the cube lies still and untouched for 10 s, it moves through the screens on its own |
| | **Time per screen** | 6 s, 8 s (default), 12 s | |
| | **Sleep after quiet** | 5 min, 15 min (default), 30 min, **Never** | with nothing new and nobody touching it, the cube dims to the sleep clock |
| | **Wake on new event** | **On** (default), **Off** | news that needs you wakes the cube; picking it up always does |
| **Voice** | **Talk when picked up** | **On** (default), **Off** | on: pick the cube up and talk (below); off: hold the screen to talk |
| **Network** | **Cloud code or URL** | empty keeps the current one | used only until the cube is registered with your cloud |
| | **Wi-Fi network**, **Wi-Fi password**, **Open network (no password)** | an empty password keeps the saved one | the cube restarts and joins the new network; if it cannot join within 45 s it opens its setup network again (see [Pairing, step 2](#2-join-the-cubes-network)) |

The other cards act at once, without **Save**:

- **Firmware**: the running version and slot. **Check for update** asks your cloud for a newer release on the channel; **Install <version>** downloads it, checks it, restarts into it and goes back to the previous version if the new one does not connect within a few minutes. **Automatic updates** (**On - at night, when nobody uses the cube**, default, or **Off**) and **Channel** (**Pre-releases (every release so far)**, default, or **Stable releases only**) are saved when you change them. Details: [firmware/README.md, Updates](../firmware/README.md#updates).
- **Panel password**: **Current password**, **New password**, **Change password**; other browsers are signed out.
- **Restart**: **Restart now** restarts the cube; settings and pairing stay.

The panel has no setting for the language, the voice or the context order.

### Sources

| Source | Where it shows on the cube | How it is connected | How to change or remove it |
| --- | --- | --- | --- |
| Bluebox | Bluebox context: Findings, Investigations (a tap opens the report) | the Bluebox access token: the cloud-wide one from `scripts/deploy.sh`, or one stored for the cube at pairing | [Pairing again](#pairing-again-and-a-cube-that-changes-hands); revoking the token in Bluebox makes the cloud report Bluebox as not connected |
| Dynatrace (optional) | Bluebox context: Environment (top services); Findings also use its problems | the Dynatrace URL and platform token of `scripts/deploy.sh` ([Install parameters](deploy.md#41-install-parameters)), for the install owner's cubes; for one cube, the claim API ([Pairing, step 7](#7-fill-in-the-pairing-page-and-pair)) | run `scripts/deploy.sh` again; without Dynatrace, Environment is hidden and Bluebox opens on Findings |
| GitHub | Repo context: Pull requests, For you; merging (below) | the GitHub App installation chosen at pairing; the repositories it covers are the ones the cube shows | add or remove repositories in the App's installation on GitHub (`github.com/settings/installations` → Configure) |
| Claude Code | Coding agents context: each session working, waiting for you, done or failed | **Connect Claude Code** on the pairing page and a hook on your laptop (below) | **Replace the token** or **Revoke** on the pairing page |
| GitHub Copilot coding agent | Coding agents context | automatic, from the same GitHub App: Copilot pull requests and issues assigned to Copilot | the cloud setting `GitHub__CopilotDetection=false` turns it off ([contracts/sources.md](../contracts/sources.md#github-copilot-coding-agent)) |

A source that is not connected hides its screens; one that fails keeps them, with "-" and the reason ([design system, Content rules](design/system/README.md#content-rules)).
The panel chips show the same.
What each source reads, and how often, is in [contracts/sources.md](../contracts/sources.md).

### Connecting Claude Code

1. Open the pairing page (**Status → Pairing page → Open the cloud pairing page**, or `https://<functions-host>/api/pair`) and sign in.
2. Under **Connect Claude Code**, tap **Connect Claude Code**.
3. Copy **Hook token (shown once)** and **Events URL**. The token is a secret: keep it out of repositories and command lines.
4. Put them in `~/.config/bluebox-cube/hook.env` as `CUBE_HOOK_TOKEN` and `CUBE_HOOK_URL`, or set the two environment variables.
5. Install the hook as [docs/hooks/README.md](hooks/README.md) describes: for every project on a laptop, or for Claude Code sessions in the cloud (an allowed domain and the two variables in the cloud environment).

What you should see: the pairing page says "Connected, …"; a new Claude Code session appears in the Coding agents context within a minute, and a session that starts waiting for your permission or an answer wakes the cube and jumps to it, marked amber.
Only the state, the project folder name, tool names and times leave your laptop.
The context is shown only while there are sessions.

### Using the cube, as far as the settings go

- **Contexts.** Swipe up and down between Bluebox (navy), Repo (black with a grey ring) and Coding agents (dark orange ring); swipe left and right between the screens of a context ([design system, Contexts](design/system/README.md#contexts-colour-tells-where-you-are)).
- **Merging**. Tap a pull request for its merge screen. On a ready pull request it says "Hold 1.5 s to merge": hold the screen until it merges. Lifting cancels. Putting the cube on its side pauses auto-merge ("Auto-merge paused", the REPO field amber) until you stand it up.
- **Talking**. With **Talk when picked up** on, pick the cube up: it chimes and shows "Listening" with "Put down to stop"; speak, it answers and listens again until you put it down. Or hold the screen for 0.4 s anywhere except the merge screen, speak and let go. The microphone is on only while "Listening" shows.
- **Sleep.** After **Sleep after quiet** the cube shows the sleep clock; touching or picking it up wakes it.

![How you move between contexts and screens](design/system/screens/Swipe.png)

| Bluebox: Environment | Repo: pull requests | Coding agents | Sleep clock |
| --- | --- | --- | --- |
| ![Environment screen](design/system/screens/Environment.png) | ![Pull requests screen](design/system/screens/GitHub.png) | ![Coding agents screen](design/system/screens/ClaudeDeep.png) | ![Sleep clock](design/system/firmware/sleep-clock.png) |

### If something is off

| Symptom | What to do |
| --- | --- |
| You missed the "Admin panel" address | look for `bluebox-cube` in your router's list of devices, or restart the cube and watch the screen once it has joined Wi-Fi. To restart: unplug and plug USB in again; on battery, hold **PWR** until the screen goes off, then press it |
| "ask for a new code" or "wrong code - ask for a new one" on **First start** | tap **Show a code on the cube** again and type the new code |
| "screen busy - the cube's display is stuck" | restart the cube: **Settings → Restart** in the web panel, or **PWR** as above |
| You forgot the panel password | only a reset clears it, and a reset also clears the pairing ([Pairing again](#pairing-again-and-a-cube-that-changes-hands)) |
| **Firmware** says "This is the newest version on the channel." | nothing to install; **Stable releases only** offers nothing while every release is a pre-release |
| **Firmware** shows "failed" with a message, or **Last update** shows a rollback | copy the **Logs**; a rolled-back version is not installed automatically again |
| The **Coding agents** chip stays `no data yet` | test the hook as in [docs/hooks/README.md, Checking it works](hooks/README.md#checking-it-works) (`202`, `401`, `400`) |
| The cube says "Voice not set up" | the cloud was deployed without voice ([deploy.md, Voice](deploy.md#41-install-parameters)) |
| "Cloud unreachable", "Cloud busy" or "Didn't catch that" | tap to close it and try again |
| A source chip shows `error` | the cloud keeps trying and shows the last good data; if it stays, [deploy.md, Troubleshooting](deploy.md#43-troubleshooting) |

### What configuring does not cover

- **Cloud settings** (which GitHub App and tokens the cloud uses): [deploy.md, Install parameters](deploy.md#41-install-parameters); app settings and Key Vault secrets: [manual-setup.md](manual-setup.md#5-key-vault-secrets).
- **Building or flashing firmware by USB**: [firmware/README.md](../firmware/README.md).
- **Every screen and state in detail**: the [design system](design/system/README.md).

## Updating the cloud to a new release with the Azure CLI

Every [GitHub release](https://github.com/bluebox-hq/cube/releases) carries `bbcube-functions-vX.Y.Z.zip`: the Functions built from the same commit as that release's firmware.
Uploading it replaces the code of your Function App.
You need the Azure CLI only, no .NET SDK and no `func`.

Use the release whose firmware your cubes run (web panel **Status → Firmware**), or a newer one.
The `.bin` files in the same release are cube firmware and are not part of this procedure.

### 1. Sign in and find your Function App

```sh
az login
az functionapp list --query "[?starts_with(name, 'bbcube-')].{name:name, rg:resourceGroup}" -o table
```

Note the name and the resource group of the cube's app, `bbcube-<cloud-code>` (also `FUNC` and `RG` in `~/bbcube.env`).
If you have several subscriptions, pick the right one first with `az account set -s <subscription>`.

### 2. Download the package

From the release page, download `bbcube-functions-vX.Y.Z.zip` and `SHA256SUMS`.
Or, with the GitHub CLI:

```sh
v=vX.Y.Z
gh release download "$v" -R bluebox-hq/cube -p "bbcube-functions-$v.zip" -p SHA256SUMS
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
This catches a damaged download. It does not prove who made the release: both files come from the same release page.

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
| Functions are listed but the cube gets no data | the cloud's warnings and errors in Dynatrace: `fetch logs \| filter service.name == "bluebox-cube-functions" and in(loglevel, {"WARN", "ERROR"})`; without the ingest token, the Function App's log stream in the portal; then the table in [deploy.md, Troubleshooting](deploy.md#43-troubleshooting) |
| The cube itself misbehaves | its warnings and errors in Dynatrace, up to 5 minutes late: `fetch logs \| filter device.id == "<device-id>"`; a failed voice question names a trace id that finds the cloud's side of it |
| Commands pasted into Cloud Shell do nothing | paste them one line at a time, without the Markdown code fence |

### What this does not update

- **Infrastructure and settings.** A release that changes Bicep or app settings says so in its notes; run `scripts/deploy.sh` again for those ([deploy.md](deploy.md#12-deploy)).
- **Cube firmware.** The cloud offers the release's firmware to the cube; the zip does not flash anything.

### Going back

Upload the zip of the previous release the same way. After a release that changed infrastructure or settings, the previous code may not work with them; its notes say so.
