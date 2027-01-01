# IPAEngine handoff

2027-01-01 · [Investigation routes](docs/investigation/INDEX.md) · [Prior handoff](https://github.com/wenli767/IpaEngine/blob/9b5d0dbf311360e1f42af0b098d329632007118f/PENDING.md)

**Keep installed** — [standalone 0.3.17](https://github.com/wenli767/IpaEngine/releases/tag/standalone-v0.3.17-103242), `dev.wenli767.ipaengine.standalone019` 103242, [source 2930386](https://github.com/wenli767/IpaEngine/commit/293038654fb079bf8d907b57b849f82cea30119a), iDroid 0.11.0. Existing Standard typing worked after manual stock keyboard registration and completed downloads. Menu opening did not restart Tiny You. Ignore the legacy updater. Preserve data. [Build distinctions](docs/investigation/compatibility.md#build-identity).

**Development** — main starts from that runtime and tools. [0.3.17.2 CI](https://github.com/wenli767/IpaEngine/actions/runs/53189748076) compiled and checked 103244 with a disposable key. No distribution or device acceptance. Its updater is isolated, writer failure stages are distinct and QoS startup reports eligibility. The separate 103243 keyboard candidate remains untested on the S20. [Verification and release procedure](docs/overlay.md#publishing-a-release).

**Open** — frame stalls, audio gaps and slow initial loading. Shared CPU contention is plausible. The two [short boots](docs/investigation/audio.md#standalone-short-boots) contain successful polls but no confirmed gameplay boundary. The [long recording](docs/investigation/audio.md#standalone-0317--2930386) lost writer identity. The saved logs do not establish a QoS override. Keep menu reloads, [Open Pack clipping](docs/investigation/graphics.md#open-pack-clipping), hosted GPU and migration experiments separate. Fetch work paused. Avoid [perf.2](docs/investigation/compatibility.md#performance-edition) on the primary S20. No upstream contact.

**Next action** — recover the original long standalone Share Logs ZIP if available and run [the offline reporter](docs/investigation/scheduling-ipc.md#log-export-by-build) on the relevant interval before requesting another device run. Do not change scheduler settings based on missing log lines.
