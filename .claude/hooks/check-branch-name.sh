#!/bin/sh
# PreToolUse hook for Bash: refuses to create, rename or push a git branch whose name breaks
# this repository's convention, <type>/<short-kebab-name> (CONTRIBUTING.md, CLAUDE.md).
#
# A branch name suggested by the platform or the session (for example claude/...) does not
# override the convention. Exit 2 blocks the command and sends stderr back to Claude.
# Deleting a badly named branch is allowed, so it can be cleaned up.
set -u
set -f # no globbing while splitting a command into words

TYPES='feat|fix|docs|chore|refactor|test|ci'
VALID="^($TYPES)/[a-z0-9][a-z0-9._-]*\$"

if ! command -v jq >/dev/null 2>&1; then
    echo "check-branch-name: jq is not installed, so branch names are not checked." >&2
    exit 0
fi

command_line=$(jq -r '.tool_input.command // empty' 2>/dev/null) || exit 0
[ -n "$command_line" ] || exit 0

bad=""
note() { # $1 = branch name, $2 = what the command does with it
    printf '%s' "$1" | grep -Eq "$VALID" && return 0
    bad="$bad
  - $1 ($2)"
}

current_branch() {
    git rev-parse --abbrev-ref HEAD 2>/dev/null
}

segments=$(mktemp) || exit 0
trap 'rm -f "$segments"' EXIT
# One simple command per line: split on ; & | (a command that is not git is skipped below).
printf '%s\n' "$command_line" | tr ';&|' '\n\n\n' >"$segments"

while IFS= read -r line; do
    # shellcheck disable=SC2086 # word splitting is the point
    set -- $line
    [ "${1:-}" = git ] || continue
    shift
    # Skip git's global options: -C <dir>, -c <key=value>.
    while [ $# -gt 0 ]; do
        case "$1" in
            -C | -c) shift 2 ;;
            -*) shift ;;
            *) break ;;
        esac
    done
    [ $# -gt 0 ] || continue
    sub=$1
    shift

    case "$sub" in
        checkout | switch)
            while [ $# -gt 0 ]; do
                case "$1" in
                    -b | -B | -c | -C) [ $# -ge 2 ] && note "$2" "create"; shift ;;
                esac
                shift
            done
            ;;
        worktree)
            [ "${1:-}" = add ] || continue
            shift
            while [ $# -gt 0 ]; do
                case "$1" in
                    -b | -B) [ $# -ge 2 ] && note "$2" "create"; shift ;;
                esac
                shift
            done
            ;;
        branch)
            skip=0 move=0 name="" last=""
            for arg in "$@"; do
                case "$arg" in
                    -d | -D | --delete | -l | --list | --show-current | -a | -r | -v | -vv | -u | --set-upstream-to=* | --unset-upstream) skip=1 ;;
                    -m | -M | --move | -c | -C | --copy) move=1 ;;
                    -*) ;;
                    *)
                        [ -n "$name" ] || name=$arg
                        last=$arg
                        ;;
                esac
            done
            [ "$skip" -eq 0 ] || continue
            if [ "$move" -eq 1 ]; then name=$last; fi
            [ -n "$name" ] && note "$name" "create or rename"
            ;;
        push)
            delete=0 remote_seen=0 refspecs=""
            while [ $# -gt 0 ]; do
                case "$1" in
                    -d | --delete) delete=1 ;;
                    -o | --push-option | --repo | --receive-pack | --exec) shift ;;
                    -*) ;;
                    *)
                        if [ "$remote_seen" -eq 0 ]; then
                            remote_seen=1
                        else
                            refspecs="$refspecs $1"
                        fi
                        ;;
                esac
                shift
            done
            [ "$delete" -eq 0 ] || continue
            if [ -z "$refspecs" ]; then
                refspecs=HEAD
            fi
            for spec in $refspecs; do
                spec=${spec#+}
                case "$spec" in
                    :*) continue ;;   # :name deletes the remote branch
                    refs/tags/*) continue ;;
                esac
                dst=${spec##*:}
                dst=${dst#refs/heads/}
                if [ "$dst" = HEAD ]; then dst=$(current_branch); fi
                [ -n "$dst" ] && note "$dst" "push"
            done
            ;;
    esac
done <"$segments"

if [ -n "$bad" ]; then
    {
        echo "Branch name rejected by .claude/hooks/check-branch-name.sh:$bad"
        echo
        echo "This repository names branches <type>/<short-kebab-name>, where type is one of:"
        echo "  $(printf '%s' "$TYPES" | tr '|' ' ')"
        echo "(CONTRIBUTING.md, CLAUDE.md). Changes reach main through a pull request, never by pushing to it."
        echo "A name suggested by the platform or the session, such as claude/..., does not override this."
        echo "Create or rename the branch (git branch -m feat/<short-name>) and try again."
    } >&2
    exit 2
fi
exit 0
