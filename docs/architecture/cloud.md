# Cloud: inside the Functions app

[`src/Cube.Functions`](../../src/Cube.Functions) is one .NET 10 isolated Functions app.
It reads the sources, projects the state with the pure library [`src/Cube.Core`](../../src/Cube.Core), writes the device twin, answers the cube's own HTTP calls and handles device-to-cloud events.
Back to the [index](README.md).

## Components: from sources to the twin

Three triggers start a refresh: the minute timer, a GitHub webhook, and a Claude Code hook event that changes whether a session waits for the owner.
`Refresh` reads every source for one cube, keeps the last good read of each in memory (`LastGoodCache`), projects, and hands the state to `TwinWriter`, which patches the twin only when the serialised state changed.

```mermaid
flowchart TB
    subgraph triggers["Triggers"]
        timer["PollTimer<br/>every minute"]
        webhook["GitHubWebhook<br/>POST api/webhooks/github"]
        hook["ClaudeCodeHook<br/>POST api/agents/claude-code/events"]
        events["DeviceEvents<br/>IoT Hub events, batched"]
        claim["PairingClaim<br/>first refresh"]
    end

    subgraph refresh["Refresh (one cube)"]
        poll["Poll per source<br/>failure keeps last good read"]
        cache["LastGoodCache<br/>in memory, per instance"]
    end

    subgraph sources["Sources via SourceFactory"]
        bbs["BlueboxMcpSource<br/>McpHttpClient"]
        ghs["GitHubAppSource<br/>GitHubAppAuth, Octokit"]
        dts["DynatraceGrailSource<br/>GrailQueryClient"]
        ags["AgentStore<br/>table agents"]
        cop["Copilot work<br/>GitHubAppSource.ListCopilotWorkAsync"]
    end

    subgraph core["Cube.Core (pure)"]
        proj["CubeProjection.Project"]
        agp["AgentsProjection"]
        fp["FieldsProjection<br/>OBSERVE, REPO, CODING"]
    end

    tw["TwinWriter<br/>hash of twin-v2: + JSON<br/>vs DeviceRecord.LastTwinHash"]
    store["DeviceStore<br/>table cube"]
    kv["Key Vault"]
    hub["IoT Hub<br/>desired.cube"]

    timer --> poll
    webhook --> poll
    claim --> poll
    events -- "orientation change" --> poll
    hook -- "urgency changed:<br/>ReprojectAgentsAsync" --> cache
    poll -- "read" --> sources
    sources -.-> kv
    poll -- "remember, fall back" --> cache
    cache -- "Inputs" --> proj
    proj --> agp & fp
    proj --> tw
    tw -- "GetTwin + UpdateTwin with ETag" --> hub
    tw --> store
```

Notes:

- The Bluebox read is `list_investigations` over 30 days plus `list_services`; GitHub is open pull requests, issues for the owner and a 30-day history; Dynatrace only when the cube or the install owner has a credential ([`Refresh.cs`](../../src/Cube.Functions/Functions/Refresh.cs)).
- Copilot work is re-read at once on a webhook, on its own interval on the timer (`GitHub__CopilotPollInterval`, 5 min by default per [`contracts/sources.md`](../../contracts/sources.md)), and never on a hook event.
- The twin hash prefix `twin-v2:` changes whenever the way the patch is written changes, so every twin is rewritten once after such a deployment. `agents` is sent as `null` when absent and the leftover `ValueKind` is always nulled, because twin patches merge ([`TwinWriter.cs`](../../src/Cube.Functions/Infrastructure/TwinWriter.cs)).
- `LastGoodCache` is in memory: a fresh instance shows a source as failed until it answers once.

## Components: what the cube calls

```mermaid
flowchart LR
    cube["Cube"]

    subgraph http["HTTP routes under /api/devices (no Easy Auth)"]
        hello["DeviceHello<br/>POST devices/hello"]
        voice["Voice<br/>POST devices/{id}/voice"]
        fwc["FirmwareCheck<br/>GET devices/{id}/firmware"]
        fwi["FirmwareImage<br/>GET devices/{id}/firmware/{v}/image"]
    end

    auth["DeviceKeyAuth<br/>X-Cube-Key, SHA-256 vs KeyHash"]

    subgraph vp["Voice pipeline"]
        lim["VoiceLimiter<br/>one at a time, 60 per hour"]
        tsr["TwinStateReader<br/>desired.cube"]
        ctx["VoiceContext + VoicePrompt"]
        mem["ConversationMemory<br/>6 turns, 3 min, 64 per instance"]
        avc["AzureVoiceClient<br/>STT, chat, TTS over REST"]
    end

    subgraph fw["Firmware proxy"]
        cat["FirmwareCatalog<br/>channel, newest newer release"]
        rel["GitHubReleaseClient<br/>installation token, list cached"]
    end

    devev["DeviceEvents<br/>lift, put_down, orientation,<br/>get_report, issue_hold_token, hold_merge"]
    hub["IoT Hub"]
    ai["Azure AI Services"]
    gh["GitHub releases"]
    kv["Key Vault<br/>pending key"]

    cube --> hello & voice & fwc & fwi
    hello --> kv
    voice --> auth
    fwc --> auth
    fwi --> auth
    voice --> lim --> tsr
    tsr --> hub
    voice --> ctx & mem & avc
    avc --> ai
    fwc --> cat --> rel --> gh
    fwi --> rel
    cube -- "MQTT D2C" --> hub -- "Event Hub endpoint" --> devev
    devev -- "C2D replies: report, hold_token, merge_result" --> hub
```

