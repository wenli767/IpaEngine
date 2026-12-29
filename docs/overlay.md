# Building on iDroid: the overlay

IpaEngine is iDroid plus a set of files of its own. iDroid is never edited: it is a git
submodule, and the build copies our files over a copy of it.

```
IpaEngine/
  upstream/idroid/      iDroid (github.com/tiann/idroid), a submodule pinned to a release (v0.13.0)
  overlay/              our files, at the paths they have in iDroid
  overlay.lock          each overridden iDroid file, with the iDroid version it was made from
  artifacts/            prebuilt parts (not tracked): GPU host and drivers, iOS's daemons
  tools/overlay/        stage.sh, build.sh, check.sh, sync.sh, prebuilt.sh
  out/                  the build (not tracked): out/tree, out/ipa-engine.apk
```

## Files in overlay/

- **New files**: files iDroid doesn't have (`kernel/lazy.cpp`, `tools/fwprep/store.go`,
  `guest/board/`...). The checker flags collisions when upstream adds one.
- **Overrides**: whole copies of iDroid files, with our changes in them. `overlay.lock`
  lists them. Keep them few, and keep each change in them small: a call into a new file
  (`lazy::on_fault(...)`), not the work itself.

## Building

The Docker image has the Android NDK, SDK, Go and Java. Build it once:

```
docker build -t ipa-apk-builder tools/apk-builder
```

The prebuilt parts come from the APK of the pinned release (its GitHub release page). Fill
`artifacts/` once for each release:

```
sh tools/overlay/prebuilt.sh path/to/iDroid-v0.13.0.apk
```

The v0.4 build verifies the release digest before extraction. It rebuilds the GPU host and
Vulkan shim with matching sources and uses the release runtime, compiler, device drivers
and Metal bundles. The old six patches have been reconciled into v0.13 source overrides.
Only the host test harness patch remains. Staging applies it with zero fuzz.

Pin a release, not a commit between releases: the prebuilt parts have to match the iDroid
they run with, and only a release has an APK.

Build the app (Git Bash):

```
sh tools/overlay/build.sh
```

Steps:
1. `check.sh` refuses overrides made from another iDroid version than the pinned one.
2. `stage.sh` writes `out/tree`: the pinned iDroid, `overlay/` over it, then `artifacts/`
   in its `build/`. It then names the app:
   - `APP_ID` (default `ma7moud3ly.ipaengine`) is the installed package. It is also used
     for authorities, intent actions, the GPU socket, the shortcuts' target and `run-as`
     in the device scripts.
   - `APP_NAME` (default `IpaEngine`) is the launcher's label and the app's name in its
     text, in every language. The iOS helpers keep their names (iDroid Assistant, iDroid
     Clip).
   - The Java classes keep iDroid's package, `dev.idroid.panel`.
3. Docker builds ikernel, `ipa-launch`, `ipa-register.dylib`, fwprep and the APK in `out/tree`, and
   keeps the original `idroid-daemon` intact. The iOS job loads `ipa-register.dylib`.
4. The result is `out/ipa-engine.apk`. CI sets the experimental version name and code.
   Local builds use Git history unless overridden. Settings > About also shows the pinned iDroid version.

### Signing

Without settings, `artifacts/debug.keystore` signs the APK: the first build makes it.

To sign with your own key, write `local.properties` at the root (git never tracks it):

```
storeFile=path/to/release.jks
storePassword=...
keyAlias=release
keyPassword=...
```

`keyPassword` defaults to `storePassword`, and `keyAlias` to the keystore's only key. Write
the path with `/` (a relative one is from the root), or escaped as Android Studio writes it.
The environment variables `SIGN_KS`, `SIGN_KS_PASS`, `SIGN_ALIAS` and `SIGN_KEY_PASS` win over the file.

An app installs over another only when both are signed with the same key. Moving from the
debug key to yours means uninstalling once, and that deletes the app's data (iOS's root).

## Experimental builds on this branch

The workflow builds v0.4.0 test packages on the migration branch. Only trusted builds
use the persistent experimental certificate and upload an APK. Pull requests compile
without signing secrets. The updater points to `wenli767/IpaEngine`. No public release or
tag is produced. See [the current handoff](../PENDING.md) for the verified artifact.

## Historical upstream publishing process

These upstream notes do not apply to the experimental workflow.

At a start the app compares its version with the latest release of `Ma7moud3ly/IpaEngine` on
GitHub, and offers a newer one in a dialog with its notes. Download opens the APK in the browser.
The app asks once each time its process starts, and when **Check for updates** in the settings is
tapped.

GitHub builds and publishes the release (`.github/workflows/build.yml`) when a version tag is
pushed. The tag has to be on `main`:

