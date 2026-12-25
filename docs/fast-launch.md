# Fast launch: from OS emulator to IPA container

The plan for faster starts, and what is done of it. The numbers are collected in
[optimizations.md](optimizations.md#4-starting-no-home-screen).

Goal: tapping an app opens it in seconds. iOS runs only what that app uses: no Home Screen, no
widgets, no system apps, no setup.

| Start | At first (Poco X3 NFC) | Now | Target |
|---|---|---|---|
| iOS runs, another app is open | about 50 s, iOS restarted | 2 to 3 s (Poco) | under 1 s |
| iOS stopped, until the app's first picture | 56.1 s | 24.9 s (Poco), 4.8 s (Galaxy S23 Ultra) | under 15 s |
| First start after installing iOS | about 4 min | 43 s, with an import (Galaxy S23 Ultra) | under 1 min |

## What a start did with SpringBoard

On a warm start in app mode, launchd started 159 programs, and the app was number 156. Before it
came SpringBoard's Home Screen and its helpers (PosterBoard, WidgetRenderer, iconservicesagent,
Spotlight), the setup daemon `budd`, iCloud and account daemons (cloudd, akd, amsaccountsd),
Find My, Siri and intelligence daemons, media, location and telephony services. `ipa-launch`
started at 10 s, then waited until SpringBoard and the app database were ready.

Most of these were jobs that launchd starts at boot or keeps alive, not on demand. Each one is a
process: ikernel's exec, dyld, the cache's faults, and its own start-up work, all competing for
the same cores as the app.

## The container

A container is the app plus the services it really reaches, started in the order it reaches
them. Everything else is off, or left to start on demand.

### 1. Measure (done)

- ikernel `--log time` (`kernel/timeline.h`): a millisecond line for each exec, exit, XPC
  message to launchd naming a service, first message from one process to another's service
  port (a port launchd handed to a job at check-in), and display swaps.
- `tools/measure/timeline.py LOG -app NAME [-o closure.json]`: when the system and the app
  came up, the programs started before the app, and the app's **service closure**.
- First result (`tools/measure/timeline-1.md`): the app starts at 54.7 s and shows its first
  picture 1.4 s later. The 50 s before are SpringBoard building its Home Screen before it
  handles the open that ipa-launch asked for at 6.3 s. The app talks to 9 services directly.

### 2. Keep it warm (done)

iOS keeps running in the background. A tap on the open app only brings it forward, and a tap on
another one switches to it. Android may kill iOS under memory pressure; then it is a cold start.

### 3. Start only the closure (done: `ipaBoardJobs` in `overlay/tools/fwprep/board.go`)

`fwprep job` (the single source of truth for `launchd.plist`) keeps the 36 services on the list and
turns every other job off. Earlier trims removed 19 daemons from a list of known ones; the list
has the needed ones instead. A job an app reaches that is off shows in the lookup log, and can be
added.

### 4. A scene host of our own (done: `ipa-board`)

One process gives the app its scene, display and touches. SpringBoard and what depends on it are
out of the start ([ipa-board.md](ipa-board.md)).

### 5. No system apps (not done)

The first start registers 49 system apps (installd, lsd, the data migrator). A container
registers the app alone: the Data volume is made with no system apps in the app database, and
their folders stay holes the store never fetches. This also takes most of the first start's
own work, after the prefetch.

### 6. Each process cheaper (not done)

With fewer processes this matters less, but a start still runs 20 or more:

- exec: the cache is reused (`shared cache reused`); measure what is left (seccomp set-up,
  arena attach, dyld's start).
- dyld: closures and prebuilt loaders kept valid (the store keeps file times; keep it so).
- faults: after the first start every piece is on the phone; a fault is a socket round trip
  to the store. Map whole present files without the store, and skip the store when a file has
  no holes left.

## What is left

Steps 5 and 6. Each is measured against step 1's timeline on the Poco and the S23 Ultra.
