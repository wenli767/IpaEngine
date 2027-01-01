# IPAEngine handoff

Updated 2026-12-31 · [Investigation index](docs/investigation/INDEX.md) · [Historical handoff and previous builds](https://github.com/wenli767/IpaEngine/blob/6159406f09f2972d6c707d0d1a1d42a960c5451a/PENDING.md)

**Working S20 control** — standalone v0.3.17, `dev.wenli767.ipaengine.standalone019`, code 103242, [source 2930386](https://github.com/wenli767/IpaEngine/commit/293038654fb079bf8d907b57b849f82cea30119a), iDroid 0.11.0. Owner reports Standard typing worked after stock `kbd` registration and completed downloads, and opening menus did not restart Tiny You. Preserve installation and data. [Build distinctions](docs/investigation/compatibility.md#build-identity).

**Open** — choppy gameplay, audio gaps and slow loading. A shared CPU cause for the first two is plausible. Standalone writer sampling failed. Separate menu reloads on later builds from slow initial loading. [Open Pack clipping](docs/investigation/graphics.md#open-pack-clipping) survived fullscreen and a viewport change. Treat it separately. Fetch work is paused. Keep the keyboard branch, graphics recovery, hosted GPU and 0.14 migrations separate. Avoid the [perf.2 reboot risk](docs/investigation/compatibility.md#performance-edition) on the primary S20. No upstream contact.

**Next action** — check the existing standalone boot log for `QoS niceness off` and any prior override result before considering the [scheduling comparison](docs/investigation/scheduling-ipc.md#s20-adb-tests). Preserve unrelated boot arguments. No new build is needed for that check.

**Coverage** — [both account summaries](docs/investigation/INDEX.md#provenance) reconciled against repository evidence through December 31. The second summary was chat-only. Unverified measurements retain their source labels. No new device run.