```
git tag v0.1.0
git push origin v0.1.0
```

It runs the tests, builds the APK, checks its version and signing certificate, and publishes it as
`IpaEngine-v0.1.0.apk`. Last, it checks that the app will find the release.

### Release notes

Write a release's notes in `docs/releases/TAG.md`, such as `docs/releases/v0.1.0.md`, before the tag:

- The release takes its notes from that file, and so do its pre-releases (`v0.1.0-rc1`). Without the
  file, the notes are the commits since the last release.
- A change to the file on `main` updates the release on GitHub (`.github/workflows/notes.yml`).
  Notes edited on GitHub are replaced by the file's then.
- The app's update dialog shows the notes as plain text: headings and lists stay readable, tables do
  not. It shows only the part before a line `---`.

### Pre-releases

A tag with a `-`, such as `v0.1.0-rc1`, makes a pre-release, which the app does not offer. A phone
with a pre-release is offered its final release: `0.3.0-rc1` gets `0.3.0`. In 0.2.0 and older it is
not: install the final release by hand.

### GitHub secrets

A release needs the signing key, as secrets of the repository: Settings > Secrets and variables >
Actions > New repository secret. The values are those of `local.properties` ([Signing](#signing)):

| Secret | Value | |
|---|---|---|
| `KEYSTORE_BASE64` | the file `storeFile` names, in base64 | required |
| `KEYSTORE_PASSWORD` | `storePassword` | required |
| `KEY_ALIAS` | `keyAlias` | only if the keystore has more than one key |
| `KEY_PASSWORD` | `keyPassword` | only if it is not the same as `storePassword` |

This copies the keystore in base64 to the clipboard (PowerShell):

```powershell
[Convert]::ToBase64String([IO.File]::ReadAllBytes("path\to\release.jks")) | Set-Clipboard
```

Every release is signed with the same key, or phones cannot update to it. The workflow stops at
another one: `CERT_SHA256` in it is the key's certificate. A fork sets its own.

### Pull requests

A pull request to `main` runs the tests and builds the APK, without the secrets. The APK is on the
run's page for 14 days. It is signed with a key made for that run, so it does not install over
a release. Changes to the docs alone do not start a build.

## Moving to a new iDroid release

Review the release APK and the GPU harness patch before changing the pin.
The sync guard stops until that patch has been reviewed. Update the prebuilt digest,
workflow and all lock entries together. Stage the gitlink with `git add upstream/idroid`
before running the checker.

`sync.sh` moves the submodule, and merges iDroid's changes into each override three ways:
the version the override was made from, the override, and the new version. A clean merge
needs nothing more. A conflict is left in the file between `<<<<<<< overlay` and
`>>>>>>> upstream`. Resolve it, then build: the build refuses files with conflict marks.
Then commit the submodule, `overlay.lock` and `overlay/` together.

Set `IDROID_TAG` and `IDROID_SHA256` in `.github/workflows/build.yml` to the new release and its APK's
checksum, which GitHub shows on the release's page.

Files that disappeared upstream are reported and kept; move their changes to what replaced
them.

## The overrides

| File | Our change |
|---|---|
| `CMakeLists.txt` | Builds our files in `kernel/` into ikernel: `lazy`, `names`, `crypto_check`, `flush`, `prealloc`, `timeline`, `old_cpu`, `lse`, `fp16` and `stubs`. |
| `kernel/bsd.cpp` | Lazy store hooks: file opens, reads, mmap, munmap, fork; lazy names before a folder is listed. Uses v0.13 file reservation for `F_PREALLOCATE`. |
| `kernel/bsd_fs.cpp` | Completes a lazy file before it is copied or renamed; lazy names before a folder is listed, counted or copied. |
| `kernel/path.cpp`, `kernel/path.h` | A path that is not there is asked for if it is a lazy name. |
| `kernel/darwin.cpp` | The link count of a folder with lazy names. |
| `kernel/bsd_sysctl.cpp` | Fetches missing cache pages read by a copy-in. |
| `kernel/codesign.cpp` | Completes a lazy file's code signature. |
| `kernel/identity.cpp` | Accepts phone screens down to 16:9. |
| `kernel/iokit.cpp` | Timeline: records the first frame shown. |
| `kernel/ipc.cpp` | Timeline: records who sends messages to whom. |
| `kernel/loader.cpp` | Lazy store: maps executables and the dyld cache in pieces; fetches the cache pages it reads and patches before the fault handler is set. |
| `kernel/isa_compat.cpp` | Calls `old_cpu` for the atomic and half-precision instructions of processors without LSE and FP16 ([lse.md](lse.md)). |
| `kernel/log.h` | Adds the `time` log class. |
| `kernel/log.cpp` | Keeps the log's first 16 MB and at least its last 32 MB; what is between takes no storage. |
| `kernel/main.cpp` | Starts the timeline; `--log time`. |
| `kernel/memobj.cpp` | Fetches missing cache pages read by the kernel. Calls `flush` for shared code mapped a second time. `mach_make_memory_entry` asks `plain_pages.h` before it reads `/proc/self/maps`. |
| `kernel/proc.cpp` | Timeline: exec and exit; lazy store: cache recording, lazy names, a web view's start. In app mode, inserts `ipa-back.dylib` into the app. Calls `crypto_check` at exec and exit. |
| `kernel/signals.cpp` | Fetches a missing cache page on SIGSEGV/SIGBUS. iOS can pause the thread that waits for it (`fetch_fault`). |
| `kernel/trap.cpp` | Retries a syscall that got EFAULT on a missing cache page. |
| `kernel/vm.cpp` | Lazy store: munmap and mprotect keep the cache's holes. Marks new memory in `plain_pages.h`. |
| `tools/fwprep/main.go` | Adds the `ranges` and `store` commands, and `cache -cpu-only`. |
| `tools/fwprep/cache.go` | `cache -cpu-only`: only the code rewrites for the phone's CPU. Before the boot job adds new code patches, fetches their bytes from the lazy store (`lazypatch.go`). |
| `tools/fwprep/launchd.go` | App mode: one app at boot, with fewer jobs; SpringBoard's job runs ipa-board (`board.go`). In every mode, no Siri speech models (`siri.go`). |
| `tools/fwprep/with-apfs.sh` | Applies `go-apfs-locate.patch` too, for `fwprep index`. |
| `scripts/build-apk.sh` | Packs `ipa-launch`, `ipa-register.dylib`, `ipa-back.dylib` and `IPABoard.app`; renames the package to `APP_ID`. |
| `scripts/build-register.sh` | Builds the registration helper. The original universal daemon retains its signed entitlements. |
| `app/.../MainActivity.java` | App mode keeps Android's bars; back goes back in the iOS app, then to the home screen (`AppBack.java`). Opens `IpaSetupActivity` before setup, and shows the start screen (`StartScreen.java`) and the lazy store's progress (`FetchProgress.java`). Shows iOS's questions (`AskDialog.java`). The volume buttons change Android's media volume, which iOS's follows. |
| `app/.../Device.java` | App mode: iOS's screen is the space between the bars. |
| `app/.../PhoneDisplay.java` | Screens between the bars, down to 16:9. |
| `app/.../GuestFiles.java` | Starts the lazy store (`LazyStore.java`) before boot; installs `IPABoard.app`. |
| `app/.../Kernel.java` | Adds the options that record an app ([logging.md](logging.md)). Turns off iOS's on-disk logs and forgets old questions before each boot; deletes the lazy names' list with iOS. |
| `app/.../Setup.java` | Checks for Linux 4.19 on phones without PAuth. |
| `app/.../BootAnimation.java` | IpaEngine's logo while iOS starts; in app mode the app's icon and a bar (`StartScreen.java`). |
| `app/res/.../ic_launcher*.xml` | IpaEngine's icon, written by `tools/brand/gen_icon.py`. |
| `app/AndroidManifest.xml` | `HomeActivity` is the launcher's entry; adds `IpaSetupActivity` and `IpaSettingsActivity`. |
| `app/res/xml/shortcuts.xml` | The launcher's Settings shortcut opens `IpaSettingsActivity`. |
| `app/res/drawable/ic_shortcut_settings.xml` | That shortcut's icon in IpaEngine's colors. |
| `app/.../IpaPayload.java` | Its plist reader is open to `IpaApps.java`; finds an app's extensions that the App Store encrypted. |
| `app/.../InstallActivity.java` | Hands the picked or shared IPA files to `HomeActivity`. |
| `app/.../Installer.java` | Shows `InstallDialog`; records each payload's size, stops a cancelled job, and deletes encrypted extensions before iOS gets the app. |
| `app/.../PanelView.java` | In app mode the start screen fades 0.3 s after ipa-board's ready signal when the app's picture came before it, and both edges are Android's back gesture along their whole length. |
| `app/.../BatteryLink.java`, `CameraLink.java`, `VideoDecoderLink.java` | Read their sockets through `SocketInput.java`, so a connection iOS resets does not abort a debuggable build. |
| `app/.../LogShare.java` | The logs' ZIP also has the lazy store's and ipa-board's logs, and the start of `ikernel.log` as well as its end. |
| `app/.../UpdateSite.java` | The update check asks for IpaEngine's releases on GitHub. |
| `app/.../UpdateCheck.java` | A test version (`0.3.0-rc1`) counts as older than its final release (`0.3.0`). |
| `app/.../BackgroundService.java` | The running notification has a Stop button (`StopRuntime.java`): it ends iOS, the lazy store and the app. |

## The app's own screens

- `HomeActivity`: the launcher's screen. The card at the top says whether iOS runs, shows what
  the app uses (`EngineUsage`: memory, processor, processes, storage) and has Stop
  (`StopRuntime.engine`). The app that runs has a green dot and a button that closes it
  (`IpaApps.close`). While Android's child-process limit is on, a card opens
  `IpaSetupActivity`; the limit does not stop the setup. The screen lists the IPAs installed in iOS, with their
  names and icons (`IpaApps.java`, `CgbiPng.java` for Xcode's crushed PNGs). The header has the
  project's GitHub page and the settings. A tap writes
  the app's bundle ID to app mode and opens it. If iOS runs another app, or this one has
  ended, a byte in the FIFO `/private/var/idroid/app-open` has ipa-board open it; if nobody
  reads the FIFO while another app runs, iOS restarts.
  Import IPA picks IPA files and installs them on this screen (`InstallActivity`,
  `InstallDialog`). iOS starts in the background if it is not running. With no app yet, app
  mode holds `-`: ipa-board starts and opens nothing.
  Each app has a menu:
  - Add to home screen pins a launcher shortcut with the app's icon. It starts
    `OpenActivity`, which has no screen of its own and opens the app. An app it cannot open
    at once (iOS has to restart, or the app is gone) goes to `HomeActivity`.
  - Uninstall stops iOS if it runs, deletes the app's bundle and data containers and its
    preferences (its extensions' too), and writes `ls-rebuild` for ipa-board
    (docs/ipa-board.md). A pinned shortcut turns grey; a tap on it opens IpaEngine, which
    says that the app is gone. It gets its icon back when the app is imported again.
- `guest/installer/ipa-register.c` (`scripts/build-register.sh`): a library in the unified iOS daemon.
  It registers the app just installed with Launch Services. If that fails, or the app was
  removed, every app is registered again. `/private/var/tmp/ipa-register.log` has each result
  and its time.
- `InstallDialog`: the dialog of an import, in place of iDroid's installation history. Each
  IPA has a bar, its stage and a percentage: unpacking counts bytes against the payload's
  size, then iOS's steps (waiting, checking, copying, registering) follow at fixed points.
  While iOS downloads parts of itself, the stage shows the percentage or the MB, or the error.
  At iOS's first start a note says that it takes a few minutes.
  Cancel stops a job that is queued or unpacking, or takes it back from iOS's inbox before
  iOS claims it. When everything is installed it closes and the home screen
  lists the new apps.
- `IpaSettingsActivity`: the settings, in place of iDroid's: theme, language, graphics, battery
  optimization, Stop iOS, Share logs, the version with **Check for updates** beside it, the credit to
  iDroid and the licenses.
  The launcher's Settings shortcut (`app/res/xml/shortcuts.xml`) and the home screen's
  gear open it.
- `IdleHelpers`: ends eight iOS helpers (the installer's, the icon service and five that run at
  start) once each has used no processor time for 20 seconds; launchd starts them again on
  demand. While the lazy store fetches files it takes 60 seconds, and while an app installs
  nothing ends. `BackgroundService` runs it while iOS runs.
- `IpaSetupActivity`: the first-run screen. It checks the processor, kernel, memory,
  storage, whether iOS is installed, and Android's background limits, in place of iDroid's
  guide. Without iOS it offers the download from Apple, with its size, and shows its progress
  (`IosDownloadService`). A build that is not a release also shows the command that installs it from a
  computer. Memory only warns, below 3 GB reported (a phone sold with 4 GB reports more).
- `FetchProgress`, `FetchBadge`: a small label at the top of iOS's screen while the lazy store
  downloads parts of iOS, from `files/store.progress` (`tools/fwprep/progress.go`): the percentage of
  the prefetch profile, or the MB of what iOS asks for by itself. It shows once a download has gone on
  for 1.5 seconds or got 1 MB, leaves 3 seconds after the last piece, and lets touches through. A dialog
  says when the store cannot reach its source. Both stay away while the start screen shows.
- `AskDialog`: iOS's questions, such as whether an app may use the camera, as Android dialogs
  ([ipa-board](ipa-board.md#questions)).
- `StartScreen`: what app mode shows until the app has its first picture: the app's icon and
  name, a line (Starting, what is being downloaded, or that the source cannot be reached),
  a bar, and IpaEngine's logo at the bottom. The bar shows the prefetch's percentage, and
  moves from side to side when the end is not known. With no app chosen,
  IpaEngine's logo and name take the app's place. `BootAnimation` draws it.
