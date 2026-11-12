# 17. The enclosure is a versioned artefact in the repository

Date: 2026-11-12 · Status: proposed

## Context

The enclosure went through v1/v2 (printed), v3/v3.1, v4, v4.1 and v4.2 in a week.
Only v1/v2 is on `main`; v3–v4.1 sit in draft PR #19; v4.2, the version being printed, exists only as a CAD model outside the repository and its print exports.
An earlier OpenSCAD model was lost with an agent's worktree.

## Decision

1. Each enclosure version is named (`v4.2`, `v4.3`, …) and its CAD features and parameters carry the version prefix (`v42 …`, `v42_…`).
2. When the owner accepts a version, its rebuild script or build log, its notes (parts, colours, orientation, checks) and its print exports (STL per part per colour, 3MF per part, `README.txt`) go into `hardware/print/<version>/` in one PR. Large binary exports may stay out if the owner prefers; the notes and the script do not.
3. The CAD model stays the source while a version is in work.
4. Facts the prints teach go to [`docs/enclosure`](../enclosure/README.md) and `hardware/SPEC.md`.

## Consequences

- v4.2 is owed to the repository, and draft PR #19 needs either v4.2 added or a decision to close it.
- Rebranding the cube touches only the logo panels and the inlays, which are files in the repository.
- Exports in the repository make the repo larger; the owner decides per version.

## Evidence

Draft PR #19; PR #72 (inlay SVGs); exports of 2026-11-10; [`docs/history/enclosure-and-printing.md`](../history/enclosure-and-printing.md).
