# What IpaEngine makes smaller and faster

What changes from iDroid to IpaEngine, how each part works, and what it saves. Where the files
are: [structure.md](structure.md).

Unless a line says otherwise, numbers are from the Poco X3 NFC (Snapdragon 732G, Linux 4.14,
Android 12) with iOS 27.2.1, December 2026.

| | iDroid | IpaEngine |
|---|---|---|
| Download | about 11 GB | 1.47 GB (Galaxy S23 Ultra) |
| Storage | 50 GB free | 1.2 GB with iOS installed, 1.5 GB with two apps (Galaxy S23 Ultra) |
| Installing an app, iOS running | about a minute | 2 to 4 s |
| iOS stopped, until the app starts | 54.7 s | 20.5 s |
| Wonderous, a Flutter app, scrolling | 8 frames a second | 25 to 32 |
| Kernel, without pointer authentication | Linux 4.19 | Linux 4.14 |

## 1. Storage: from 50 GB to 1.2 GB

iOS's files are 22.8 GB. Booting to the Home Screen and running one app read 2.3 GB of them
(`tools/measure/pages.md`, Galaxy S23 Ultra). The phone keeps that part only:

| Step | iOS's data on the phone |
|---|---|
| All of iOS | 22.8 GB |
| The parts measured on the S23 Ultra (`slim pack`) | about 6.5 GB |
| The parts one app needs in app mode | 4.06 GB |

With the lazy store (section 2) nothing has to be measured first. All the app's data after a
fresh install and the first launch of a small SwiftUI app:

| Step | The app's data |
|---|---|
| Prefetch only the pages iOS used (`recipes/app.profile`) | 2.69 GB |
| Leave out other languages (`slim pack -langs en`) | 2.06 GB |

- **Holes.** Every folder and file is there, but missing parts are holes in sparse files, which
  take no space.
- **English only.** Other languages' `.lproj` folders are left out: 209,708 entries. On f2fs an
  empty folder takes 4 KB.
- **No Siri speech models.** The service that asks for them is off, and the boot job deletes any
  that are there: about 700 MB (`siri.go`).
- **No iOS logs on disk.** `Kernel.java` turns them off and deletes old ones before each boot.

The phone's use grows as apps touch new parts of iOS.

### What the files themselves take

On f2fs every file and folder takes 4 KB for its inode, an empty one too. `du` and Android's app
size leave this out: 20,000 empty files took 82 MB of the Poco's storage, and `du` said 1 MB. The
sizes above leave it out as well. All of iOS on the Poco, with three apps installed
(22 December 2026):

| Part | Size |
|---|---|
| The dyld cache | 0.98 GB |
| Other system files and folders | 0.94 GB |
| `private/var`: the apps, iOS's databases and caches | 0.50 GB |
| Inodes of 306,279 files and folders | 1.25 GB |
| **All** | **3.67 GB** |

230,211 system files and 48,786 folders have never been used by anything: 1.32 GB, 0.58 GB of it
Siri's. With 229,429 of the files moved away, iOS started and three apps opened: SwiftUI, Compose
and Flutter.

**Left out: Siri's files and other unneeded ones** (`slim pack -skip recipes/unused.txt`). Siri,
legal documents, home automation, Watch faces, Memoji, Apple Intelligence and iWork import: 171,073
files and folders that nothing used. Deleting them freed 718 MB on the Poco, from 3.67 to 2.95 GB,
and the package went from 410 to 158 MB. Siri's 302 parts are out of `recipes/app.profile` as well.

**Listed, not made: the other unused files** (`slim pack -names`). Another 113,119 files, links and
folders are names in a 0.9 MB list. The store makes each one when iOS first looks for it, so an app
that needs one still finds it. The package goes from 158 to 27 MB.

On the Poco, `slim thin` turned 100,719 entries into names in 29 seconds. iOS and three apps
(SwiftUI, Compose and Flutter) made 5,967 of them again. That leaves 380 MB saved, and iOS with the
three apps takes about 2.5 GB, inodes included. TestIosBuid drew after 58 seconds at the first start,
which made most of the entries, and after 47 at a later one; before, it took 50. Each is one run.

### A new install from Apple's files

All the app's data on a Galaxy S23 Ultra (23 December 2026), as Android shows it:

| When | Size |
|---|---|
| iOS is installed, not started yet | 1.17 GB |
| After the first start, with one small app | 1.35 GB |
| With three small apps (SwiftUI, UIKit and Flutter) | 1.48 GB |

Android leaves out the inodes of the 61,443 files and folders, about 0.2 GB more.

`recipes/app.profile` lists what the install downloads: what iOS used from the install to three apps,
1.03 GB of files.

The same phone, installed again with the app's button and no computer:

| Step | Measured |
|---|---|
| Download from Apple, over Wi-Fi | 1,465.5 MB in 8 min 52 s, no part twice |
| iOS is installed, not started yet | 1.16 GB |
| First import, iOS's first start included | 43 s |
| Fetched while the first app opened | about 8 MB |
| With Shot Caller (camera) and Wonderous, after using them | 1.49 GB |

