# Building and development

How IpaEngine is built, where its iOS comes from, app mode and `fwprep ranges`. The example builds `dev.wenli767.ipaengine.local` as `out/ipa-engine.apk`.

## Runtime APK

Use `dev.wenli767.ipaengine.standalone019` for the S20 control. The local example uses an isolated package. Never uninstall a working package to resolve a signing error.

The app is iDroid, untouched, as a submodule (`upstream/idroid`), with our files over it (`overlay/`). Package `dev.wenli767.ipaengine.local`, named "IPAEngine Local". It is an app of its own: it runs without iDroid on the phone.

### Building the APK (Windows, Docker)

You need Git, Docker Desktop and iDroid's v0.11.0 APK, from its GitHub releases page. In Git
Bash:

```
git clone https://github.com/wenli767/IpaEngine.git
cd IpaEngine
git submodule update --init
docker build -t ipa-apk-builder tools/apk-builder
sh tools/overlay/prebuilt.sh path/to/iDroid-v0.11.0.apk
APP_ID=dev.wenli767.ipaengine.local APP_NAME="IPAEngine Local" sh tools/overlay/build.sh
```

- `prebuilt.sh` takes the Mac-built and GPU parts from the APK into `artifacts/`. Run it once for each iDroid release.
- `build.sh` builds `out/ipa-engine.apk`, signed with your key if you set one in `local.properties` (see [Signing](overlay.md#signing)). If not, it creates a debug key and uses that.

Pushes run host tests. Code pull requests and manual dispatches can compile the APK ([Publishing a release](overlay.md#publishing-a-release)).

[overlay.md](overlay.md) covers the layout, the overrides and moving to a new iDroid release (`tools/overlay/sync.sh`).

iDroid's GPU library runs on the Adreno 618 since v0.11.0 (its `16-bit-storage-buffer-access-leaves-the-floor-Adreno.patch`).

### Getting iOS onto the phone

The APK has no iOS in it. There are two ways to get it:

| | Way | State |
|---|---|---|
| 1 | **From the network.** The app fetches the parts iOS uses from Apple's servers. No computer and no iDroid. | The way for everyone: **Download iOS** in the app ([lazy-store.md](lazy-store.md), step 5) |
| 2 | **From your computer.** You make a slim iOS and serve the rest over USB. | For developers. Only a build that is not a release shows it on the first-run screen ([slim-ios.md](slim-ios.md)) |

### App mode (`overlay/guest/board`)

IpaEngine always runs iOS in app mode: one app on the screen, no Home Screen. SpringBoard does not run. `ipa-board`, our own system app, takes its place and opens the app ([ipa-board.md](ipa-board.md)).

The file `/private/var/idroid/app-mode` in iOS holds the bundle ID of the app to open, or `-` for none, when iOS starts only to install an app. The Android app writes it when you tap an app or import one.

To set it by hand for an installed app, write it, then restart iOS (Git Bash):

```
adb shell "run-as dev.wenli767.ipaengine.local sh -c 'mkdir -p files/root/private/var/idroid && echo com.example.app > files/root/private/var/idroid/app-mode'"
```

SpringBoard and its Home Screen run only when the file is missing, which is useful for development: `adb shell run-as dev.wenli767.ipaengine.local rm files/root/private/var/idroid/app-mode`, then restart iOS. Opening an app from IpaEngine's list writes the file again.

`ipa-launch` (`overlay/guest/applaunch`) is a fallback for an APK built without `ipa-board`: SpringBoard then runs in app mode, and `ipa-launch` has it open the app.

App mode also removes the Home Screen's widgets and wallpapers, some background daemons, and Siri (`appModeDisabledLabels` in `overlay/tools/fwprep/launchd.go`).

In every mode, iOS does not download Siri's speech models (about 700 MB): `com.apple.assetsubscriptiond`, which asks mobileassetd for them, is turned off, and the boot job deletes any that are there (`overlay/tools/fwprep/siri.go`). Dictation has no speech recognition.

## `fwprep ranges`

`overlay/tools/fwprep/` adds a subcommand to iDroid's fwprep. It finds the byte ranges of the IPSW that hold a list of files, without downloading the files.

```
fwprep ranges [-device MODEL] [-ipsw URL|PATH] [-o ranges.json] LIST
```

- `LIST`: one path a line, or `SIZE<TAB>PATH`, relative to the root.
- `-ipsw`: an http(s) URL (read with Range requests) or a local IPSW. Default: the iPhone14,7 IPSW on Apple's CDN.
- Paths under `private/preboot/Cryptexes/OS/` are looked up in the OS cryptex, the rest in the System volume.
- The zip directory, AEA headers and APFS metadata are fetched. File contents are only mapped to the AEA segments that hold them.

Output (`ranges.json`):

| Field | Meaning |
|---|---|
| `ranges` | merged `[start, end)` byte ranges of the IPSW |
| `totalBytes` | their total: the download size |
| `metadataBytes` / `contentBytes` | fetched for lookups / segments holding the files |
| `missing` | paths not in the images (made by fwprep, iDroid or iOS) |
| `failed` | paths in an image that could not be read |

`ranges.go` and `aea/ranges.go` are in `overlay/tools/fwprep/`; `main.go`'s override adds the command.
