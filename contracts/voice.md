# Talking to the cube

Per ADR 0008, ADR 0009, ADR 0011 and ADR 0023. One HTTP endpoint on `src/Cube.Functions`, called by the cube only.
The owner holds the screen, speaks, lets go; or picks the cube up and talks, question after question, until he puts it down (ADR 0009). The cube posts each question's recording and plays the answer.
The cube never talks to Azure AI services and never holds a key or token for them.

## Device authentication

As for firmware updates ([firmware.md](firmware.md#device-authentication)): `X-Cube-Key` carries the cube's device key, the cloud compares its SHA-256 with the hash stored when the owner approved the cube.
The route sits under `/api/devices/*`, outside App Service authentication.

## Ask

```
POST /api/devices/{deviceId}/voice
X-Cube-Key: <device key>
Content-Type: audio/wav
Accept: audio/wav            (default; or application/json, see below)
X-Cube-Conversation: 3f9a0c1e77b24d05   (optional, ADR 0009)
Content-Length: 160044

<RIFF/WAVE, PCM, 16 000 Hz, mono, 16-bit little-endian>
```

| Request | |
| --- | --- |
| Format | RIFF/WAVE, `fmt ` tag 1 (PCM), 1 channel, 16 000 Hz, 16 bits. Other chunks are skipped. A `data` size larger than the body is read as "to the end of the body". |
| Length | 0.3 s to 16 s of audio (the cube stops at 15 s), at most 513 068 bytes in all. A body over the cap is refused while it is read, whatever `Content-Length` says. |
| Content type | `audio/wav` (`audio/x-wav`, `audio/wave` accepted). |
| `X-Cube-Conversation` | optional; 8 to 64 letters, digits or dashes, new for each conversation (the cube sends 16 random hex digits per pickup). Questions with the same id from the same cube are one conversation: the answer model also sees up to 6 earlier questions and answers of it. Absent or not matching the pattern: the question stands alone. |

`200` with `Content-Type: audio/wav`: the spoken answer in the same format (16 kHz mono 16-bit PCM, canonical 44-byte header, `Content-Length` set), at most 60 s (1 920 000 bytes of samples).
The cube plays the samples as they arrive.

| Response header | |
| --- | --- |
| `X-Cube-Language` | the language of the answer, `pl-PL` or `en-US` |
| `Server-Timing` | `stt;dur=<ms>, answer;dur=<ms>, tts;dur=<ms>`, for the panel and for tuning |
| `Cache-Control` | `no-store` |
| `X-Cube-Conversation` | the request's id, when it was valid and the turn was remembered |

The answer is one to three short sentences in the language the owner spoke, up to six when the question is about an outage, an incident or an investigation, and at most 700 characters.
It comes from the cube's [briefing](#briefing) and the current time only; without a usable briefing, from the cube's own state (its device twin) and the current time.
When they do not say, the answer says the cube does not know.
Nothing is ever done because of a question: no merges, no investigations, no settings.

## Briefing

Per ADR 0011. Built by every refresh after the twin is written (`Cube.Core/Voice/VoiceBriefing`), stored per cube, used when it is at most `Voice__BriefingMaxAge` old and was built for the cube's current pairing (owner, GitHub installation, Bluebox workspace).
Plain text, at most 8 000 characters, in this order:

1. When the facts were collected; every age in the briefing is relative to that time. The voice endpoint puts the current time in front.
2. The state's facts, exactly what the twin-based context holds (`VoiceContext`): source health, incident, investigations, findings, environment, pull requests, issues and agent sessions, first items only. Cut at a line, with a note, when the briefing would be too long.
3. For the open investigations (open, investigating or escalated; newest update first; at most 3): title, entity, status, severity, ages, and from the Bluebox report the summary, impact, root cause and recommendation, each at most 350 characters, all reports together at most 4 000. An investigation whose report cannot be read says so; a report Bluebox cut short says so.

4. For the Claude Code sessions the cube shows (at most 4; [ADR 0023](../docs/adr/0023-session-titles-and-context-for-voice.md)): title and project, the owner's last prompt and Claude's last answer as the hook sent them (only with `CUBE_HOOK_CONTEXT=1`), at most 2 400 characters in all. The state gets what is left of the 8 000.

Nothing else: no ids, SHAs, URLs (link texts are kept, bare URLs become "(link)"), markdown, tracking issues, other report sections or Bluebox service lists.
Text that looks like a credential (known token prefixes of GitHub, Dynatrace, the hook token and cloud keys; `token: …`, `password=…` and `Bearer …`; runs of 40 or more letters and digits) becomes "(redacted)".
Reports are read again only when their investigation changed or after 15 minutes.

### Text variant

With `Accept: application/json` (and no `audio/*` in it) the cloud skips speech synthesis and answers `200` with JSON ([example](examples/voice/text-reply.json)):

```json
{
  "language": "pl-PL",
  "transcript": "Ile mam otwartych PR-ów?",
  "answer": "Pięć. Jeden jest gotowy do merge'a, jeden czeka na twoje review."
}
```

For trying the endpoint from a laptop (`curl --data-binary @question.wav`); the cube uses the audio variant.

## Errors

Error bodies are `{ "error": "<one sentence>", "code": "<code>" }`. The cube shows a screen per code.

| Status | `code` | When | Cube shows |
| --- | --- | --- | --- |
| `400` | `bad_audio` | not a WAV, or not PCM 16 kHz mono 16-bit; bad `deviceId` (no `code`) | "Didn't catch that" |
| `401`, `403` | — | see Device authentication | "Voice not set up" |
| `413` | `too_large` | body or audio over the caps | "Didn't catch that" |
| `415` | `bad_audio` | `Content-Type` is not `audio/wav` | "Didn't catch that" |
| `422` | `no_speech` | shorter than 0.3 s, or nothing was recognised | "Didn't catch that" |
| `429` | `busy` | a question from this cube is still being answered, or more than 60 in the last hour (per Functions instance) | "Cloud unreachable", "Try again in a minute" |
| `502` | `upstream` | speech recognition, the model or speech synthesis failed or took longer than 10 s; logged without content | "Cloud unreachable" |
| `503` | `not_configured` | this cloud has no voice resource (`voiceEnabled=false`, or the settings below are empty) | "Voice not set up" |

A cube that gets no answer within 35 s, or cannot connect, shows "Cloud unreachable".

## What is kept

Audio exists only in memory for the length of the request.
Without `X-Cube-Conversation`, nothing of the question is kept.
With it, the transcript and the answer are kept in the memory of the Functions instance that answered, for the next question of the same conversation (ADR 0009): at most 6 turns per conversation, forgotten 3 minutes after the last turn, at most 64 conversations per instance. They are never written to storage or logged. A question answered by another instance does not see them.
The last prompt and last answer of a Claude Code session are kept in table `agents` on the session's row (24 h after its last event, deleted on Revoke) and copied into the briefing; they never reach the twin or a log (ADR 0023).
The briefing (above) is one row per cube in table `briefings` of the host storage account, overwritten every minute; it is never logged. Reports are cached in the memory of the Functions instance that read them.
The log has, per question: the device id, the audio length in and out, the recognised language, the character counts of question, context and answer, whether the context came from the briefing or the twin, the number of earlier turns used, and the time of each step.

## Cloud configuration

App settings, written by `infra/main.bicep`:

| Setting | Default | |
| --- | --- | --- |
| `Voice__SpeechEndpoint` | the AI Services endpoint | `https://<name>.cognitiveservices.azure.com/`, fast transcription |
| `Voice__SpeechResourceId` | its resource id | speech synthesis takes the Entra token as `aad#<resource id>#<token>` |
| `Voice__SpeechRegion` | `voiceLocation` | synthesis endpoint `https://<region>.tts.speech.microsoft.com/` (`Voice__TtsEndpoint` overrides) |
| `Voice__OpenAiEndpoint` | `https://<name>.openai.azure.com/` | Azure OpenAI v1 chat completions |
| `Voice__ChatDeployment` | `gpt-5.4-mini` | the model deployment |
| `Voice__ReasoningEffort` | `none` | sent as `reasoning_effort`; empty = not sent |
| `Voice__Languages` | `pl-PL,en-US` | candidates for language identification; the first is the fallback |
| `Voice__Voices` | `pl-PL=pl-PL-AgnieszkaNeural;en-US=en-US-AvaMultilingualNeural` | neural voice per language |
| `Voice__TimeZone` | `Europe/Warsaw` | for clock times in answers |
| `Voice__RequestsPerHour` | `60` | per cube, per Functions instance |
| `Voice__StepTimeout` | `00:00:10` | per step: recognition, answer, synthesis |
| `Voice__BriefingMaxAge` | `00:10:00` | an older briefing is not used; the answer comes from the twin |

The Functions' managed identity has **Cognitive Services Speech User** and **Cognitive Services OpenAI User** on the resource; the resource has local (key) authentication disabled.