Merging from the cube is not in a sequence below; it follows ADR [0004](../adr/0004-merge-requires-a-physical-hold.md): `issue_hold_token` → `hold_token` (30 s), a 1.5 s hold, `hold_merge` with the displayed head SHA → `merge_result`, all as D2C events and C2D messages ([`DeviceEvents.cs`](../../src/Cube.Functions/Functions/DeviceEvents.cs)).

## Sequences

### (a) GitHub webhook to the cube

```mermaid
sequenceDiagram
    autonumber
    participant GH as GitHub
    participant W as GitHubWebhook
    participant KV as Key Vault
    participant DS as DeviceStore
    participant R as Refresh
    participant S as Sources
    participant P as CubeProjection
    participant T as TwinWriter
    participant H as IoT Hub
    participant C as Cube

    GH->>W: POST /api/webhooks/github, X-Hub-Signature-256
    W->>KV: github-webhook-secret
    W->>W: HMAC-SHA256, constant-time compare
    alt bad signature
        W-->>GH: 401
    else event not in issues, pull_request, review, check_suite, workflow_run, push
        W-->>GH: 200 ignored
    else
        W->>DS: ListByInstallationAsync(installation.id)
        loop every cube on that installation
            W->>R: RunAsync(device, gitHubEvent = true)
            R->>S: Bluebox, GitHub, Dynatrace, Claude Code, Copilot now
            S-->>R: snapshots or failures (last good kept)
            R->>P: Project(inputs)
            P-->>R: CubeState
            R->>T: WriteStateAsync
            alt hash equals LastTwinHash
                T-->>R: no write
            else changed
                T->>H: GetTwin, UpdateTwin desired.cube (ETag)
                T->>DS: store new hash
                H-)C: MQTT $iothub/twin/PATCH/properties/desired
                C->>C: on_desired, cube_state_parse_obj, EV_STATE
                C->>C: ui_set_state, LEDs and fields
            end
        end
        W-->>GH: 200 refreshed n
    end
```

One failing cube is logged and does not stop the others.
The minute timer runs the same `Refresh` for every paired cube, which is how Bluebox data arrives.

### (b) First boot and pairing

This is the self-registration path: the cube knows Wi-Fi and the three-character cloud code, makes its own identity and waits for the owner.
DPS is not involved; IoT Hub gets the identity from the Functions at approval.

```mermaid
sequenceDiagram
    autonumber
    actor O as Owner
    participant C as Cube
    participant F as DeviceHello
    participant KV as Key Vault
    participant DS as DeviceStore
    participant Ph as Phone
    participant EA as Easy Auth
    participant PC as PairingClaim
    participant GH as GitHub
    participant H as IoT Hub

    Note over C: no Wi-Fi saved: access point and setup page,<br/>Wi-Fi saved: join, SNTP
    O->>C: types the cloud code on the screen keyboard
    C->>C: cube-MAC id and random 32-byte key in NVS
    C->>F: POST /api/devices/hello {deviceId, key}
    F->>DS: get device row
    F->>KV: pending-key-ID = key
    F->>DS: PendingKeyHash, pairing code XXX-XXX, expiry
    F-->>C: pending, code, expiresAt, pair URL
    C->>C: pairing screen: code and QR
    loop every 5 s until approved
        C->>F: POST /api/devices/hello
        F-->>C: pending (same code until it expires)
    end
    O->>Ph: scans the QR
    Ph->>EA: GET /api/pair
    EA-->>Ph: Entra ID sign-in, then the page
    Ph->>PC: POST /api/pair/claim {code, optional tokens}
    PC->>PC: tenant check, install owner gets the install defaults
    PC->>DS: FindByPairingCodeAsync
    PC->>GH: installation repositories (GitHub App)
    PC->>KV: read pending key
    PC->>H: AddDevice with that symmetric key (or update)
    PC->>DS: HubRegistered, KeyHash, owner, installation
    PC->>KV: delete pending key, store per-cube tokens if given
    PC->>H: clear desired.pairing
    PC->>PC: first Refresh, writes desired.cube
    PC-->>Ph: paired
    C->>F: POST /api/devices/hello
    F-->>C: approved, hub host name
    C->>C: save assigned hub
    C->>H: MQTT over TLS, SAS signed with the device key
    C->>H: twin GET
    H-->>C: desired.cube
    C->>C: greeting, then the live screens
```

