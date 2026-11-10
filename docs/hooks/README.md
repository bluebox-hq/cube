# Claude Code on the cube: hook configuration

The cube shows which Claude Code sessions are working, waiting for you, done or failed (ADR 0007, `contracts/sources.md`).
Claude Code reports this through its [hooks](https://code.claude.com/docs/en/hooks): each event runs `cube-hook.sh` (or `cube-hook.ps1` on Windows), which posts a few fields to the cloud.

What leaves your machine: the hook event name, the session id, the project folder name, the tool **name**, the notification type, the session-start or stop-failure kind and the time.
Never the prompt, tool input (commands, paths, file contents), tool output, the transcript or assistant messages.
The script never blocks Claude Code: it posts in the background with a 3 s limit and always exits 0. Without a token it does nothing.

## What you need

| Setting | Value | Where it comes from |
| --- | --- | --- |
| `CUBE_HOOK_URL` | `https://bbcube-<code>.azurewebsites.net/api/agents/claude-code/events` | `<code>` is the cloud code printed by `scripts/deploy.sh` |
| `CUBE_HOOK_TOKEN` | `cubecc_…` | the pairing page (`https://bbcube-<code>.azurewebsites.net/api/pair`) → **Connect Claude Code**. Shown once; only its SHA-256 is stored. **Replace the token** there issues a new one and invalidates the old; **Revoke** deletes it and forgets the sessions. |

The token is a secret. Never commit it, never put it in a hook command line or in this repository; keep it in an environment variable or in `hook.env` (below).
The script reads the environment first, then `${XDG_CONFIG_HOME:-~/.config}/bluebox-cube/hook.env` (`%USERPROFILE%\.config\bluebox-cube\hook.env` on Windows), with `KEY=value` lines.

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
This repository therefore carries its own [`.claude/settings.json`](../../.claude/settings.json): the same hooks, running `$CLAUDE_PROJECT_DIR/docs/hooks/cube-hook.sh` from the checkout.
Every session that works in `bluebox-cube`, on a laptop or in the cloud, runs them; without `CUBE_HOOK_URL` and `CUBE_HOOK_TOKEN` they do nothing.

For a cloud session to light up the cube, set two things in your account, outside the repository:

1. **Network access.** The cloud environment's proxy only lets allowed hosts through. Add `bbcube-<code>.azurewebsites.net` to the allowed domains (claude.ai → Settings → Capabilities, or the network settings of the cloud environment). Without it every post is refused and nothing shows; Claude Code is not affected.
2. **The two variables.** Set `CUBE_HOOK_URL` and `CUBE_HOOK_TOKEN` as environment variables of the cloud environment. Do not put the token in a repository file.

Other repositories get the same by copying `.claude/settings.json` and `docs/hooks/cube-hook.sh` into them (the command path follows the copy).

A laptop with both the user-level hooks and this repository's hooks posts each event twice while working here. That is harmless (the second post sets the same state), but you can drop one of them.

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
