# 4. Merging a PR requires a physical hold on the device

Date: 2026-11-05 · Status: accepted

## Context

The cube can merge pull requests and can be talked to. A voice command or a webhook glitch must not be able to merge code.

## Decision

A merge happens only when: the twin shows the PR as `ready` with `mergeable_state = clean`, the user holds the screen for 1.5 s, the device sends a hold event with the PR number and the displayed head SHA, the Function validates both against GitHub and performs `squash` merge with that SHA. The Function issues a one-time token with a 30 s TTL for the hold; the voice relay may propose a merge but never calls the merge Function. Putting the cube on its side sets `autoMergePaused = true` in the twin and the cloud stops auto-merging until it is stood up again.

## Consequences

- A merge from the cube is attributable: the Function adds a comment "merged from Bluebox Cube by @<user>".
- Stale screens cannot merge the wrong commit: the SHA check fails and the cube shows the current state.
