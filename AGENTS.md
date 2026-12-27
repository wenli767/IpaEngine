# IPAEngine fork — agent entry point

Follow the owner's latest request. This repository is a lightweight Android iOS-app runner derived from [upstream IPAEngine](https://github.com/Ma7moud3ly/IpaEngine), built as an overlay on pinned [iDroid v0.11.0](upstream/idroid). Do not mistake upstream documentation or a successful build for verified behavior on the owner's device.

## Start here

1. Read [CHARTER.md](CHARTER.md) for purpose, boundaries and acceptance.
2. Read [PENDING.md](PENDING.md) for the verified current state, blockers and **one next action**. Continue from that action unless the owner's current instruction supersedes it.
3. For v0.2.1, read the revised [implementation plan](docs/v0.2.1-implementation-plan.md) and its [Technical Review](docs/v0.2.1-technical-review.md). The four major findings were resolved **in the plan**; implementation and S20 verification are still pending. Treat the plan's signing, logging and test gates as requirements, not completed work.
4. Consult the actual source and [structure](docs/structure.md), [overlay/build rules](docs/overlay.md) and [Frenzy observations](docs/frenzy-compatibility-notes.md) as needed. For changes to iDroid-owned files, use the project's `overlay/` and `overlay.lock` machinery rather than editing `upstream/idroid/` directly.
5. Apply [Hedwig's Library](https://github.com/wenli767/Hedwigs-Library) `AGENTS.md` and relevant general/coding guidance **when accessible**. If a named source is unavailable, state that rather than claiming it was read. Reuse unchanged content within the same task.

## Development and verification

- Begin from current `main`, inspect the latest source and relevant tags; preserve concurrent changes. For implementation, use a working branch or reviewable PR when available and verify GitHub writes by reading them back.
- Treat the separate full-iDroid comparison as suggestive, not a matched control for the S20. Record exact APK, source revision, iOS/iDroid build, device, profile, result and log/session per experiment.
- Preserve lightweight default behavior. New services and tracing must be opt-in, reversible, accurately report applied state and never silently erase app data. Trace storage is bounded; redact personal identifiers before public evidence or upstream reports.
- Before installing or releasing fork APKs, resolve signing continuity, package identity and `UpdateSite`'s upstream-repository target. PR artifacts and tagged releases are different distribution paths.
- Favor relevant targeted Go/Android checks and a single repeatable on-device test matrix over broad, speculative test suites. Verify the downloadable APK and real installation before calling a release complete.
- Keep this repository's work state in [PENDING.md](PENDING.md); use Git history for routine changes. Public issues, upstream contact, PRs to someone else's repository and publication require separate owner authorization.

**No secret tokens, account data, raw private logs, or decrypted commercial IPAs in this public Git repository.**
