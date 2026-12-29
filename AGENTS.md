# IPAEngine fork — agent instructions

The owner's latest request takes precedence. This is the owner's [IPAEngine fork](https://github.com/wenli767/IpaEngine), based on [upstream IPAEngine](https://github.com/Ma7moud3ly/IpaEngine) and a pinned [iDroid](upstream/idroid) submodule. Do not equate a successful build, old notes, or upstream claims with verified behavior on the target device.

## Start here

1. **Start with Hedwig.** On `wenli767/Hedwigs-Library` current `main`, read root `AGENTS.md`, then `general/memory.md` and applicable `coding/memory.md` and task-specific references. Current owner instructions override stored guidance. Reuse unchanged reads during the task; report missing, empty or inaccessible sources honestly. If Hedwig is unavailable, continue with available repository instructions and disclose the limitation.
2. Read this fork's [CHARTER.md](CHARTER.md) for its purpose and constraints, then [PENDING.md](PENDING.md) for **current verified state and one next action**. Follow that handoff unless the owner's current request supersedes it.
3. Read the linked active implementation plan, review findings, and relevant evidence **on demand**. Find the current milestone/version in `PENDING.md`, the actual source, tags and releases; do not rely on historical version labels in this file.
4. Consult the real code, [structure](docs/structure.md), [overlay/build rules](docs/overlay.md) and [Frenzy observations](docs/frenzy-compatibility-notes.md) as relevant. Work through the fork's `overlay/` and `overlay.lock` system; do not edit the pinned `upstream/idroid/` submodule directly.

## Development and verification

- Check current `main` and recent changes before editing. Reconcile concurrent work, preserve existing data and use a development branch or reviewable PR when practical. Make only owner-authorized changes to this fork; verify each GitHub write by reading it back.
- Keep the lightweight default. Experimental services and detailed logging must be opt-in, reversible and accurately reported. Logs must remain bounded; no secrets, private account data, unredacted personal traces or decrypted commercial IPAs may enter the repository.
- Record the exact build, source revision, iDroid/iOS versions, target device, service profile, results and relevant diagnostic evidence. Full iDroid results on another device are **suggestive**, not proof of a missing IPAEngine service. Prefer focused tests and controlled on-device verification over excessive unrelated test suites.
- Before distributing an experimental APK, verify its package identity, certificate continuity, updater destination and installation/data-preservation strategy. A PR artifact is not necessarily an update-compatible signed release. Verify actual behavior and downloadable artifacts before claiming success.
- **APK delivery.** Always give the owner a direct GitHub Actions artifact link in the form `[Download v<version> APK from GitHub Actions](https://github.com/wenli767/IpaEngine/actions/runs/<run_id>/artifacts/<artifact_id>)`. Use the verified build’s version and IDs. Confirm the artifact is available and contains the signed APK. Remind the owner to sign in to GitHub and extract the APK from the ZIP. If the artifact is missing or expired, say so. Do not substitute a sandbox link or a workflow overview page.
- **Authorized commits and documentation updates to this fork are permitted.** Creating external/public releases, tagging a release for publication, making public announcements, contacting the upstream maintainer or submitting upstream PRs require the owner's separate authorization. Never interpret a planning request as authorization to publish.

After meaningful progress, update [PENDING.md](PENDING.md) with the verified commit, actual build/device evidence, blockers and one next action. Use Git history for completed work rather than maintaining a duplicate activity log.
