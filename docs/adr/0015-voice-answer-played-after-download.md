# 15. Voice answers play after the whole answer has arrived

Date: 2026-11-12 · Status: proposed

## Context

ADR [0008](0008-talking-to-the-cube.md) point 1 says the cube "plays the answer as it arrives".
In use on 2026-11-11 the answer came out in bursts and too quietly: streaming playback with a 250 ms buffer could not ride out a weak Wi-Fi link (about −74 dBm) with power save on.
Answers are short (at most 400 output tokens, about 30 s of 16 kHz audio, under 1 MB), and PSRAM has room.

## Decision

Supersedes the playback clause of ADR 0008 point 1; the rest of ADR 0008 and ADR [0009](0009-conversation-on-pickup.md) stand.

1. The cube downloads the whole answer into PSRAM, then plays it.
2. Wi-Fi power save is off for the length of a voice session.
3. The answer is normalised up to +12 dB and the codec runs at 100 %.

## Consequences

- The first word comes later by the download time of the answer; on a good link that is a fraction of a second.
- Playback no longer depends on the link once it starts.
- More PSRAM per answer (ADR [0012](0012-internal-ram-budget-psram-first.md)).
- A louder speaker is a hardware question, not covered here.

## Evidence

PR #69; firmware log lines `voice: answer gain x…`, `answer: N of N ms played`.
