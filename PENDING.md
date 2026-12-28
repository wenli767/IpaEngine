# IPAEngine performance handoff

**Active experiment:** work/v0.3.4-gpu-release, based on [v0.3.3 handoff](https://github.com/wenli767/IpaEngine/blob/d287c20e088e148887ae97e6ce8fbbb2d3356d20/PENDING.md). The S20 already reaches Frenzy login; slow camera response remains unresolved. No new physical-device result or publication.

The [reviewed v0.3.4 plan](docs/v0.3.4-gpu-release-plan.md) records the exact v0.11 source match, narrow host-only #3891 backport, opt-in release switch, bounded timing counters, signing and controlled comparison. The patch applies cleanly; local pinned staging, exact reims-vgpu header checkout and upstream allocator test with added synchronous fallback test pass. Android native compilation, matching GPU library packaging and signed APK availability remain unverified until CI completes.

**One next action:** Verify CI's arm64 host link against the original v0.11 GPU library, all APK/signature/package checks and actual signed artifact. Only then provide the artifact to the owner for an in-place off/on S20 trial under matched settings; preserve login and installed iOS data. Never infer a speedup from CI.