Details from the code:

- A cloud that does not answer three times in a row is taken to be a wrong code: the cube forgets it and asks again ([`firmware/main/main.c`](../../firmware/main/main.c), `net_task`).
- A known cube with a new key (reset) waits for approval again; its old identity keeps working until then, so a caller who only knows the device id cannot take a cube over ([`DeviceHello.cs`](../../src/Cube.Functions/Pairing/DeviceHello.cs)).
- When a cube changes owner, the previous owner's per-cube secrets are deleted unless replaced ([`PairingFunctions.cs`](../../src/Cube.Functions/Pairing/PairingFunctions.cs)).
- Manual path, still supported: an identity typed on the setup page goes through `dps_register` ([`net/dps.c`](../../firmware/main/net/dps.c)) for the assigned hub; with an empty twin the cube calls `POST /api/pair/start/{id}` (function key) and shows the code the cloud puts in `desired.pairing`. Such a cube has no stored key hash and cannot use the device-key routes ([`contracts/firmware.md`](../../contracts/firmware.md)).

### (c) A voice question

Push-to-talk (hold 0.4 s, ADR [0008](../adr/0008-talking-to-the-cube.md)) and conversation on pickup (ADR [0009](../adr/0009-conversation-on-pickup.md)) send the same request; a conversation adds `X-Cube-Conversation`.

```mermaid
sequenceDiagram
    autonumber
    participant C as Cube voice task
    participant V as Voice function
    participant A as DeviceKeyAuth + VoiceLimiter
    participant B as BriefingStore
    participant T as TwinStateReader
    participant STT as Speech fast transcription
    participant M as ConversationMemory
    participant LLM as Chat model
    participant TTS as Speech synthesis

    C->>C: record 16 kHz mono 16-bit PCM into PSRAM
    C->>V: POST /api/devices/ID/voice, X-Cube-Key, X-Cube-Conversation, audio/wav
    V->>A: key hash, then one question at a time, 60 per hour
    alt denied or not configured
        V-->>C: 401/403, 429 busy or 503 not_configured
    end
    V->>V: Content-Type, size cap, Wav.Parse
    par briefing and state
        V->>B: briefing row, pairing check (own deadline)
        V->>T: desired.cube (own deadline)
    and transcription
        V->>STT: WAV, candidate languages pl-PL, en-US
        STT-->>V: text + language
    end
    alt nothing recognised
        V-->>C: 422 no_speech
    end
    V->>V: briefing (ADR 0011) if fresh and for this pairing,<br/>else VoiceContext.Build(state, now, time zone)
    V->>M: History(device, conversation)
    V->>LLM: system prompt, context, earlier turns, question
    LLM-->>V: one to three spoken sentences, up to six about an outage
    V->>M: Remember(turn), memory only
    V->>TTS: answer, neural voice for the language
    TTS-->>V: raw 16 kHz PCM
    V-->>C: 200 audio/wav, X-Cube-Language, Server-Timing
    C->>C: play from a 250 ms prebuffer, Speaking screen
    Note over C: conversation: listen again after the answer,<br/>until put down, 6 s of silence, a tap or an error
```

Each refresh, after the twin, stores a briefing for the cube: the state's facts plus the Bluebox reports of up to 3 open investigations, at most 8 000 characters ([`VoiceBriefing.cs`](../../src/Cube.Core/Voice/VoiceBriefing.cs), [`BriefingStore.cs`](../../src/Cube.Functions/Infrastructure/BriefingStore.cs), ADR [0011](../adr/0011-voice-briefing.md)); reports are cached per instance and read again when their investigation changes or after 15 minutes.
Every upstream step has its own 10 s deadline (`Voice__StepTimeout`) and a failure answers `502 upstream`.
Audio, transcripts and answers are never stored or logged; with a conversation id the last 6 turns live in one instance's memory for 3 minutes ([`VoiceFunction.cs`](../../src/Cube.Functions/Voice/VoiceFunction.cs), [`ConversationMemory.cs`](../../src/Cube.Functions/Voice/ConversationMemory.cs), [`contracts/voice.md`](../../contracts/voice.md)).
The Functions authenticate to Speech and the model with the managed identity ([`AzureVoiceClient.cs`](../../src/Cube.Functions/Voice/AzureVoiceClient.cs)).

