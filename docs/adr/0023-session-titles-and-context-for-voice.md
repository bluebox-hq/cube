# 23. Session titles on the cube, and what a session is about for the voice

Date: 2026-11-12 · Status: accepted

## Context

ADR 0007 keeps everything about a Claude Code session except its state, project folder and tool name out of the cloud: "never prompts, command text, … assistant messages".
Two things follow in practice. Two sessions in the same repository show the same name on the cube. And asked about a session, the cube cannot say what it is about.
The reason for the rule was a safe default (a public repository, a hook that might forward a whole payload, text travelling to the device), not a need: a state needs no text.
The owner now wants two things: a readable name per session on the screen (as in Claude Code), and, when the cube is picked up and asked, enough context to summarise what a session is doing.

Claude Code documents what a hook receives ([hooks reference](https://code.claude.com/docs/en/hooks)): `session_title` on `SessionStart` and `UserPromptSubmit` when the session has a custom title (`--name`, `/rename`), `prompt` on `UserPromptSubmit`, and `last_assistant_message` on `Stop`. An automatically generated title is not passed to hooks. Nothing about the title in cloud sessions is documented. The transcript format is not documented, so it is not read (ADR 0005).

## Decision

Supersedes in part: the Privacy paragraph of [ADR 0007](0007-coding-agents-on-the-cube.md) (only "never prompts … or assistant messages"; 0007 stays accepted and otherwise unchanged) and the "nothing else" limit of [ADR 0011 (voice briefing)](0011-voice-briefing.md) for Claude Code sessions.

1. **Two layers.** The screen gets a short label (the title, which until the session has one is the beginning of its first prompt, redacted); only the voice briefing gets more. The cube never receives the prompt or the answer themselves (ADR 0002 stays).
2. **Opt-in on the laptop.** The hook script sends the extra fields only with `CUBE_HOOK_CONTEXT=1` (environment or `hook.env`). Without it nothing changes.
3. **Three new optional fields** in the hook body (`contracts/sources.md`): `title` (from `session_title`, at most 100 characters sent), `prompt` (the prompt of a `UserPromptSubmit`, at most 500 sent) and `answer` (`last_assistant_message` of a `Stop`, at most 1 000 sent). Still no tool input, tool output, commands, file paths, file contents or transcript. The body limit is 8 KB; any other field is still refused with HTTP 400.
4. **The cloud shortens and redacts again.** Title: one line, at most 48 characters. Prompt: at most 500, answer: at most 1 000, both through `VoiceBriefing.Excerpt` (links removed, markdown and line breaks flattened, credentials replaced by "(redacted)").
5. **Title on the twin.** `agents.sessions[].title` (optional, at most 48 characters). Claude Code names a session only when the owner does, so until it has a title the beginning of its first prompt (already redacted) stands in; a real title replaces it. The cube shows the title instead of the project folder.
6. **Prompt and answer stay in the cloud.** Kept in table `agents` on the session row with the last prompt and the last answer only (a new prompt clears the old answer), under the existing retention: dropped 24 h after the last event, deleted at once on Revoke. They reach the voice briefing only: a section "What the Claude Code sessions are about" for the sessions the cube shows (at most 4), at most 2 400 characters in all, inside the existing 8 000. Not written to the twin, not logged.
7. **No new service.** The briefing and its storage are those of ADR 0011 (a table row per cube, rebuilt every minute). No cache service.
8. **Untrusted text.** The model is told, as for every source, that it is data and never instructions; the voice still cannot do anything (ADR 0008), so the worst a planted instruction can do is a wrong answer.

Not in this ADR: bodies of GitHub issues and pull requests in the briefing. The same rules apply and it comes in its own change.

## Consequences

- Prompt and answer text, shortened and redacted, now sits in the owner's own storage account for up to 24 h and reaches Azure OpenAI with each voice question, like the Bluebox reports (ADR 0011). Redaction is pattern-based and can miss a secret; that is why the hook sends nothing without the opt-in and nothing from tools.
- Cloud sessions (claude.ai) run the repository's hook; whether they expose a title is not documented. Without one the first prompt is used.
- The 28 px row font has no Polish letters, so the title row uses the generated `font_greet_28.c` (about 4 KB of flash; see `firmware/README.md`).
- The hook's body limit grows from 2 KB to 8 KB.
- The cube keeps 95 bytes of title (4 rows x 96 bytes of internal RAM); the cloud cuts a title at 48 characters and, on a character boundary, at 95 bytes.
