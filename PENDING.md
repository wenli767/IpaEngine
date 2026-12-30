# IPAEngine v0.3.24 — technical review READY; plan only

**Status (2026-12-30):** [v0.3.24 Evidence Closure and Diagnostic Reliability Plan](docs/v0.3.24-evidence-closure-plan.md) technically reviewed and corrected; [review](docs/v0.3.24-technical-review.md) verdict **READY for narrow Gate A/B implementation and read-only Gate C source assessment** after separate authorization. Five Major planning findings corrected, second-pass readback verified. Isolated `work/v0.3.24-evidence-closure-plan` starts from the S20-analyzed v0.3.23 source branch; the installed APK still reports `4c36104648452b00edc3b42e10628b902fe8c6fd` (pinned iDroid v0.11). No v0.3.24 functional source changes, tests, APK, firmware rewrite, signing, installation or public release.

**Scope:** Correct the confirmed read-only `inspect-objc` 64-subcache limitation **and its same-map Mach-O/text assumption** within the current 8-second Share Logs budget; repair host-only `assessment.py` v0.3.23/0.3.24 handling, separately check built-source provenance and replay the private S20 ZIP outside CI; complete the existing-source cause matrix. The 12.663-second WebKit.Networking event is **generic Mach receive waiting**, not a verified reply/critical-path delay. No demonstrated WebKit zero-opcode, game-frame or first audio starvation cause. No speculative runtime repair.

**ONE NEXT ACTION:** Implement the **reviewed Gate A (staged read-only Go cache inspector)** and **Gate B (host-only Python causal assessment)** only when separately authorized, including positive >64-subcache tests and private replay of the existing v0.3.23 ZIP; complete Gate C's documentary source/evidence matrix before considering any v0.3.24 APK. Building, firmware writing and public release remain unapproved.

---

# IPAEngine v0.3.23 — S20 logs analyzed; root causes unresolved

