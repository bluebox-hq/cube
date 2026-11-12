# 11. A voice briefing with the reports of open investigations

Date: 2026-11-11 · Status: proposed

## Context

ADR 0008 grounds every spoken answer in the cube's twin (`desired.cube`), turned into text by `VoiceContext`.
The twin carries what the screens show: the title, entity, severity and age of an investigation, but not what Bluebox found.
Asked "what is going on?" during an outage, the cube can name the investigation and nothing more; the summary, impact, root cause and recommendation are only on the report screen, read on demand with `get_report`.
Answers are capped at 400 characters and 30 s of audio, too short to explain an outage.

## Decision

Supersedes point 4 (grounding) of ADR 0008 in part, and its answer caps.

1. **Briefing.** Every refresh, after the twin is written, the Functions build a briefing for the cube with `Cube.Core/Voice/VoiceBriefing`: the state's facts as `VoiceContext` writes them, then the Bluebox reports of the open investigations (open, investigating or escalated; newest update first; at most 3): summary, impact, root cause and recommendation, each cut to 350 characters.
   The briefing says when its facts were collected; ages in it are relative to that time.
2. **Limits and content.** At most 8 000 characters (about 2 000 tokens): reports get at most 4 000, the state the rest, cut at a line with a note.
   It holds only what `contracts/voice.md` lists: the state's facts and those four report sections.
   No ids, SHAs, URLs (a link keeps its text, a bare URL becomes "(link)"), markdown or line breaks inside a section; anything that looks like a credential (GitHub, Dynatrace, hook and cloud token prefixes, `token: …`-style assignments, long runs of letters and digits) becomes "(redacted)", in the reports and in the state's titles.
3. **Storage.** One row per cube in table `briefings` of the host storage account, overwritten by every refresh, with the pairing it was built for (owner, GitHub installation, Bluebox workspace).
   A Claude Code hook that reprojects the state (ADR 0007) rebuilds it from cached reports only.
4. **Reports are cached**, per cube and pairing, in the Functions instance's memory: read again only when the investigation's last update changed or 15 minutes passed, with a 10 s deadline. A failed read keeps the last report; without one, the briefing says the report is not available.
5. **Voice uses the briefing**, with the current time in front, when it is at most 10 minutes old (`Voice__BriefingMaxAge`) and was built for the cube's current pairing. Otherwise, or when it cannot be read, the answer comes from the twin as before (ADR 0008).
6. **Longer answers.** An answer about an outage, incident or investigation may have up to 6 short sentences; the model is told the reports are Bluebox's assessment. Spoken answers are cut at 700 characters (about 45 s); answer audio is capped at 60 s in the cloud and on the cube, whose answer buffer (1.92 MB) stays in PSRAM.

## Consequences

- Report text now reaches the answer model and leaves the subscription the same way questions do (ADR 0008, Privacy); the briefing is stored in the owner's own storage account and never logged. Deleting the cube's row or pairing the cube again makes the old text unusable.
- Each question sends up to about 2 000 tokens of context instead of a few hundred: at 20 questions a day, up to about 1.2 M more input tokens a month, next to the 1.5 M ADR 0008 estimates in all.
- Bluebox gets at most 3 more MCP calls per cube per 15 minutes while investigations are open and unchanged, more while they change; none when nothing is open.
- A briefing is up to a minute older than the twin can be; the prompt tells the model when its facts were collected.
- The report cache lives in memory per Functions instance: a restarted or new instance reads the reports once more. Entries of closed investigations stay until the instance restarts (a few KB each).
- Synthesis of a 45 s answer must finish within the 10 s step deadline (`Voice__StepTimeout`); if long answers time out, the deadline is the setting to raise.
- The cube keeps 960 KB more PSRAM for the answer buffer from start-up.
