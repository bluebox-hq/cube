# 18. Pull request rows show checks and comments

Date: 2026-11-12 · Status: proposed

## Context

Screen set v2 (`docs/design/system`, issue #84) drops the review-status icon from pull request rows and shows what GitHub shows instead: checks as `✓ 4/4` (green), a spinner and `2/4` (amber) while they run, `✗ 3/4` (red) when one fails, and a comment count.
The twin has the passed/total ratio of the checks, but not whether a check failed or is still running: `status` folds a failed check into `changes_requested` and running checks into `running`, and neither tells the two apart from an approval or a review.
It has no comment count at all.

## Decision

Two optional fields on `github.prs[]` in `contracts/cube-state.schema.json`:

1. **`checksState`**: `passing`, `running` or `failing`, from the check runs on the head commit. Any failed, timed-out or cancelled run means `failing`; otherwise any run not completed means `running`; otherwise `passing`. The field is absent when the commit has no check runs.
2. **`comments`**: the conversation comments plus the review comments on the pull request, as GitHub counts them. Octokit's pull request model has the first; one page (100) of review comments counts the second.

Both are optional, so twins without them stay valid. The cube falls back to `status` when `checksState` is missing (an older cloud), and hides the bubble at 0.

## Consequences

- One more GitHub call per open pull request per refresh (the review comments page), next to the three already made (pull request, reviews, check runs).
- A pull request with more than 100 review comments shows 100 plus its conversation comments.
- The cube no longer shows draft, conflict or "changes requested" on the row; those stay on the merge detail screen.
