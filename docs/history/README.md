# History

How the Bluebox Cube came to be, from the first sketch (2026-10-29) to the move into Claude Code (2026-11-11).
Most of this work happened in a claude.ai chat with Claude and its subagents; this folder keeps what was learned, so nobody has to read the chat.
Decisions are in [`docs/adr`](../adr); this folder is about the path, including the wrong turns.

| Page | What |
| --- | --- |
| [firmware.md](firmware.md) | firmware features by PR and the discovery log: rotation, sound, memory, fonts, voice |
| [cloud-and-web.md](cloud-and-web.md) | Azure Functions, pairing, twin, deploy, subscription move, CI runners, the web panel |
| [enclosure-and-printing.md](enclosure-and-printing.md) | enclosure versions, CAD, printing problems and fixes |
| [`docs/agents`](../agents/README.md) | the agents that did the work, and their failure patterns |

Each discovery entry reads: symptom → what we tried → root cause → fix (PR) → lesson.

## Timeline by phase

### Phase 0: concept (2026-10-29 → 11-04)

- 2026-10-29: first screen designs; three independent reviews of the first hardware design (XIAO ESP32-S3, 1.28" round screen on top, four lit side windows, pogo-pin dock).
- 2026-10-30: first parts ordered (see [`docs/hardware/bom.md`](../hardware/bom.md)).
- 2026-11-03: switch to one board, the Waveshare ESP32-S3-Touch-AMOLED-1.75 (ADR 0003).

### Phase 1: repository, contracts, cloud skeleton (2026-11-05 → 11-06)

- 2026-11-05: board arrives; repository created (private); ADR 0001–0005; deploy runbook ([`docs/deploy.md`](../deploy.md)); OpenSCAD enclosure with a dock (lost with a worktree).
- 2026-11-06: no dock; rear USB-C panel socket; two printed halves; TS12 switches under flexure pads. Releases v0.2.1 … v0.4.0.

### Phase 2: firmware bring-up, enclosure v2/v3 (2026-11-08)

- PR #10 (front screen, three rings), #11–#13 (web panel, boot sound; the stacked-PR mishap), #14/#17 (rotation), #18 (auto-rotate).
- Cloud: #16 (install-time parameters, Dynatrace Grail; pairing authorisation hole fixed), #20 (Flex plan).
- Enclosure v2 printed (poor); CAD v3/v3.1.
- Releases v0.5.0 … v0.7.0.

### Phase 3: cloud live, screens, OTA, coding agents, v4 (2026-11-09)

- First cloud deploy; fixes #22, #27, #29, #30, #31.
- Firmware: #28 (sound), #32–#34 (freeze, DMA), #35 (flash the app only), #37/#38 (GitHub screens, legibility), #39 (contexts by colour, carousel, sleep).
- OTA through the cloud: #40, #42, ADR 0006. Coding agents: #41, #43, ADR 0007.
- Waiting screen #44/#46/#48; web panel redesign #49; twin `ValueKind` bug #47; red LEDs for a critical finding #50.
- Enclosure v4 → v4.1; separate claude.ai threads for electronics and enclosure tried and abandoned (they could not talk to each other).
- Releases v0.7.1 … v0.13.1.

### Phase 4: voice, cloud move, runners, v4.2 (2026-11-10)

- Voice: #51 (cloud, ADR 0008), #53 (firmware); conversation on pickup #59 (ADR 0009).
- Memory: #55 (voice starved MQTT), #64, #65.
- Cloud recreated in another of the owner's subscriptions (ADR 0016).
- GitHub Actions minutes blocked → own runners on Azure Container Apps, #62 (ADR 0013).
- Enclosure v4.2: icon inlays, final exports, first prints; sleep clock #60; top LED fields #61 (ADR 0010); hook for cloud Claude Code sessions #57.
- Releases v0.14.0 … v0.19.1.

### Phase 5: polish and documentation (2026-11-11)

- Wiring kept as built (three rings, switches insulated); Lights tab #66; clock font #67; hostname #68; smooth voice #69; architecture diagrams #70; friendly boot #71; design system in the repo #72; pairing link #73.
- Releases v0.20.0, v0.21.0, v0.21.1.
- Voice with full context and a ticker approved, not built.
- Work moves from the claude.ai chat into Claude Code ([`docs/migration-to-claude-code.md`](../migration-to-claude-code.md)).

## Ten things we learned

1. Internal RAM, not CPU or PSRAM, is what runs out on this board (ADR 0012).
2. App image at 0x20000 keeps settings; merged image at 0x0 erases them.
3. A host render is not the device (compressed fonts).
4. The IoT Hub SDK and `System.Text.Json` do not mix.
5. STL has no colour; one body per colour.
6. LED colours need tuning on the real LEDs, with gamma.
7. Runner images expire; GitHub stops dispatching to old runners.
8. Print graphics need ≥ 0.8 mm features for a 0.4 mm nozzle.
9. CAD: no suppressing upstream, no variable fonts, no open dialogs.
10. Never stack PRs; check a PR's state before pushing to it.