### (d) Firmware update through the Function proxy

The cube never holds a GitHub token (ADR [0006](../adr/0006-firmware-updates-through-the-cloud.md)); the Functions read the releases as the GitHub App and stream the app image.

```mermaid
sequenceDiagram
    autonumber
    actor O as Owner
    participant C as Cube ota task
    participant FC as FirmwareCheck / FirmwareImage
    participant K as DeviceKeyAuth
    participant RC as GitHubReleaseClient
    participant GH as GitHub releases

    alt on demand
        O->>C: web panel, Check for update / Install
    else nightly
        C->>C: ota_sched: 03:00-05:00, auto-update on, untouched for 10 min
    end
    C->>FC: GET /api/devices/ID/firmware?current=vX&channel=prerelease, X-Cube-Key
    FC->>K: key hash
    FC->>RC: releases (list cached Firmware__CacheFor)
    RC->>GH: list releases, SHA256SUMS (installation token)
    alt nothing newer with an app image
        FC-->>C: 204
    else app image larger than one 6 MB slot, or no SHA-256
        FC-->>C: 502
    else
        FC-->>C: 200 version, size, sha256, notes, image path
        C->>FC: GET /api/devices/ID/firmware/vY/image, X-Cube-Key
        FC->>RC: open asset stream (Range forwarded)
        RC->>GH: download bluebox-cube-vY-app.bin
        GH-->>FC: bytes
        FC-->>C: streamed in 16 KB chunks, never held whole
        C->>C: esp_ota_write into the inactive slot
        C->>C: size and SHA-256 check, record previous slot in NVS
        C->>C: set boot partition, restart
        C->>C: new image must get the twin and keep the UI alive within 3 min,<br/>else roll back to the previous slot
    end
```

Sources: [`FirmwareFunctions.cs`](../../src/Cube.Functions/Firmware/FirmwareFunctions.cs), [`FirmwareCatalog.cs`](../../src/Cube.Functions/Firmware/FirmwareCatalog.cs), [`GitHubReleaseClient.cs`](../../src/Cube.Functions/Firmware/GitHubReleaseClient.cs), [`firmware/main/net/ota.c`](../../firmware/main/net/ota.c), [`contracts/firmware.md`](../../contracts/firmware.md).
The rollback is done by the application, not the bootloader; an image that crashes before `app_main` needs a USB flash.

### (e) Claude Code hook event to the cube

```mermaid
sequenceDiagram
    autonumber
    participant CC as Claude Code
    participant S as cube-hook.sh
    participant HK as ClaudeCodeHook
    participant AS as AgentStore
    participant R as Refresh
    participant T as TwinWriter
    participant H as IoT Hub
    participant C as Cube
    participant PT as PollTimer

    CC->>S: hook event (e.g. PermissionRequest), JSON on stdin
    S->>S: keep event, session, project, tool, notification, kind, at<br/>(with CUBE_HOOK_CONTEXT=1 also title, prompt, answer: ADR 0023)
    S-)HK: POST /api/agents/claude-code/events, Bearer hook token (background, 3 s)
    HK->>AS: FindOwnerAsync(SHA-256 of token)
    alt unknown token
        HK-->>S: 401
    else body over 8 KB or a field outside the list
        HK-->>S: 413 or 400
    else
        HK->>AS: ApplyAsync(owner, hashed session, at), ClaudeCodeEvents.Apply
        Note over AS: optimistic concurrency, an event older than<br/>the last applied one of the session is dropped
        HK->>AS: TouchOwnerAsync
        alt waiting-for-owner or failed changed
            loop each paired cube of the owner
                HK->>R: ReprojectAgentsAsync (cached sources and Copilot)
                R->>T: WriteStateAsync
                T->>H: desired.cube patch if changed
                H-)C: twin patch, Coding agents context, CODING field
            end
        else any other change
            Note over HK,PT: left for the next minute's poll
        end
        HK-->>S: 202
    end
    PT->>R: every minute, full refresh
```

Sources: [`docs/hooks`](../hooks/README.md), [`ClaudeCodeHook.cs`](../../src/Cube.Functions/Functions/ClaudeCodeHook.cs), [`AgentStore.cs`](../../src/Cube.Functions/Infrastructure/AgentStore.cs), [`ClaudeCodeEvents.cs`](../../src/Cube.Core/Projection/ClaudeCodeEvents.cs), ADRs [0007](../adr/0007-coding-agents-on-the-cube.md), [0023](../adr/0023-session-titles-and-context-for-voice.md).
With the owner's opt-in the session row also holds the title (on the twin), and the last prompt and answer (voice briefing only, never the twin).
Only hook-relevant changes write the twin at once because IoT Hub F1 counts every patch.