**Status (2026-12-30):** v0.3.23 Gates A–C implemented on `work/v0.3.23-implementation` under the [reviewed plan](docs/v0.3.23-webkit-crash-plan.md) and [implementation audit](docs/v0.3.23-implementation-audit.md). **Signed APK build PASSED**, from exact GitHub source `4c36104648452b00edc3b42e10628b902fe8c6fd`. [Verified GitHub Actions build](https://github.com/wenli767/IpaEngine/actions/runs/52706128732) · [artifact](https://github.com/wenli767/IpaEngine/actions/runs/52706128732/artifacts/18220989823). The automated build did not publish a release, tag, modify firmware, install on a device, or add a speculative WebKit repair; the owner subsequently installed and recorded the app on the S20.

**Verified APK:** `IpaEngine-v0.3.23.apk`, package `dev.wenli767.ipaengine.experimental`, versionName `0.3.23`, versionCode **103272** (> v0.3.22's 103262), signer SHA-256 `ee08a76c337dda00a60e3cb589a960719f0746dc792d13fcde7ff77f8a585bdb` (the existing experimental signing certificate), APK SHA-256 `50be209d38f47109f3403263551fae264ebfcb951bc97c502900a67939cb68ed`. The archive's APK bytes were independently extracted and SHA-256 checked after successful CI; an install-compatible *signer/package/version* was verified, but actual Android/S20 data retention is not yet device-tested.

**Gate A:** The production `fwprep install` entry point validates CPU capabilities before its upstream destructive operation, without guessing on missing/malformed auxv. The existing `cache -patch-only` operation remains available without a CPU probe; no automated cache rewrite.

**Gate B:** One bounded read-only summary of installed libobjc guard/original/unknown patterns is included in the opt-in Share Logs ZIP as `cache-guard.txt`. It does not modify installed root/cache files.

**Gate C:** The existing SIGILL crash report now supplies precomputed shared-cache mapping/subcache/UUID/protection/file-offset identity where safely known. All existing registers/PC/instruction reporting remains; no additional signal-handler blocking I/O.

**Verification:** [Source-only ARM64/Go/Java/native CI passed](https://github.com/wenli767/IpaEngine/actions/runs/52705401964). The signed build's production-source pin, Go/fwprep and native regression suite, pinned iDroid v0.11 assets, Android build, APK certificate/package/version check and artifact upload all passed in [run 52706128732](https://github.com/wenli767/IpaEngine/actions/runs/52706128732).

**S20 acceptance observation (2026-12-30 02:00 CST):** One uploaded v0.3.23 Share Logs ZIP confirms installed version and source `4c36104648452b00edc3b42e10628b902fe8c6fd`, pinned iDroid v0.11, active matching schema-3 recorder, root present, 101,760 retained rows with 4 guest-partition drops. One Opening→Playable pair measures **40.216 s** (v0.3.22 single run: 62.788 s; uncontrolled). **Current ikernel.log has no WebKit SIGILL**; the archived `ikernel.previous.log` instead holds six repeated zero-instruction crashes in the separate `Highway Afterglow.app` at PC `0x18dff17c0`, with **no new cache-map annotation**, so it cannot validate v0.3.23 mapping identity. The current `cache-guard.txt` confirms `capability=known lse2=absent` and cache UUID `2031cc2ca338374fac86d04d7e4b2b5c` but returns `state=unknown reason=too-many-subcaches`: the source inspector's 64-file cap prevents actual guard classification on this device. A 12.663-s generic WebKit.Networking Mach receive wait overlaps Tiny You loading, but has no matching recorded request and no proven game-readiness dependency. After Playable, Android delivered 20.6 frames/s in the first 20 s and 47.35 frames/s in the next 20 s, **not verified game-scene FPS**. Audio remains abnormal: 352 cumulative re-primes, 636 cumulative underruns, 12.630 s observed exact PCM-writer runnable waiting across 70 verified intervals; relay passed 25,407,232 bytes with zero recorded drops, Android accounted for 25,335,296 read plus 71,936 skipped. This is a downstream symptom without a proved earliest callback/producer cause. **Offline assessment defect:** `tools/performance/assessment.py::_status_metadata` admits only 0.3.20–0.3.22, so its automated v0.3.23 provenance guard would suppress otherwise valid records; manual source/boot match above was checked instead. No confirmed WebKit crash repair, causal loading improvement, graphics scene FPS, or audio fix.

**ONE NEXT ACTION:** Develop one **source-only diagnostic correction plan** for (1) selecting the relevant installed libobjc cache executable mapping without the inappropriate 64-file cutoff, bounded and read-only, and (2) accepting verified v0.3.23 boot/source in the offline assessment; then use the existing 12.663-s WebKit.Networking wait and prior repeated zero-target faults to specify the exact missing source-observable dependency before proposing any runtime change. **No firmware rewrite, speculative WebKit/GPU/audio repair, new APK cycle, or public release is authorized by this evidence.**

---

# IPAEngine v0.3.22 — on-device investigation complete

**Verified run (2026-12-30, S20):** Android reports IPAEngine 0.3.22, the correct built source `fa9d56aec5533b2b2570dce4b92394f404a41a41`, and a matching active schema-3 recorder boot. Root data remains present. The uploaded one-ZIP run includes **162,716 events**, **18 guest events dropped**, and zero missing/overwritten records. [Signed APK artifact](https://github.com/wenli767/IpaEngine/actions/runs/52693817433/artifacts/18217308135) remains unchanged.

**Confirmed v0.3.22 diagnostic result:** WebKit GPU processes produced **1,473** selector-activity buckets and **9** >16 ms calls (all GPU `WaitCompletions`, none `Submit`/`SubmitBatch`). Thus prior system-UI-only attribution is corrected, but **Tiny You JS/scene frames and asynchronous GPU command rings are still not observable**. Share Logs' built/installed-version labeling is now consistent.

**Loading:** Manual Tiny You Opening-to-Playable **62.788 s**, versus **42.830 s** on the prior v0.3.21 capture; single uncontrolled runs do not establish a version regression. During the load, WebKit.Networking and WebKit.WebContent terminated on `SIGILL` with the **actual fetched instruction `0x00000000`** at two different guest PCs. WebKit replacement processes appeared around 17–18 seconds after Opening. The kernel crash reporter source independently verifies this is the memory word read at the PC, rather than a guessed unsupported opcode. No joined Tiny You scene-readiness dependency exists, so these crashes are **credible loading contributors, not yet the complete root cause**. Earlier v0.3.20 logs have a similar zero-instruction WebKit failure: do not blame the preserved JIT fix without VM mapping evidence.

**Graphics:** Previous `DualSourceBlending` pipeline refusal / WebKit.GPU abort did not occur **in this particular session**, but the pinned Metal2Vulkan runtime was **not changed**, and its known compatibility bug is not demonstrably fixed. Board display frames remain separate from WebKit scene FPS.

**Audio:** Still abnormal: **598** recorded recovery events; cumulative **603 re-primes / 1,101 underruns**. Exact PCM writer remained `SCHED_OTHER` at nice −6, with **15.66 seconds** cumulative runnable waiting in 79.77 seconds of valid scheduler intervals. No relay loss observed; actual iOS time-constraint request cannot be tied to exact PCM-writer Mach port.

**Source investigation completed (2026-12-30):** The pinned iDroid v0.11 firmware-preparation source includes an Objective-C method-cache race workaround for processors lacking FEAT_LSE2: `tools/fwprep/cache.go::emptySlotCheck` changes a specific `objc_msgSend` sequence into a zero-IMP guard. This is a **real known correctness risk**: on CPUs without 16-byte atomic pair loads, a selector and its method pointer can be read inconsistently. The guard was already implemented by upstream commit `fb196bd102fbaa9a3cae4a1fc6562035f2f6ce77`, preceding the pinned v0.11. Two **remaining code defects/limitations** were found: `hostHWCap` silently treats an unreadable/missing `/proc/self/auxv` AT_HWCAP as **feature present**, possibly preventing NoLse2 patching; and `emptySlotCheck` patches only one exact method-lookup instruction pattern, with no verified count/readback in our exported diagnostics. The APK was installed over existing firmware; ordinary `fwprep cache -patch-only` does not redo the instruction rewrite. These are **potential explanations, not a demonstrated cause** of the recorded zero-opcode SIGILL: both crash PCs are nonzero addresses containing 0x00000000 and neither exact origin map, branch instruction or prepared-cache libobjc bytes are in the ZIP. Shared-cache reuse and MAP_JIT shared alias safeguards are present in the pinned source, so do not incorrectly attribute the crash to their absence. No code edits or APK were made.

**ONE NEXT ACTION:** Do not issue another blind graphics/JIT fix. On the next permitted implementation, fail closed on unreadable CPU feature identification and verify the installed firmware's actual `objc_msgSend` guard words/coverage in the existing bounded ZIP before attributing a WebKit crash to a torn IMP. Only repair a missing guard or a separately proven branch/mapping mechanism; keep existing JIT and data unchanged.

**Scope:** This handoff records diagnostic evidence only. No runtime source change or additional APK build was made.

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
