# IPAEngine 0.3.0 Performance 3 — safety handoff

**2026-12-30:** Owner reports a full Galaxy S20 reboot with perf.2. Samsung bugreport retained fatal TrustZone/NoC reset `TZBSP_ERR_FATAL_NOC_ERROR`, not the failing master or software cause. **Perf.2 failed device stability acceptance. Do not repeat on the primary S20.** Prior v0.3.4 S20 experiment tested PR #3891 deferred GPU block frees ON/OFF (reduced free-call time, no demonstrated gameplay benefit). PR #3892 coordinated IOSurface polling was new in perf.2.

**Current change, owner-authorized:** v0.3.0-perf.3 adds **Experimental IOSurface retirement** switch, OFF by default. OFF makes the GPU host advertise the **legacy synchronous kSurfaceGone** path; ON advertises optional **kSurfacePolling** and enables batched GPU-surface release. Both host and all guest processes negotiate the same capability at GPU-host startup; Stop iOS then restart to apply. Effective path printed in gpu-host.log. This reuses the #3892 compatibility branch; it does **not** fully restore the old pre-#3892 guest reclamation implementation, so OFF cannot be considered proven safe. Other perf.2 changes (including PR #3891 deferred block returns) remain unchanged.

**Build gate:** CI pinned iDroid 0.11 source/native host + ikernel + Java, persistent signer, identity `dev.wenli767.ipaengine.performance`, version `0.3.0-perf.3`, versionCode `103303`, verified downloadable APK and source SHA. No release or tag. No iOS install/reset or normal 0.3/0.14 changes.

**One next action:** Run pinned source and signed APK CI on `work/v0.3.0-performance-3` and verify the artifact. **No phone hard-crash reproduction.** [perf.2 review](docs/v0.3.0-perf2-technical-review.md) · [candidate ledger](docs/v0.3.0-perf2-implementation-status.md).