## 2. Streamed firmware: the lazy store

iOS starts almost empty (14.2 MB of data) and gets each part the first time it is used.

1. iOS touches a missing part. `ikernel` stops that thread (`kernel/lazy.cpp`).
2. It asks the store, `fwprep store`, over a socket (`store.go`).
3. The store fetches the piece, rewrites code for the phone's processor, and writes it into the
   file.
4. The thread goes on. The part stays on the phone.

| What | Piece |
|---|---|
| Files up to 1 MB | whole |
| Reads of larger files | 256 KB |
| Mapped files | 64 KB |
| The dyld cache (iOS's libraries) | 16 KB |

**Prefetch.** A profile lists the parts that real runs used. The store fetches them in the
background while iOS boots, four 1 MB pieces at a time, and one at a time while iOS is waiting for
a part. With the first profile, the first boot to the Home Screen went from about 8 minutes to
about 4.

**Recording.** Profiles are recorded by page: only what iOS used, not what was fetched. That took
the profile from 2.17 GB to 1.11 GB.

**Source.** The parts come from Apple's server. A developer can serve them from a computer over
USB instead (`slim serve`).

Details: [lazy-store.md](lazy-store.md).

## 3. Registration: installing in seconds

After each install, iDroid's installer has iOS register all of its apps again, the built-in ones
included. `ipa-register`, a small library in the installer, registers only the new app.

| When | Registering |
|---|---|
| iDroid's way | 55 to 87 s |
| iOS has settled | 1.2 to 2.5 s |
| Just after iOS starts | 13 to 25 s |

- If registering the one app fails, every app is registered, as in iDroid.
- After an uninstall, iOS still rebuilds the whole list, in the background (75 to 90 s). An
  install during that time waits for it: 92 s was measured.

Code: `overlay/guest/installer/ipa-register.c`, linked by `scripts/build-register.sh`.

## 4. Starting: no Home Screen

SpringBoard spends about 50 s building a Home Screen before it opens an app. `ipa-board`, a small
system app, takes its place: it gives the app a scene, a display and touches.

| Point | SpringBoard | ipa-board |
|---|---|---|
| The app starts | 54.7 s | 20.5 s |
| Its first picture | 56.1 s | 24.9 s |

These were measured on 19 December 2026, on the Poco X3 NFC. On 24 December, with the changes below, two
starts there took 7.1 s from the tap to the first picture of a Compose app.

- **Only the services an app uses.** App mode keeps 36 of iOS's services (`ipaBoardJobs` in
  `board.go`), and most of those start only when an app asks for them. On the Galaxy S23 Ultra
  (23 December 2026):

  | | Before | Now |
  |---|---|---|
  | Child processes just after an app opens | about 127 | 27 to 28 |
  | iOS's start to the app's first picture | 21.4 s | 4.8 s |

  Android 12 on allows 32 child processes. With sound, networking and the installer started as
  well there were up to 37, so an app can still pass 32: the home screen says so while
  Android's limit is on. `IdleHelpers` ends eight helpers once they are idle: on the S23
  25 processes stay with an app open, and 28 for half a minute after an import.

  `ipa-board` holds the names of four services that are off (`ipaBoardHeld`), and answers for `com.apple.geod`.
  Without them, the services that use them look them up again without end. On the Poco X3 NFC with a Compose
  app open (24 December 2026):

  | Processor cores used | Names missing | Names held |
  |---|---|---|
  | `launchd` | 1.3 | 0.01 |
  | `backboardd` | 0.95 | 0 |
  | `locationd` | 0.65 | 0.02 to 0.04 |

  `locationd` then finishes its start, and answers apps that ask for the location. Its start brings five more
  processes: 30 stay with an app open, 34 with a web page, and up to 40 while a web video plays. With Android's
  limit of 32 on, the S23 closed none of them, also not in three minutes in the background.

  iOS tests its cryptography at each start (`cc_fips_test`), and `launchd` waits for it. ikernel
  (`kernel/crypto_check.cpp`) lets the whole test run until it has passed with this version of the
  app, this iOS and this processor. Later starts run it with its own option `--disable`, which skips
  the tests: 0.3 s, not 6.3, on the Huawei nova 9 SE, and 0.2 s, not 1.2, on the Poco X3 NFC. From off
  to an app's first picture took 16.5 s on the Huawei with the whole test and 10.1 s without; 10.0 s and
  7.1 s on the Poco (24 December 2026). A test that fails is not remembered. The result is in `/private/var/idroid/crypto-check`.

  One more service, `com.apple.mobilegestalt.xpc`, runs only when its saved file is missing: on the
  first start, after an iOS update and after a change of Settings > Graphics. The file tells apps
  the screen's scale, which sets the size of everything they draw. That start takes about 5 s longer
  (24 s, not 19, on the Huawei nova 9 SE).
- **Switching apps.** `ipa-board` ends one app and opens the next while iOS keeps running: usually
  2 to 3 s, instead of about 50 s when iOS restarted.
