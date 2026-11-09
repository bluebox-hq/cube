#!/bin/sh
# Bluebox Cube hook for Claude Code (ADR 0007). Tells the cube which sessions are working, waiting for
# you or done. Settings: docs/hooks/settings.example.json. Token: "Connect Claude Code" on the pairing page.
#
# Sends ONLY: the hook event name, the session id, the project folder name, the tool NAME, the
# notification type and the session-start / stop-failure kind. Never the prompt, the tool input
# (commands, file paths, file contents), tool output, the transcript path or assistant messages.
#
# Never blocks Claude Code: the request runs in the background with a 3 s limit and the script always
# exits 0. Without curl, without jq or python3, or without a token, it does nothing.
#
# Configuration, from the environment or from ~/.config/bluebox-cube/hook.env (KEY=value lines):
#   CUBE_HOOK_URL    https://<your function app>/api/agents/claude-code/events
#   CUBE_HOOK_TOKEN  the token shown once by "Connect Claude Code"
# Optional first argument: the notification type, for settings that use one matcher per type.

conf="${XDG_CONFIG_HOME:-$HOME/.config}/bluebox-cube/hook.env"
if [ -z "${CUBE_HOOK_TOKEN:-}" ] && [ -r "$conf" ]; then
    CUBE_HOOK_URL="${CUBE_HOOK_URL:-$(sed -n 's/^CUBE_HOOK_URL=//p' "$conf" | head -n 1)}"
    CUBE_HOOK_TOKEN="$(sed -n 's/^CUBE_HOOK_TOKEN=//p' "$conf" | head -n 1)"
fi
if [ -z "${CUBE_HOOK_URL:-}" ] || [ -z "${CUBE_HOOK_TOKEN:-}" ] || ! command -v curl >/dev/null 2>&1; then
    cat >/dev/null
    exit 0
fi

project="${CLAUDE_PROJECT_DIR:-}"
notification="${1:-}"

# Read Claude Code's payload and keep the allowed fields only; string values only. The payload itself
# never leaves this process.
if command -v jq >/dev/null 2>&1; then
    body="$(jq -c --arg project "$project" --arg notification "$notification" '{
        event: .hook_event_name,
        session: .session_id,
        project: ((if $project != "" then $project else (.cwd // "") end) | tostring | sub("/+$"; "") | split("/") | last),
        tool: .tool_name,
        notification: (if $notification != "" then $notification else .notification_type end),
        kind: (if .hook_event_name == "SessionStart" then .source
            elif .hook_event_name == "StopFailure" then (.error_type // .error)
            else null end),
        at: (now * 1000 | floor | tostring)
    } | with_entries(select((.value | type) == "string" and .value != ""))' 2>/dev/null)"
elif command -v python3 >/dev/null 2>&1; then
    body="$(CUBE_P="$project" CUBE_N="$notification" python3 -I -c '
import json, os, sys, time
d = json.load(sys.stdin)
e = d.get("hook_event_name")
p = os.environ.get("CUBE_P") or d.get("cwd") or ""
out = {
    "event": e,
    "session": d.get("session_id"),
    "project": os.path.basename(str(p).rstrip("/")),
    "tool": d.get("tool_name"),
    "notification": os.environ.get("CUBE_N") or d.get("notification_type"),
    "kind": d.get("source") if e == "SessionStart" else (d.get("error_type") or d.get("error")) if e == "StopFailure" else None,
    "at": str(int(time.time() * 1000)),
}
print(json.dumps({k: v for k, v in out.items() if isinstance(v, str) and v}))
' 2>/dev/null)"
else
    cat >/dev/null
    exit 0
fi
[ -n "$body" ] || exit 0

# In the background: Claude Code continues at once, and a slow or unreachable cloud costs nothing.
# Requests may overtake each other; `at` (when the hook fired) lets the cloud drop a stale one.
# The token goes to curl on stdin (-K -), not on the command line where other processes could see it.
(printf 'header = "Authorization: Bearer %s"\n' "$CUBE_HOOK_TOKEN" |
    curl -sS -o /dev/null --max-time 3 -K - -X POST "$CUBE_HOOK_URL" \
        -H 'Content-Type: application/json' --data-binary "$body" >/dev/null 2>&1 &) >/dev/null 2>&1
exit 0
