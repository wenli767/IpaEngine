# IPAEngine fork — v0.3.21 autonomous build handoff

**Status: v0.3.21 signed APK BUILT and VERIFIED in [GitHub Actions run 52689362184](https://github.com/wenli767/IpaEngine/actions/runs/52689362184).** Source SHA **243faff9d306c84463b02ef7c149eb7024ba7b21**; [direct artifact (ID 18215387593)](https://github.com/wenli767/IpaEngine/actions/runs/52689362184/artifacts/18215387593) contains `IpaEngine-v0.3.21.apk` and `notes.md`. Android package `dev.wenli767.ipaengine.experimental`, versionName **0.3.21**, versionCode **103252**, signer SHA-256 `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb`. APK SHA-256 `2c9f874be18bf26be78ff6a69206c8a207806b705492c835ee0e0d1792df0650` independently matched the ZIP notes; ZIP SHA-256 `8d057287fdc3b69234b1d92b71a1b0db2f1362035cf8b059ce52d998b9321c3a`. All build, source/Go/JIT/schema, sign/identity and artifact steps passed. No release/tag published. Device effects unverified.

**Preserved:** installed v0.3.20 guest data and working JIT/PAuth correction, default keyboard and Safe Boot, v0.11 GPU runtime, one opt-in Share Logs ZIP with manual Tiny You Opening/Playable. No guest firmware reset or migration.

**Fix admission:** F1 upstream XR graphics patch omitted pending exact render-format/in-place-support confirmation and Rust build prerequisites. F2 Linux RT scheduling omitted pending same-app-UID permissions and safety proof. Exact WebKit JS scene readiness remains outside source visibility. Do not substitute speculative fixes.

**Targeted new events:** GPU-host selected guest slow method spans (77) and audiomxd time-constraint policy requests/port lookup (137). The old frame/PCM/IPC chains remain. These records do not independently prove JS frame stalls, audio-writer attribution or game-ready critical path.

**ONE NEXT ACTION:** Owner installs the verified APK **over the existing v0.3.20 installation without uninstalling/resetting** and tests Frenzy → Tiny You with Performance recording + one normal Share Logs ZIP. Confirm user data, audio, loading and gameplay on the S20. **No device test has occurred and no symptom improvement has been claimed.**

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
