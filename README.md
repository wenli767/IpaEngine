<div align="center">

<img src="docs/images/logo.svg" width="128" alt="IpaEngine logo">

# IPAEngine · standalone fork

**Run iOS apps on Android. One tap, one app, about 1.2 GB.**

Import an `.ipa`, tap it, and it opens like any Android app.<br>
**No full iOS. No emulator. No app farm. No TestFlight.** Just the parts of iOS your app uses, running natively on your own phone.

### [Standalone 0.3.17 APK · S20 reference build](https://github.com/wenli767/IpaEngine/releases/download/standalone-v0.3.17-103242/IPAEngine-0.3.17-Standalone.apk)

[Current status](PENDING.md) · [Investigation index](docs/investigation/INDEX.md) · [Upstream](https://github.com/Ma7moud3ly/IpaEngine)

The reference APK uses `dev.wenli767.ipaengine.standalone019`, code 103242. If already installed, keep it and its data. Ignore its legacy updater prompt for the experimental package. Development on `main` starts from this build. Changes in source do not change installed APKs.

[How to install](#install)

[![License](https://img.shields.io/badge/license-GPL--3.0--or--later-blue.svg)](LICENSE)
![Platform](https://img.shields.io/badge/platform-Android%20arm64-3DDC84?logo=android&logoColor=white)
[![Based on iDroid](https://img.shields.io/badge/based%20on-iDroid%20v0.11.0-34C470)](https://github.com/tiann/iDroid)

<img src="docs/images/screen-install.png" width="23%" alt="Downloading iOS from Apple's server: 33%, about 5 minutes left">&nbsp;
<img src="docs/images/screen-empty.png" width="23%" alt="The home screen after installing iOS: the engine is off, 1.2 GB of storage, no apps yet">&nbsp;
<img src="docs/images/screen-home.png" width="23%" alt="The home screen: the engine's memory, processor, processes and storage, and two imported apps">&nbsp;
<img src="docs/images/screen-app.png" width="23%" alt="Wonderous, a Flutter app for iPhone, running on a Poco X3 NFC">

</div>

---

## Contents

- [Install](#install)
- [The problem](#the-problem)
- [What's different from iDroid](#whats-different-from-idroid)
- [How IpaEngine works](#how-ipaengine-works)
- [Features](#features)
- [Requirements](#requirements)
- [Known issues](#known-issues)
- [Structure](#structure)
- [Building](#building)
- [Documentation](#documentation)
- [Credits and license](#credits-and-license)

---

## Install

1. Download the APK from [the standalone testing release](https://github.com/wenli767/IpaEngine/releases/tag/standalone-v0.3.17-103242) on your Android phone and open it.
2. Open IpaEngine and tap **Download iOS**. It gets 1.5 GB from Apple's server, so use Wi-Fi. You do this once.
3. Tap **Import IPA**, pick your `.ipa`, and tap the app to open it.

No computer is needed. Check the [requirements](#requirements) first.

## The problem

You build iOS apps, native, with Flutter, Kotlin Multiplatform or React Native, but you have no Mac or iPhone to test
them on. IpaEngine runs your decrypted `.ipa` on an Android phone, even an old one with little storage:
**no full iOS, no emulator, no app farm, no TestFlight.**

[iDroid](https://github.com/tiann/iDroid) runs all of iOS on Android: great for a whole iPhone, too much for one app.
IpaEngine runs only your app and the parts of iOS it needs:

- **Smaller download:** 1.5 GB, not 11 GB
- **Less space:** 3 GB free, not 50 GB. iOS itself takes 1.2 GB
- **Older processors:** Armv8.0, such as the Snapdragon 680, which iDroid does not support
- **Older kernels:** Linux 4.14, not 4.19
- **Faster start:** 7 seconds, not 55, on the same phone
- **Faster installs:** 2 to 4 seconds per app, not a minute

## What's different from iDroid

IpaEngine keeps iDroid's kernel, `ikernel`, and its GPU work, and changes what runs on top of them.

| | iDroid | IpaEngine |
| --- | --- | --- |
| **Download** | ~11 GB | 1.5 GB, then small parts when an app first uses them |
| **Storage** | 50 GB free | 1.2 GB with iOS installed, 1.5 GB with two apps, 1.8 GB with three apps and web pages |
| **iOS on the phone** | the whole system, unpacked before the first boot | only the parts iOS has used, fetched the first time it touches them |
| **What starts** | all of iOS | your app and the services it needs: about 30 processes with an app open, 34 with a web page |
| **Android's limit of 32 child processes** | lifted during setup | can stay on: on the S23 Ultra nothing closed with up to 40; the home screen warns, as other phones may be stricter |
| **Memory** | 6 GB of RAM, 8 GB recommended | 4 GB or more (4 GB is not tested yet) |
| **Time until the app starts** (iOS stopped) | 54.7 s, after SpringBoard | 7.1 s, with ipa-board |
| **Installing an app** (iOS running) | about a minute: iOS registers all of its apps again | 2 to 4 s: iOS registers only the new app |
| **Flutter apps** (Wonderous, scrolling) | 8 frames a second, in wide colour | 25 to 32, or 42 with Fast graphics |
| **Siri's speech models** | downloaded in the background (~700 MB) | never downloaded |
| **Languages** | all | English |
| **Opening an app** | from the Home Screen inside iOS | from an Android app list, or its own Android home-screen shortcut |
| **Processor** | Armv8.1 or newer (LSE atomics) | Armv8.0 or newer: the missing instructions are [done in software](docs/lse.md) |
| **Kernel** | Linux 4.19+ (without pointer authentication) | Linux 4.14+ (without pointer authentication) |

Download, storage and processes are measured on a Galaxy S23 Ultra after a new install; the storage is the size Android
shows, and grows a little as apps use new parts of iOS. Times and frames are measured on a Poco X3 NFC
(Snapdragon 732G, Adreno 618, Linux 4.14); on the S23 Ultra an app shows its first picture 4.8 s after iOS starts.
Install times are for apps of 0.2 to 60 MB, with iDroid's installer and with ours in the same iOS; just after iOS
starts, ours takes longer (16 to 40 s).

How each of these is done, with its numbers: [Optimizations](docs/optimizations.md).

## How IpaEngine works

```mermaid
flowchart LR
    A["Android app<br/>app list · installer · shortcuts"] --> B["ikernel<br/>iDroid's stand-in for XNU"]
    B --> C["ipa-board<br/>in SpringBoard's place"]
    C --> D["Your iOS app"]
    B -- "touches a missing part" --> E["Lazy store"]
    E -- "fetches it once, keeps it" --> F["iOS files<br/>on the phone"]
    F --> B
```

1. **Install a nearly empty iOS.** The app downloads only the parts that apps have been measured to use, straight from
   Apple's server. The rest of iOS is on the phone as holes in sparse files, or as names in a list. Other languages,
   Siri and other files that no app used are left out.
2. **Fetch on first use.** When iOS reads or maps a part that is not there yet, `ikernel` pauses that thread and the
   lazy store fetches the piece (16 KB to 256 KB, small files whole), writes it into the file, and iOS goes on. Each
   part is fetched once and kept. While iOS boots, a profile recorded from real runs is fetched in the background, so
   iOS rarely waits.
3. **Start only what is needed.** 36 of iOS's services are kept, and most of them start only when an app asks. Siri,
   widgets, wallpapers and the rest are off, and helpers that have nothing to do are ended.
4. **Open the app straight away.** `ipa-board`, a small system app of our own, takes SpringBoard's place. It gives your
   app its scene, its display and its touches, and opens it as soon as iOS is up. No Home Screen is built.
5. **Wrap it in Android.** The Android app lists your iOS apps, installs and uninstalls them, pins shortcuts, shows
   iOS's permission questions, and stops iOS.

The design notes behind each step are in [docs/lazy-store.md](docs/lazy-store.md),
[docs/ipa-board.md](docs/ipa-board.md) and [docs/fast-launch.md](docs/fast-launch.md).

## Features

- **A small download.** Tap **Download iOS**: the app gets only the parts it needs from Apple's server, 1.5 GB, with
  progress and Pause. No computer is needed.
- **Install an `.ipa`** with **Import IPA**, or share one to the app. A dialog shows each app's progress, and
  **Cancel** stops an install that iOS has not started yet.
- **Fast installation** (not in iDroid). A small library in the installer, `ipa-register`, registers only the app you
  import, so it is ready in seconds. If that fails, iOS registers every app, as iDroid does.
- **Faster Flutter apps** (not in iDroid). Flutter draws in normal colour in place of wide colour, 3 to 5 times faster
  on a Poco X3 NFC ([how](docs/optimizations.md#6-faster-graphics-in-flutter-apps)).
- **Web pages and web videos** inside apps. Their part of iOS, 76 MB, is fetched in the background when an app that
  uses web pages opens on Wi-Fi.
- **Quiet when idle.** With an app open and at rest, iOS uses about a tenth of one processor core on a Poco X3 NFC.
- **Older processors** (not in iDroid). iOS needs instructions that Armv8.0 processors, such as the Snapdragon 680, do
  not have. IpaEngine does them in software, for about 1 to 2% of the processor time while an app scrolls
  ([how](docs/lse.md)). Tested on one phone, a Huawei nova 9 SE.
- **Your iOS apps in an Android list.** Tap one to open it. Its menu pins it to the Android home screen or uninstalls
  it, data included.
- **The engine at a glance.** The home screen shows the memory, processor, processes and storage in use, and which app is
  running. You can close that app, or stop iOS. A small label over the app shows when iOS downloads files.
- **Home-screen shortcuts** open straight into the app.
- **Permission questions.** When an app asks for the camera or your photos, iOS's question shows as an Android dialog.
- **Android's back** goes back inside the iOS app first. From the app's first screen it brings you to your app list.
- **Stop iOS** from the home screen or the notification when you are done, to save battery and memory.
- **Settings:** light or dark theme, English or Arabic, sharp or fast graphics, battery optimization, stop iOS, and share logs.

## Requirements

| Requirement | Details |
| --- | --- |
| **Processor** | arm64: Armv8.0 or newer. Those without LSE atomics or FP16 are [new and tested on one phone](docs/lse.md). |
| **Kernel** | Linux 4.14+ without pointer authentication. With it, Linux 5.13+ or a kernel with PAC key control backported (as iDroid). |
| **Memory** | 4 GB RAM or more. Tested with 6 GB and 12 GB; 4 GB is not tested yet. |
| **Free storage** | 3 GB for the install, plus your apps |
| **GPU** | a GPU iDroid supports ([iDroid's KNOWN-ISSUES.md](https://github.com/tiann/iDroid/blob/main/KNOWN-ISSUES.md#gpu)). The Adreno 610 and 618 are tested; on the 610, choose Fast in Settings > Graphics for Flutter apps. |
| **Apps** | unencrypted `.ipa` files. App Store downloads are encrypted and will not run. |
| **Firmware** | iOS 27.2.1 for iPhone 14 (Apple's software, under Apple's license) |
| **Tested on** | Poco X3 NFC (Snapdragon 732G, Android 12, Linux 4.14), Galaxy S23 Ultra (Snapdragon 8 Gen 2, Android 17) and Huawei nova 9 SE (Snapdragon 680, Android 11, Linux 4.19) |

## Known issues

- Web videos do not play on the Huawei nova 9 SE: the player opens, then goes blank.
- A web page opened in an app's first half minute can stay blank while its files download. Open it again.
- The screen is at half brightness for about 8 seconds when iOS starts.
- iOS and its keyboard are in English only. Your app keeps its own languages.
- Not tested yet: taking a picture with the camera, a GPS position, in-app purchases, and phones with 4 GB of RAM.

Found another one? [Open an issue](https://github.com/wenli767/IpaEngine/issues).

## Structure

```
upstream/idroid/    iDroid v0.11.0, untouched (git submodule)
overlay/            IpaEngine's files, laid over iDroid at build time (overlay.lock pins what they replace)
  app/              the Android app: app list, installer, settings, lazy store client
  kernel/           ikernel: faults and reads that wait for the lazy store, older processors
  guest/board/      ipa-board, the system app in SpringBoard's place
  guest/applaunch/  ipa-launch, the fallback for a build without ipa-board
  guest/installer/  ipa-register, which registers one app after an import
  tools/fwprep/     firmware preparation: the store, IPSW ranges, Siri and app-mode jobs
tools/              build (overlay/, apk-builder/), slim iOS (slim/), measurements (measure/), phone/, brand/
docs/               design notes
```

Every file is described in [docs/structure.md](docs/structure.md).

## Building

Local builds below use a separate package and data directory. See [release verification](docs/overlay.md#publishing-a-release) for standalone signing.

In Git Bash, with Docker:

```
git clone https://github.com/wenli767/IpaEngine.git
cd IpaEngine
git submodule update --init
docker build -t ipa-apk-builder tools/apk-builder
sh tools/overlay/prebuilt.sh path/to/iDroid-v0.11.0.apk
APP_ID=dev.wenli767.ipaengine.local APP_NAME="IPAEngine Local" sh tools/overlay/build.sh
```

`prebuilt.sh` takes the Mac-built and GPU parts from the APK of the pinned iDroid release, which you download from
iDroid's GitHub releases page. `build.sh` builds `out/ipa-engine.apk`. Install it, open
it and tap **Download iOS**.

## Documentation

| Document | What it covers |
| --- | --- |
| [Fork investigation index](docs/investigation/INDEX.md) | S20 findings, experiment results, build identity and diagnostics by symptom |
| [docs/structure.md](docs/structure.md) | every folder and file, and where to change what |
| [docs/optimizations.md](docs/optimizations.md) | what is smaller and faster than iDroid, how, and by how much |
| [docs/lse.md](docs/lse.md) | older processors (Armv8.0): how their missing instructions run, tests and speed |
| [docs/building.md](docs/building.md) | building the APK, app mode, `fwprep ranges` |
| [docs/github-hosted-android-testing.md](docs/github-hosted-android-testing.md) | GitHub Actions ARM64 Android test harness: preserved `/data`, updates, evidence, and limitations |
| [docs/slim-ios.md](docs/slim-ios.md) | for developers: making a slim iOS on your computer and putting it on the phone |
| [docs/overlay.md](docs/overlay.md) | how the overlay sits on iDroid, every override, moving to a new iDroid release |
| [docs/lazy-store.md](docs/lazy-store.md) | fetching iOS on first use: faults, reads, the store, profiles |
| [docs/ipa-board.md](docs/ipa-board.md) | the system app in SpringBoard's place |
| [docs/fast-launch.md](docs/fast-launch.md) | measuring and cutting the time until the app starts |

## Credits and license

IpaEngine is based on [iDroid](https://github.com/tiann/iDroid) by tiann and contributors, and like iDroid it is free
software under the GNU GPL, version 3 or later ([LICENSE](LICENSE)). It is not made or endorsed by the
iDroid project, Apple or Google.

The logo's Android robot is reproduced or modified from work created and shared by Google and used according to terms
described in the [Creative Commons 3.0 Attribution License](https://creativecommons.org/licenses/by/3.0/).

IpaEngine contains no Apple software. iOS, iPhone and TestFlight are trademarks of Apple Inc.; Android is a trademark of
Google LLC.
