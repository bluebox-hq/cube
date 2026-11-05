---
name: ci-gate
description: What must be green before a PR in bluebox-cube can merge, how to run it locally, and how to fix the usual failures. Use before opening or updating a PR, or when CI is red.
---

# CI gate

Branch protection on `main` requires: `hygiene`, `dotnet`, `firmware`, `infra` (jobs that find nothing to build pass trivially) and `CodeQL`, plus one approving review.

## Run locally first

```
dotnet format --verify-no-changes && dotnet build -warnaserror && dotnet test
cd firmware && idf.py build
```

## Usual failures

| Job | Symptom | Fix |
| --- | --- | --- |
| hygiene / EditorConfig | trailing whitespace, CRLF, missing final newline | `dotnet format whitespace` or your editor; never change `.editorconfig` to make it pass |
| hygiene / gitleaks | a key or token in the diff | remove it, rotate the secret, add to `.gitignore`; do not add to an allowlist |
| hygiene / lychee | dead link in Markdown | fix the link; for private design artifacts use the exported copy in `docs/design` |
| dotnet | warning treated as error | fix the warning; `#pragma warning disable` needs a comment saying why |
| dotnet test | contract test fails | the twin schema changed — update `contracts/`, simulator and firmware together, add an ADR |
| firmware | `idf.py build` fails on a component | check `firmware/idf_component.yml` versions; never vendor a copy of a managed component |
| CodeQL | finding on new code | fix it; dismissals need a justification in the PR |

## Do not

- Retry a red job hoping it is flaky. Find out why first; if it really is flaky, open an issue with the log.
- Skip or weaken a check to merge. Ask the maintainer instead.