- **A lost connection does not close the app.** When a part of iOS cannot be fetched, the app waits for
  the connection, for up to 5 minutes, and a dialog says so. Tested on a computer only.
- **Closed apps come back.** An app that ends by itself is opened again, up to 5 short runs in a row.
  After that, a tap on it opens it.

Details: [ipa-board.md](ipa-board.md), [fast-launch.md](fast-launch.md).

## 5. Older phones

IpaEngine runs one iOS version, 27.2.1 for iPhone 14. Older Android phones are what it adds:

- **Linux 4.14**, on phones without pointer authentication (`Setup.java`). iDroid asks for 4.19.
- **The lazy store needs no new kernel features:** it uses memory protection and signals, not
  `userfaultfd`.
- **Shorter screens.** In app mode iOS uses the space between Android's bars, down to 16:9
  (`PhoneDisplay.java`, `identity.cpp`).
- **Less storage**, from sections 1 and 2.

The Adreno 618 works through a GPU patch that has been in iDroid since v0.11.0.

**Memory:** 4 GB of RAM or more. Phones with 4 GB are not tested yet. What the engine used on a Galaxy
S23 Ultra, as its home screen shows it:

| | Memory | Processes |
|---|---|---|
| iOS runs, no app open | 0.75 GB | 29 |
| Wonderous open, a big Flutter app | 1.9 GB | 27 |

## 6. Faster graphics in Flutter apps

By default, Flutter draws in wide colour on an iPhone whose screen has it. Each pixel then takes 8 bytes
in place of 4, and Flutter keeps 4 samples of each pixel to smooth edges. Every frame moves twice
the memory, and a phone with a small GPU spends its time on that: with Wonderous open, the Poco's
Adreno 618 was busy 59 of 60 seconds. The colours are not seen, as iOS's screen in IpaEngine has 8
bits a colour.

IpaEngine makes Flutter draw in normal, 8-bit colour:

1. As it starts, Flutter's engine asks `NSBundle` for the key `FLTEnableWideGamut` of the app's
   `Info.plist`. Without the key, it uses wide colour.
2. `ipa-back.dylib`, which ikernel loads into each app before the app's own code, answers that
   question with `false` (`infoValue` in `guest/board/ipa-back.c`).
3. An app that sets the key itself gets its own value.

It applies to apps that are already installed, and the app's files stay as they are. Other apps are
drawn as before.

**Settings > Graphics** sets the scale iOS draws every app at:

| | Scale | Pixels |
|---|---|---|
| Sharp (the default) | 3x | all |
| Fast | 2x | 4/9 |

The choice is saved at once and applies the next time iOS starts. The layout stays the same.

Wonderous (Flutter) on the Poco, in frames a second:

| | Wide colour, 3x | Normal colour, 3x | Normal colour, 2x |
|---|---|---|---|
| Swiping the home screen | 4 | 18 to 23 | 39 |
| Scrolling an article | 8 | 25 to 32 | 42 |

To measure it, read the lines `frames to the app` in `files/gpu-host.log` while swiping. The first
seconds after iOS starts are slower and do not count.

## 7. Other changes

| Change | Where |
|---|---|
| The app list, import with progress and Cancel, uninstall | `HomeActivity`, `InstallDialog`, `IpaApps` |
| What the engine uses, closing an app, Stop | `HomeActivity`, `EngineUsage`, `StopRuntime` |
| iOS downloaded from Apple by the app, with progress and Pause | `IosDownloadService`, `IpaSetupActivity` |
| iOS's permission questions as Android dialogs | `AskDialog`, `ipa-board` |
| The camera for the app on the screen | `ipa-board` (`publishLayout`) |
| Shortcuts that open the app directly; they turn grey after an uninstall | `OpenActivity`, `IpaApps` |
| A start screen with the app's icon and the fetch's progress | `StartScreen` |
| Android's bars and back gesture stay | `MainActivity`, `Device` |
| Stop iOS from the notification | `BackgroundService`, `StopRuntime` |
| A connection iOS resets no longer crashes the app | `SocketInput` |
| Updates come from IpaEngine's releases | `UpdateSite` |

## Tried and dropped

| Idea | Result |
|---|---|
| Keep whole libraries of the dyld cache | 4.32 GB, more than by pages (4.06 GB), and libraries loaded while running were missing |
| ClarityBoard, Apple's simpler Home Screen | Took as long as SpringBoard and never opened the app |
| Hide the XPC services `backboardd` starts (`com.apple.datamigrator`, `UserFontManager` and others) | iOS waited for them and no app opened |
| Turn off `logd_helper` alone | `logd` ended and started again without end; both are off now |
| Turn off `geod` or `sleepd` | Other services kept asking for them and used the processor all the time. `geod` is off now, and `ipa-board` answers in its place; `sleepd` is off with the services that ask for it |

## What is next

1. Check a camera picture, and web pages with Android's limit on on phones other than the S23.
2. Fewer processes while the keyboard is open: 34 were counted just after it opened.
3. Test a phone with 4 GB of RAM.
4. Newer GPU translation (`metal2vulkan`).
