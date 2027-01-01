# Repository structure

Where everything is. How the overlay sits on iDroid, and what each override changes, is in
[overlay.md](overlay.md). What makes the app smaller and faster is in
[optimizations.md](optimizations.md).

```
upstream/idroid/   iDroid v0.11.0, untouched (git submodule)
overlay/           IpaEngine's files, at the paths they have in iDroid
tools/             building, making a slim iOS, measuring
docs/              these documents
overlay.lock       the iDroid files overlay/ replaces, and the version each was made from
.github/           host checks, APK verification and legacy release notes
```

Not tracked: `artifacts/` (prebuilt parts of iDroid's APK), `prebuilt/`, `out/` (the build),
`local.properties` (the signing key's settings), and everything of Apple's.

Start with [the current control](../PENDING.md) and [investigation routes](investigation/INDEX.md). The standalone overlay includes `jit_pauth.h`, `threads.cpp`, `PerformanceCapture.java`, `WriterIdentity.java` and the GPU host patches. [Offline reports](investigation/scheduling-ipc.md#log-export-by-build) live under `tools/performance/`.

[Build profiles](overlay.md#publishing-a-release) separate offline checks from signing. Local builds default to `dev.wenli767.ipaengine.local`.

## The parts at run time

| Part | Runs in | Made from |
|---|---|---|
| The Android app | Android | `overlay/app/` over iDroid's `app/` |
| `ikernel`, in place of iOS's kernel | Android, a process for each iOS process | `overlay/kernel/` over iDroid's `kernel/` |
| `fwprep`: prepares iOS's files, runs the lazy store | Android | `overlay/tools/fwprep/` over iDroid's `tools/fwprep/` |
| `ipa-board`: the system app that shows your app | iOS | `overlay/guest/board/` |
| `ipa-launch`: the fallback for a build without `ipa-board` | iOS | `overlay/guest/applaunch/` |
| `ipa-register`: registers an imported app | iOS, in iDroid's installer | `overlay/guest/installer/` |

## `overlay/app/`: the Android app

Java files are in `src/dev/idroid/panel/`. "Override" is a changed copy of an iDroid file.

| File | What it does |
|---|---|
| **Screens** | |
| `HomeActivity.java` | The engine's card, the app list, each app's menu, Import IPA |
| `EngineUsage.java` | Memory, processor, processes and storage the app uses |
| `IdleHelpers.java` | Ends iOS's helpers that have nothing to do |
| `OpenActivity.java` | A shortcut's start: opens its app |
| `MainActivity.java` (override) | The screen iOS draws on |
| `StartScreen.java`, `BootAnimation.java` (override) | What shows until the app has its first picture |
| `IpaSetupActivity.java` | The first-run checks, and the download of iOS |
| `IpaSettingsActivity.java` | The settings |
| **Apps** | |
| `IpaApps.java` | Lists, opens, switches and uninstalls apps; their shortcuts |
| `CgbiPng.java`, `IpaPayload.java` (override) | Read an app's icon and its Info.plist |
| `InstallActivity.java`, `Installer.java` (overrides), `InstallDialog.java` | Import: the files picked, the jobs, the dialog |
| **iOS** | |
| `Kernel.java` (override) | Starts and stops iOS |
| `GuestFiles.java` (override) | Puts our iOS programs into the root before each boot |
| `AppBack.java` | Android's back inside the iOS app |
| `AskDialog.java` | iOS's permission questions as Android dialogs |
| `LazyStore.java`, `FetchProgress.java`, `FetchBadge.java` | Start the lazy store; show its progress |
| `WebParts.java` | Fetches what web pages use when an app that links WebKit opens |
| `IosDownloadService.java` | Installs iOS from Apple's server |
| `StopRuntime.java`, `BackgroundService.java` (override) | The notification and its Stop button |
| **Device** | |
| `Device.java`, `PhoneDisplay.java`, `PanelView.java` (overrides) | iOS's screen size and picture |
| `Setup.java` (override) | The phone's requirements |
| `SocketInput.java`; `BatteryLink.java`, `CameraLink.java`, `VideoDecoderLink.java` (overrides) | Links between Android and iOS |
| `UpdateSite.java` (override) | Project links. `UpdateCheck.java` and `StandaloneUpdate.java` read [the promoted channel](../channels/standalone019.properties) |

`res/` has the icons (the launcher's are overrides), the colors and the text
(`values/strings-ipa.xml`, and Arabic in `values-ar/`). `AndroidManifest.xml` and `res/xml/shortcuts.xml` are overrides.
`ios/index.gz` says where iOS's files are in Apple's IPSW ([lazy-store.md](lazy-store.md#installing-from-apple)).

## `overlay/kernel/`: ikernel

| File | What it does |
|---|---|
| `lazy.cpp`, `lazy.h` | The lazy store's side in ikernel: finds missing parts, waits for them, maps them |
| `names.cpp`, `names.h` | Lazy names: asks the store for files and folders not made yet |
| `crypto_check.cpp`, `crypto_check.h` | Runs iOS's crypto self-test whole once after an update, then without its tests |
| `flush.cpp`, `flush.h` | Flushes the processor cache for shared code, only for the pages that are in memory |
| `prealloc.cpp`, `prealloc.h` | `F_PREALLOCATE`: reserves disk space for a file |
| `timeline.cpp`, `timeline.h` | `--log time`: when each program starts and which services it talks to |
| `loader.cpp`, `bsd.cpp`, `bsd_fs.cpp`, `bsd_sysctl.cpp`, `codesign.cpp`, `memobj.cpp`, `signals.cpp`, `trap.cpp`, `vm.cpp` (overrides) | Call `lazy.cpp` where iOS opens, reads, maps or runs a file |
| `proc.cpp` (override) | Inserts `ipa-back.dylib` into the app |
| `proc.cpp`, `ipc.cpp`, `iokit.cpp`, `log.h`, `main.cpp` (overrides) | Call `timeline.cpp` |
| `path.cpp`, `path.h`, `darwin.cpp`, `bsd.cpp`, `bsd_fs.cpp`, `proc.cpp` (overrides) | Call `names.cpp` where iOS looks up a path or lists a folder |
| `identity.cpp` (override) | The screen sizes iOS accepts |

`overlay/CMakeLists.txt` (override) adds the new files to the build.

## `overlay/tools/fwprep/`: preparing iOS

| File | What it does |
|---|---|
| `store.go`, `ahead.go`, `progress.go` | The lazy store: fetches, writes and prefetches parts; its progress |
| `names.go` | Lazy names: makes files and folders from the list when ikernel asks |
| `cache.go` (override), `lazypatch.go` | Rewrite the dyld cache's code for the phone's processor, missing parts included |
| `launchd.go` (override), `board.go` | The list of programs iOS starts; app mode's, with ipa-board |
| `siri.go` | Removes Siri's speech models |
| `ranges.go`, `aea/ranges.go` | `fwprep ranges`: where files are inside Apple's IPSW |
| `netindex.go` | `fwprep index`: every file's place in the IPSW, reading a file through it, and a smaller index from another |
| `ipswsource.go`, `ipswfile.go` | The lazy store's Apple source: reads parts from the IPSW, prepares dyld cache pages, keeps downloaded segments; `fwprep plan` |
| `netinstall.go` | `fwprep net-install`: makes the root from the index and downloads what the first start needs |
| `with-apfs.sh`, `go-apfs-locate.patch` | Our addition to the APFS reader, for the index |
| `main.go` (override) | The commands |

## `overlay/guest/` and `overlay/scripts/`

Each iOS program has its C source, its `entitlements.plist` and `libSystem.tbd`, which it links
to instead of Apple's SDK. `board/` also has the app's `Info.plist`.

| Script | What it builds |
|---|---|
| `build-board.sh` | `IPABoard.app`, and `ipa-back.dylib`, which goes back inside the app and sets Flutter's colour |
| `build-applaunch.sh` | `ipa-launch` |
| `build-register.sh`, `macho-edit.py` | `ipa-register.dylib`, and iDroid's installer linked to it |
| `build-apk.sh` (override) | The APK |

## `tools/`

| Folder | What is in it |
|---|---|
| `overlay/` | `build.sh` (the APK), `stage.sh` (iDroid and the overlay in one tree), `check.sh` (overrides are up to date), `sync.sh` (a new iDroid version), `prebuilt.sh` (parts of iDroid's APK) |
| `apk-builder/` | The Docker image the build runs in |
| `slim/` | `slim`: `pack`, `unpack`, `send`, `scan`, `profile`, `serve`, `mirror`, `thin` (`main.go`, `profile.go`, `serve.go`, `mirror.go`, `names.go`). `mirror` keeps what is downloaded from Apple and limits it. `install-slim.sh` puts iOS on the phone. `index.py` writes the index of iOS's archive. `boot_set.py` lists what must be on the phone from the start |
| `slim/recipes/` | What to keep and prefetch: file names and byte ranges, no iOS data |
| `measure/` | Scripts (`pages.sh`, `paths.py`, `sample.sh`, `cpu.sh`, `timeline.py`, `pages/`) and their results (`*.md`, with `*.txt`, `*.plist` and `*.json` beside them) |
| `phone/` | `import-idroid-firmware.sh`: reuses iOS from an installed iDroid |
| `brand/` | `gen_icon.py`: writes the icon |

The recipes in `slim/recipes/`:

| File | What it lists |
|---|---|
| `boot.json` | What must be on the phone before anything is fetched |
| `web.profile` | What to fetch when an app with web pages, or a web view, first opens (76 MB) |
| `app.profile` | What to prefetch for app mode, a new iOS's first start included (1.03 GB) |
| `unused.txt` | Files and folders to leave out: Siri and others that no app used (`slim pack -skip`) |
| `boot.profile` | What to prefetch for the Home Screen (2.17 GB) |
| `app2-install.json` | What making the Data volume reads; `boot_set.py` takes it |

## `docs/`

| File | What it covers |
|---|---|
| `structure.md` | This page |
| [investigation/INDEX.md](investigation/INDEX.md) | Fork investigations by symptom, with evidence and build-specific conclusions |
| [S8 wireless ADB](s8-wireless-adb.md) and [S20 controls](s20-adb-performance-experiments.md) | Connection, build-specific settings and rollback |
| `optimizations.md` | What is smaller and faster than iDroid, how, and by how much |
| `building.md` | Building the APK, app mode, `fwprep ranges` |
| `slim-ios.md` | Making a slim iOS on the computer and putting it on the phone |
| `overlay.md` | The overlay, each override, releases, the app's screens |
| `lazy-store.md` | The lazy store's design |
| `ipa-board.md` | The system app in SpringBoard's place |
| `lse.md` | Older processors (Armv8.0): iOS's atomic and half-precision instructions in software |
| `fast-launch.md` | The plan for faster starts, and what is done of it |
| `releases/` | Historical release notes |
| `images/` | The logo and the README's screenshots |

## Where to change what

| To change | Look in |
|---|---|
| The app list, menus, shortcuts | `HomeActivity.java`, `IpaApps.java` |
| Importing and installing | `Installer.java`, `InstallDialog.java`, `guest/installer/ipa-register.c` |
| How the app opens inside iOS | `guest/board/ipa-board.c` |
| Which iOS services start | `tools/fwprep/launchd.go` |
| What is fetched, and when | `tools/fwprep/store.go`, `kernel/lazy.cpp`, `tools/slim/recipes/` |
| Text | `res/values/strings-ipa.xml` and `res/values-ar/strings-ipa.xml` |
| The iDroid version | `tools/overlay/sync.sh` ([overlay.md](overlay.md)) |
