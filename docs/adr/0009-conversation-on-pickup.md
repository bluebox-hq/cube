# 9. Conversation on pickup

Date: 2026-11-10 · Status: accepted

## Context

ADR 0008 made talking to the cube push-to-talk: hold the screen, speak, let go, one question per hold.
In use the owner found holding the screen and waiting awkward. He wants to pick the cube up and talk to it as on a phone: it listens, notices when he has finished, answers, and listens again, until he puts it down.
He does not want it to listen all the time: the microphone may be on only while the cube is in his hand. An answer already on its way should still play after the cube is put down.
A follow-up question ("and the other one?") only makes sense if the answer model sees the previous turn; ADR 0008 keeps nothing between questions.

## Decision

Supersedes point 1 of ADR 0008 in part: push-to-talk stays, and picking the cube up is a second way to talk.

1. **In hand.** A new detector (`firmware/main/hw/handheld.c`), separate from the strict lift and from the nudge that wakes the screen.
   Picked up: the direction of gravity left the one it rested in by more than about 6 degrees for 1 s, or the cube kept moving without a pause for 1.5 s (held upright in front of the face).
   Put down: still for 1.5 s lying on a face (gravity along one of the board's axes), or still for 6 s in any position.
   A tap, a slide or a lift put straight back settles before that and starts nothing. The thresholds are a first guess; the log records each decision for tuning.
2. **On the cube.** Picked up while voice is allowed (live, awake, online, not on the merge screen, ADR 0004) and talking on pickup is on: a two-note chime (always, whatever the boot sound setting, because it says the microphone is on), the Listening screen with "Put down to stop", recording.
   Speech is detected on the cube by energy against a running noise floor: about 100 ms of speech starts a question, 0.7 s of quiet after speech ends it. The recording is cut to the speech with 0.3 s on each side and sent as in ADR 0008.
   After the answer plays the cube listens again. The conversation ends when the cube is put down, when nothing is said for 6 s, on a tap, or on an error.
   Putting the cube down stops the microphone at once. What was said up to then is sent if it contains speech; an answer being fetched or played finishes.
3. **Setting.** "Talk when picked up" in the web panel (`talkOnPickup`, NVS `talkpu`), on by default. Off: hold to talk only.
4. **Context between turns.** The cube sends a random conversation id, new at each pickup, in `X-Cube-Conversation` (`contracts/voice.md`).
   The Functions keep the last 6 questions and answers of that conversation **in memory only** (`ConversationMemory`): never written to storage or logged, forgotten 3 minutes after the last turn, at most 64 conversations per instance.
   The model gets them as earlier messages before the current question; the facts still come only from the current cube state (ADR 0008 point 4). A question that lands on another Functions instance is answered without the earlier turns.
5. **No echo cancellation, no barge-in.** The cube never listens while it speaks; it starts listening 0.2 s after the answer ends. Interrupting an answer by speaking (ADR 0008 consequences: the ES7210's echo reference) is left for later; it needs acoustic echo cancellation (ESP-SR), a new dependency.

### Privacy

Changes ADR 0008's "transcripts and answers are never stored": they are now held in the memory of one Functions instance for at most 3 minutes after the last turn, so that the next question can refer to them. They are still never written to storage, logged, or sent anywhere but the answer model.
The microphone is on only while the cube is in a hand and the Listening screen shows; audio is still never stored.

## Consequences

- A conversation costs what its questions cost (ADR 0008); a question with history sends up to 6 earlier turns to the model, a few hundred tokens more.
- The in-hand detector can be wrong: held perfectly still for 6 s, the cube counts as put down and stops listening; held upright and very steady, a pickup may not be noticed. Holding the screen still works.
- A false pickup costs a chime and at most 6 s of listening, then the cube closes the Listening screen by itself; nothing is sent without speech.
- First sound after the owner stops talking is ADR 0008's 3–4 s plus the 0.7 s of quiet that ends a question.
