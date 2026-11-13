---
name: pr-review
description: How to review a pull request in bluebox-cube — what to check in order, what blocks a merge, and how to phrase findings. Use when asked to review a PR or a diff.
---

# PR review

Review in this order and stop at the first blocker.

1. **Scope.** One concern? Title a valid Conventional Commit? Linked issue? If not, ask for a split before reading code.
2. **Contract.** Does the diff touch `contracts/`? Then it must also touch `src/Cube.Simulator` and `firmware/` (or explain why not) and add an ADR. Missing any of these blocks.
3. **Where the logic lives.** Business decisions in `firmware/` or `src/Cube.Simulator` block. They belong in `src/Cube.Core`.
4. **Security.** Webhook signature checked before parsing? No token on the device path? Merge path requires the hold token? Secrets in `local.settings.json`, Bicep params or tests block.
5. **Tests.** New behaviour in `Cube.Core` without a unit test blocks. Recorded webhook payloads for new event types belong in `src/Cube.Functions.Tests/payloads/`.
6. **Design fidelity.** UI strings, statuses and colours must match the design system in `docs/design/system`. Point to the screen name when they do not.
7. **Everything else** (naming, structure, docs) is a suggestion, marked as such.

Write findings as: file:line, what is wrong, why it matters, what to do. Say explicitly whether the PR is approved, needs changes, or you only left comments.
