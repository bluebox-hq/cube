# Claude Code on the cube: hook configuration

The cube shows which Claude Code sessions are working, waiting for you, done or failed (ADR 0007, `contracts/sources.md`).
Claude Code reports this through its [hooks](https://code.claude.com/docs/en/hooks): each event runs `cube-hook.sh` (or `cube-hook.ps1` on Windows), which posts a few fields to the cloud.

What leaves your machine: the hook event name, the session id, the project folder name, the tool **name**, the notification type, the session-start or stop-failure kind and the time.
Never tool input (commands, paths, file contents), tool output or the transcript.
Only with `CUBE_HOOK_CONTEXT=1` ([ADR 0023](../adr/0023-session-titles-and-context-for-voice.md)) also the session's title, the prompt you submit (first 500 characters) and Claude's last answer of a turn (first 1 000 characters).
The script never blocks Claude Code: it posts in the background with a 3 s limit and always exits 0. Without a token it does nothing.

## What you need

| Setting | Value | Where it comes from |
| --- | --- | --- |
| `CUBE_HOOK_URL` | `https://bbcube-<code>.azurewebsites.net/api/agents/claude-code/events` | `<code>` is the cloud code printed by `scripts/deploy.sh` |
| `CUBE_HOOK_TOKEN` | `cubecc_…` | the pairing page (`https://bbcube-<code>.azurewebsites.net/api/pair`) → **Connect Claude Code**. Shown once; only its SHA-256 is stored. **Replace the token** there issues a new one and invalidates the old; **Revoke** deletes it and forgets the sessions. |

The token is a secret. Never commit it, never put it in a hook command line or in this repository; keep it in an environment variable or in `hook.env` (below).
The script reads the environment first, then `${XDG_CONFIG_HOME:-~/.config}/bluebox-cube/hook.env` (`%USERPROFILE%\.config\bluebox-cube\hook.env` on Windows), with `KEY=value` lines.

### Titles on the cube and context for the voice (optional)

Set `CUBE_HOOK_CONTEXT=1` in the environment or in `hook.env`. Then:

- the cube shows each session by its title instead of the project folder. Claude Code passes a title to hooks only when you named the session (`--name`, `/rename`); until then the first line of your first prompt is used;
- when you pick the cube up and ask about a session, the voice knows your last request and Claude's last answer (shortened, secrets replaced by "(redacted)", kept up to 24 h in your own storage account, deleted on **Revoke**). The cube itself never receives them.

Without the setting nothing of this is sent.

The script needs `curl` and `jq` or `python3` (macOS and Linux have them; on Windows use `cube-hook.ps1`).

## On a laptop: every project

To see every Claude Code session on the laptop, whatever the repository:

```sh
mkdir -p ~/.claude/hooks ~/.config/bluebox-cube
cp docs/hooks/cube-hook.sh ~/.claude/hooks/
( umask 077; printf 'CUBE_HOOK_URL=%s\nCUBE_HOOK_TOKEN=%s\n' \
    "https://bbcube-<code>.azurewebsites.net/api/agents/claude-code/events" "<token>" \
    > ~/.config/bluebox-cube/hook.env )
```

Then merge the `hooks` object of [`settings.example.json`](settings.example.json) into `~/.claude/settings.json` (Windows: [`settings.windows.example.json`](settings.windows.example.json) and `cube-hook.ps1`).
Run `/hooks` in Claude Code to check they are loaded.

## In this repository: also Claude Code in the cloud

Claude Code sessions in the cloud (claude.ai, the Claude app) start in a fresh container each time, so a hook set up in `~` is gone with the session.
The repository does not turn hooks on for you: a hook runs a script from the checkout, and a pull request can change that script.
To run the hooks in your own checkout, copy [`settings.project.example.json`](settings.project.example.json) to `.claude/settings.local.json`. Claude Code does not commit that file.
It runs `$CLAUDE_PROJECT_DIR/docs/hooks/cube-hook.sh` on every event and `.claude/hooks/check-branch-name.sh` before each Bash command. Without `CUBE_HOOK_URL` and `CUBE_HOOK_TOKEN` the cube hook does nothing.
Read both scripts before you turn them on, and again after you check out a branch that changes them.

For a cloud session to light up the cube, set two things in your account, outside the repository:

1. **Network access.** The cloud environment's proxy only lets allowed hosts through. Add `bbcube-<code>.azurewebsites.net` to the allowed domains (claude.ai → Settings → Capabilities, or the network settings of the cloud environment). Without it every post is refused and nothing shows; Claude Code is not affected.
2. **The two variables.** Set `CUBE_HOOK_URL` and `CUBE_HOOK_TOKEN` as environment variables of the cloud environment. Do not put the token in a repository file.

A laptop with both the user-level hooks and the project hooks posts each event twice while working here. That is harmless (the second post sets the same state), but you can drop one of them.

## Checking it works

- Start a Claude Code session: within a minute the cube's Coding agents context shows it as working; when Claude asks for permission it shows as waiting for you.
- Post a test event by hand (the token goes on stdin, not on the command line):

  ```sh
  . ~/.config/bluebox-cube/hook.env
  printf 'header = "Authorization: Bearer %s"\n' "$CUBE_HOOK_TOKEN" |
    curl -sS -K - -w '\n%{http_code}\n' -X POST "$CUBE_HOOK_URL" -H 'Content-Type: application/json' \
      --data-binary '{"event":"SessionStart","session":"test-session","project":"bluebox-cube","kind":"startup"}'
  ```

  | Answer | Meaning |
  | --- | --- |
  | `202` | accepted; the session shows on the cube |
  | `401` | no token, or a revoked or replaced one: connect again on the pairing page |
  | `400` | a field outside the contract, or not a string |
  | `curl: (56) … 403` / connection refused in a cloud session | the domain is not allowed (step 1 above) |

- Sessions disappear from the cube 24 h after their last event; **Revoke** on the pairing page removes them at once.
