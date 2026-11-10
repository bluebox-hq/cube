# Talking to the cube

Per ADR 0008. One HTTP endpoint on `src/Cube.Functions`, called by the cube only.
The owner holds the screen, speaks, lets go; the cube posts the recording and plays the answer.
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
Content-Length: 160044

<RIFF/WAVE, PCM, 16 000 Hz, mono, 16-bit little-endian>
```

| Request | |
| --- | --- |
| Format | RIFF/WAVE, `fmt ` tag 1 (PCM), 1 channel, 16 000 Hz, 16 bits. Other chunks are skipped. A `data` size larger than the body is read as "to the end of the body". |
| Length | 0.3 s to 16 s of audio (the cube stops at 15 s), at most 513 068 bytes in all. A body over the cap is refused while it is read, whatever `Content-Length` says. |
| Content type | `audio/wav` (`audio/x-wav`, `audio/wave` accepted). |

`200` with `Content-Type: audio/wav`: the spoken answer in the same format (16 kHz mono 16-bit PCM, canonical 44-byte header, `Content-Length` set), at most 30 s.
The cube plays the samples as they arrive.

| Response header | |
| --- | --- |
| `X-Cube-Language` | the language of the answer, `pl-PL` or `en-US` |
| `Server-Timing` | `stt;dur=<ms>, answer;dur=<ms>, tts;dur=<ms>`, for the panel and for tuning |
| `Cache-Control` | `no-store` |

The answer is one to three short sentences in the language the owner spoke, from the cube's own state (its device twin) and the current time only.
When the state does not say, the answer says the cube does not know.
Nothing is ever done because of a question: no merges, no investigations, no settings.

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

Nothing of the conversation.
Audio exists only in memory for the length of the request; transcripts and answers are not stored or logged.
The log has, per question: the device id, the audio length in and out, the recognised language, the character counts of question, context and answer, and the time of each step.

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

The Functions' managed identity has **Cognitive Services Speech User** and **Cognitive Services OpenAI User** on the resource; the resource has local (key) authentication disabled.
