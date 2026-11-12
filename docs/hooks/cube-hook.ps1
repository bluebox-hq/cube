# Bluebox Cube hook for Claude Code on Windows (ADR 0007). Same contract as cube-hook.sh.
#
# Sends ONLY: the hook event name, the session id, the project folder name, the tool NAME, the
# notification type and the session-start / stop-failure kind. Never the tool input (commands, file
# paths, file contents), tool output or the transcript path.
# With CUBE_HOOK_CONTEXT=1 (ADR 0023) it also sends the session's title, the prompt of a UserPromptSubmit
# and the last assistant message of a Stop, cut short here and shortened and redacted again by the cloud.
#
# Never blocks Claude Code for long: one request with a 2 s limit, errors are swallowed, exit code 0.
#
# Configuration, from the environment or from %USERPROFILE%\.config\bluebox-cube\hook.env (KEY=value lines):
#   CUBE_HOOK_URL    https://<your function app>/api/agents/claude-code/events
#   CUBE_HOOK_TOKEN  the token shown once by "Connect Claude Code"
#   CUBE_HOOK_CONTEXT  1 = also send title, prompt and last answer (default: off)
# Optional first argument: the notification type, for settings that use one matcher per type.
param([string]$Notification = '')

try {
    $url = $env:CUBE_HOOK_URL
    $token = $env:CUBE_HOOK_TOKEN
    $context = $env:CUBE_HOOK_CONTEXT
    $conf = Join-Path $HOME '.config/bluebox-cube/hook.env'
    if (-not $token -and (Test-Path $conf)) {
        foreach ($line in Get-Content $conf) {
            if (-not $url -and $line -match '^CUBE_HOOK_URL=(.+)$') { $url = $Matches[1].Trim() }
            if ($line -match '^CUBE_HOOK_TOKEN=(.+)$') { $token = $Matches[1].Trim() }
            if (-not $env:CUBE_HOOK_CONTEXT -and $line -match '^CUBE_HOOK_CONTEXT=(.+)$') { $context = $Matches[1].Trim() }
        }
    }

    $raw = [Console]::In.ReadToEnd()
    if (-not $url -or -not $token) { exit 0 }
    $d = $raw | ConvertFrom-Json

    $project = if ($env:CLAUDE_PROJECT_DIR) { $env:CLAUDE_PROJECT_DIR } else { [string]$d.cwd }
    $project = Split-Path -Leaf ($project.TrimEnd('\', '/'))
    $kind = switch ($d.hook_event_name) {
        'SessionStart' { $d.source }
        'StopFailure' { if ($d.error_type) { $d.error_type } else { $d.error } }
        default { $null }
    }
    $fields = [ordered]@{
        event        = $d.hook_event_name
        session      = $d.session_id
        project      = $project
        tool         = $d.tool_name
        notification = if ($Notification) { $Notification } else { $d.notification_type }
        kind         = $kind
        at           = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds().ToString()
    }
    if ($context -eq '1') {
        $cut = { param($s, $n) if ($s -is [string] -and $s) { $s.Substring(0, [Math]::Min($s.Length, $n)) } }
        $fields['title'] = & $cut $d.session_title 100
        if ($d.hook_event_name -eq 'UserPromptSubmit') { $fields['prompt'] = & $cut $d.prompt 500 }
        if ($d.hook_event_name -eq 'Stop') { $fields['answer'] = & $cut $d.last_assistant_message 1000 }
    }
    $body = [ordered]@{}
    foreach ($k in $fields.Keys) {
        if ($fields[$k] -is [string] -and $fields[$k]) { $body[$k] = $fields[$k] }
    }

    Invoke-RestMethod -Method Post -Uri $url -TimeoutSec 2 -ContentType 'application/json' `
        -Headers @{ Authorization = "Bearer $token" } -Body ($body | ConvertTo-Json -Compress) | Out-Null
}
catch {
    # The cube is a nice-to-have; Claude Code must never notice it.
}
exit 0
