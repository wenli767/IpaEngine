# IPAEngine v0.3.22 — verified signed diagnostic build

**Current status:** [GitHub Actions run 52693817433](https://github.com/wenli767/IpaEngine/actions/runs/52693817433) passed source/schema/JIT, fwprep/slim, Android APK compile, signing and artifact checks. **Built source:** `fa9d56aec5533b2b2570dce4b92394f404a41a41`. [Build artifact #18217308135](https://github.com/wenli767/IpaEngine/actions/runs/52693817433/artifacts/18217308135) contains `IpaEngine-v0.3.22.apk` (39,378,980 bytes) and `notes.md`. The downloaded ZIP SHA-256 is `5ca3e21c24e885925b21733cd79b44b239ab01d5e826e7a10de13e359325e96c`; the extracted APK SHA-256 is `aa606b701d78ed7e32e4d701887b8fba7898d451409e246c3983a41ca94c96c2`, matching the bundled provenance note.

**Updater identity:** package `dev.wenli767.ipaengine.experimental`, versionName `0.3.22`, versionCode `103262`, persistent signing certificate SHA-256 `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb`. Designed to install **over 0.3.21 without uninstall or guest-root reset**; actual S20 installation remains unverified.

**What changed:** WebKit and selected Frenzy now emit bounded **guest-side GPU method** evidence (events 138/139) distinct from the system compositor. Share Logs derives actual APK build version and offline provenance rejects inconsistent build/device version data. Existing opt-in Share Logs ZIP, manual Opening/Playable markers, JIT/PAuth fix, audio/PCM collection, original GPU runtime and guest data all remain unchanged. See [v0.3.22 development plan](docs/v0.3.22-development-plan.md).

**What was not fixed:** The XR Metal2Vulkan patch failed strict pinned-v0.11 source applicability in [CI 52693356744](https://github.com/wenli767/IpaEngine/actions/runs/52693356744); it was **not included**. Confirmed WebKit GPU pipeline crashes and audio time-constraint translation remain unresolved; Tiny You loading dependency is still unverified. No live improvement is claimed.

**ONE NEXT ACTION:** Install verified v0.3.22 APK over existing v0.3.21 on Galaxy S20, run Frenzy → Tiny You with existing Performance recording and manual Opening/Playable, and export one normal Share Logs ZIP for a source-identity-joined comparison. No further implementation or build is justified until this diagnostic evidence is examined.

---

## Historical v0.3.21 autonomous build handoff

**Status:** Owner authorized v0.3.21 signed GitHub Actions APK build without a manual approval checkpoint. Source implementation on this isolated branch includes **only** two bounded diagnostic additions and version/schema support, all listed in [implementation audit](docs/v0.3.21-implementation-audit.md). Do not claim real-device improvement. No public tag/release authorization.

**Preserved:** installed v0.3.20 guest data and working JIT/PAuth correction, default keyboard and Safe Boot, v0.11 GPU runtime, one opt-in Share Logs ZIP with manual Tiny You Opening/Playable. No guest firmware reset or migration.

**Fix admission:** F1 upstream XR graphics patch omitted pending exact render-format/in-place-support confirmation and Rust build prerequisites. F2 Linux RT scheduling omitted pending same-app-UID permissions and safety proof. Exact WebKit JS scene readiness remains outside source visibility. Do not substitute speculative fixes.

**Targeted new events:** GPU-host selected guest slow method spans (77) and audiomxd time-constraint policy requests/port lookup (137). The old frame/PCM/IPC chains remain. These records do not independently prove JS frame stalls, audio-writer attribution or game-ready critical path.

**Next action:** Run the branch-only **automated, signed v0.3.21 GitHub Actions build**, verify package/signer/version/artifact and deliver the direct artifact link. If an admitted code/build gate fails, fix it and rerun automatically; do not publish a release. Device acceptance is subsequent and unverified.

---

## Historical v0.3.21 plan-only handoff (superseded)

**Status:** v0.3.21 root-cause development plan and source-backed Technical Review completed and corrected on this isolated documentation branch. **No v0.3.21 functional implementation, APK build, signing, release or S20 test has occurred.** See [development plan](docs/v0.3.21-root-cause-development-plan.md) and [technical review](docs/v0.3.21-technical-review.md). The reviewed baseline is v0.3.20 source 470e2580983de62743c09e0081a01d90627dbbda with pinned iDroid v0.11; preserve the working JIT, existing opt-in one-ZIP diagnostics and the three Tiny You targets only.

**Review closure:** F-1 v0.3.20-only assessment source/boot verification; F-2 Rust GPU patch applicability/rebuild; F-3 app-UID audio scheduling permission and safety; F-4 unproven pre-swap/scene-readiness dependency; F-5 event validators/retention; F-6 stale installation status. Resolved **in the written plan only**, not in production. Conditional fixes are omitted if unprovable; no additional logging without a source-visible discriminating edge.

**Actual installation:** the prior v0.3.20 recordings establish test evidence but do not by themselves verify the current installed APK's certificate/versionCode or guest-root state. Main's older v0.3.18 installation note is historical. Check device evidence before proposing any next install.

**ONE NEXT ACTION:** Owner reviews the corrected v0.3.21 plan and Technical Review. Subsequent source implementation, an exact-commit APK build, and publication each require their own authorization. Do not modify the older v0.3.19/v0.3.20 releases.

---

## Historical v0.3.20 source-only checkpoint (superseded as current handoff)

**Status: independent audit corrections passed host-only CI; STOP for owner inspection and exact-commit build approval. No APK built, signed, published or installed.**

**Actual phone installation:** signed v0.3.18 **testing** APK from source `4e9f9dbd9de69b921d15e163d8c1a10414535d21` (not v0.3.19). Verified historical APK identity: package `dev.wenli767.ipaengine.experimental`, versionCode **103232**, persistent certificate SHA-256 `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb`. v0.3.20 manual build job is prepared to use the **same existing `TEST_SIGNING_BUNDLE`** and `ipaexperimental` alias with `versionName=0.3.20` / **versionCode 103242**. Signed package and actual install-over compatibility remain unverified until the authorized APK build.

**Scope:** clean official IPAEngine v0.3.0 with pinned iDroid v0.11; only JIT/PAuth functional performance correction, targeted gameplay/audio/loading diagnostics, existing opt-in bounded recorder/manual Opening→Playable inside Frenzy and ordinary Share logs ZIP. Restored only the v0.3.18 checked `fwprep job` boot-failure safety path and validated reused launchd root structures. No experiments, automatic game-open marker, new optimization, PCM QoS repair, audio driver rebuild, new recording system or guest-root migration.

**Source-only evidence** — [CI 52670171262](https://github.com/wenli767/IpaEngine/actions/runs/52670171262) verified [51c3ea1](https://github.com/wenli767/IpaEngine/commit/51c3ea1856460e6f300b4e217a83fb7bb7ee27fd) with 50 Python tests, native and JVM checks, eight stamp variants generated by both installed and candidate fwprep sources, and repeat preflight. Root rejection now identifies the preservation stop. The follow-up host test exercises production IPC, swap and GPU recording helpers alongside the writer/relay through Java ZIP export. Three deliberately broken local copies failed the corresponding checks. Check the latest branch CI before approving the SHA. [Scope and limitations](docs/v0.3.20-prebuild-audit.md).

**Unverified:** final Android compilation/link, signing, APK installation over actual S20 v0.3.18 preserving guest apps/accounts/data, actual root layout on that S20, runtime diagnostics and performance. Unknown legacy root layouts intentionally fail closed without reset. Owner's phone root has not been inspected.

**Next action:** owner inspects the corrected **exact working-branch HEAD** and the [scope audit](docs/v0.3.20-prebuild-audit.md). Only the owner's separate **approval of that exact SHA** may authorize a single signed APK build; a later changed SHA requires new approval. Publishing a tag/Release requires another distinct authorization. The published historical v0.3.19 release remains unchanged.
