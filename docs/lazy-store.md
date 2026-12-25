# Lazy store

iOS's files on the phone start incomplete. A part that is missing is fetched the first time iOS touches it, written into the file, and kept. Nothing reads as zeros any more: a missing part waits for its fetch instead.

## Missing means a hole

The root is unpacked from a slim archive, so a file's missing parts are holes (sparse ranges). After install iOS writes only under `private/var` (the Data volume), which the lazy store leaves alone; everywhere else a hole is a part not fetched yet. `lseek(SEEK_HOLE/SEEK_DATA)` finds them; no index is kept on the phone.

A real run of zeros that is a hole is fetched once and written as zeros.

## Lazy names

Files, links and folders with no data yet need not be on the phone at all, not even empty: on f2fs each takes 4 KB. `files/root.names.gz` lists them with their type, mode, time, size and link target.

- `slim pack -names` leaves them out of the package and puts the list in it. `slim thin -C files`, on the phone, does the same to a root already installed.
- At its first start with a list, the store makes `files/root.names.idx`: a hash table of the listed paths and of the folders they are in. Every ikernel process maps it, so a path that does not exist is told from one not made yet without a request (`overlay/kernel/names.cpp`).
- When iOS looks for a listed path, ikernel asks the store for it and looks again (`path::resolve`). Before iOS reads a folder, the store makes all that is listed in it, one level deep.
- The store makes a file with its size, mode and time: one hole, fetched as any other. The folder keeps its own time.
- The table remembers what was made: a file iOS deletes does not come back.
- `files/store-names.log` has a line for each request: time in ms, `name` or `list`, path, entries made.

Only entries under `System/Library`, `Library` and `usr` are listed. Folders that `fwprep` or the app read or move by themselves stay (`nameKeeps` in `tools/slim/names.go`).

A root with a list needs the store at every boot. With the network off, the store still makes names.

## Parts

```
 iOS process (ikernel)                      store (fwprep store)           source
 ─────────────────────                      ────────────────────           ──────
 dyld cache: holes mapped PROT_NONE
   SIGSEGV in a hole ──── need(file, off) ──▶ fetch the piece ─────────────▶ step 1: the PC (adb reverse)
   wait on the socket                         rewrite code for this CPU      step 2: Apple's IPSW
   ◀──────────── done ──────────────────────  pwrite into the file
   mmap the piece over the hole, go on        reply to every waiter
 other files up to 1 MiB: open() of a file with holes
   ──── need(file, whole) ──▶ … ◀── done; open goes on
 larger files: a read (256 KB pieces), or a fault in a mapping of the file (64 KB)
   ──── need(file, piece) ──▶ … ◀── done; read or access goes on
```

### ikernel (`kernel/lazy.cpp`)

On when `store.sock` (beside the root) answers at boot; otherwise nothing changes.

- **Dyld cache.** `map_cache_file` (`kernel/loader.cpp`) maps each file's data runs as now and its holes `PROT_NONE`; a fault fetches its 16 KB page, the unit profiles record. The layout is found once and inherited across fork like the rest of the cache layout.
- **Fault.** A new step in the SIGSEGV chain (`kernel/signals.cpp`, next to `memobj::on_remote_fault`): an address in a `PROT_NONE` cache piece sends `need` to the store over `files/store.sock` and blocks on the reply. It then maps the piece from the file (`MAP_PRIVATE | MAP_FIXED`, the mapping's own protection) and returns, so the instruction runs again. A process whose piece another process already fetched finds data there and only maps it.
- **Other files.** A file of up to 1 MiB with a hole is fetched whole when it is opened (`lazy::opened` in `do_open` and open by ID). A larger one comes in pieces:
  - `read`, `readv`, `pread`, `preadv` fetch the 256 KB pieces they cover first (`lazy::before_read`). A file with all its blocks costs one `fstat`.
  - A mapping of it (`do_mmap`) gets its holes `PROT_NONE`, as the cache does, and a fault fetches the 64 KB piece (`lazy::map_file`). An executable mapping is fetched first, as the TSD rewrite reads all of it.
  - Executables the loader maps (`map_macho`): the header and load commands first, then each segment is mapped with its holes `PROT_NONE` (`lazy::map_code`). The TSD rewrite runs on the parts already there, and on each piece as it comes. dyld comes whole: its svc sites are patched at load.
  - Code signatures (`codesign.cpp`): the header, load commands and the signature blob only (`lazy::complete_signature`); a universal binary whole.
  - Whole, whatever the size: file copies.
  - Not fetched: `aio_read`.
- **Mappings.** Every mapping kept track of (the cache's and other files') is in a table by address, with a state byte a page from a shared pool. `munmap` and a mapping over one take its range out (`lazy::forget`); a new process image keeps only the cache's (`lazy::drop_files`). The fault handler reads the table without a lock (a sequence count), and maps a fetched piece only if the mapping is still there.
- **System calls.** A buffer in a cache hole passed to a system call gives `EFAULT`, not SIGSEGV. A BSD call that fails with `EFAULT` fetches the pieces its arguments point into (a pointer's length taken from the next argument) and goes again (`lazy::fill_args`, `trap.cpp`). `copy_in`, `read_guest_bytes` (Mach messages, `vm_read`) and `memobj::prepare_write` fetch before they fail. A string longer than its piece, or a buffer whose length is not the next argument, can still fail.
- **Re-entry.** A fault in a thread that is fetching (from a signal handler) is not fetched: it would wait for itself.
- **Protection.** After the guest's `mprotect` or `mach_vm_protect`, holes in the range go back to `PROT_NONE` and remember the new protection. Between the two calls another thread could read zeros from a hole there.
- **Pausing a waiting thread.** A fault's wait for the store counts as a system call (`fetch_fault` in `signals.cpp`): `thread_suspend` returns at once, and the thread stops when its piece is there, until it is resumed. WebKit's allocator pauses threads this way.
- **One fetch at a time** in a process; a second thread at the same piece waits and finds it mapped. A forked child starts unlocked.
- Each fetch is logged with `--log load`: file, offset, length, time.

### Protocol

One request a connection on `store.sock`:

```
need OFFSET LENGTH HOSTPATH\n
name HOSTPATH\n
list HOSTPATH\n
```

Decimal numbers; `HOSTPATH` is the file's path on the phone. The store answers `ok\n` once the file has data in that range, or `err ERRNO\n`. A piece is 64 KB of the file (16 KB in the dyld cache), cut to its mapping; a whole file is `need 0 SIZE PATH`. `name` makes one listed entry, `list` all of a folder's; a path not listed is `err 2`.

### Store (`fwprep store`, `overlay/tools/fwprep/store.go`)

A host process the app starts before iOS boots (`LazyStore.java`, called first in `GuestFiles.install`) when `files/store.source` holds the source's address. It listens on `files/store.sock`, writes what it prints to `files/store.log`, and its fetches to `files/store-fetch.log` (a line each: time in ms, archive name, offset, length asked, bytes fetched, ms).

- One fetch per piece: requests for a piece already in flight wait for it.
- **Code rewrite.** A piece of the cache's code gets the same rewrite as `fwprep cache -cpu-only` (`rewriteCode` in `overlay/tools/fwprep/cache.go`): the instruction sections of the images in an executable mapping, or the stubs of one with no image. The cache's mappings, image list and paths come from the phone's files (the boot set); an image's sections from its load commands, read from the source. `emptySlotCheckAt` reads the words it needs beyond the piece from the source.
- **Write.** `pwrite` into the root's file, then reply.
- **Log.** Every fetch is logged (file, offset, length, time): this is the exact list of what apps use, with no read-ahead.

### Sources

1. **The PC (development).** `slim serve` answers HTTP range requests (`GET /root/PATH`) for the full root's files from `ios-27.2.1-iPhone14,7-system.tar` and its index (`.index.json`, written by `tools/slim/index.py`). The phone reaches it through `adb reverse tcp:47124 tcp:47124`.
2. **Apple.** Byte-range requests to the IPSW on Apple's servers, decrypted (AEA) and read through the disk image and APFS, as `fwprep ranges` already maps them (`tools/fwprep/ranges.go`, `localipsw.go`, `udif.go`, `aea/`). A piece of the dyld cache is then prepared as it arrives: the slide, `rewriteTpidrro` and the processor rewrite.

### Fetching from Apple

The store reads from the IPSW (`ipswsource.go`, `ipswfile.go`). Tested on a Galaxy S23 Ultra, straight from Apple.

The images in the IPSW are encrypted in segments of 1 MiB, compressed one by one. A segment is the least that can be downloaded: a piece of 64 KB costs its whole segment, about 0.4 MB in the dyld cache's image and 0.8 to 0.9 MB in the system's, on average.

- **Index.** `fwprep index` reads the images' file systems once, on a computer, and writes where each file's contents are: names, sizes, modes and offsets, no contents. A phone with the index makes the empty root by itself and fetches any piece directly. Without it every phone would download the file-system metadata first.
- **Segments in order.** The prefetch takes the profile by segment, not by file: each segment is downloaded once, and every wanted piece in it is written at the same time.
- **Segment cache.** Downloaded segments stay on the phone in `ios.ipsw`, a file with holes, still compressed, up to `-keep` MB (64); the ones not used for the longest time go first. An install keeps the segments its download still needs beyond that, so each is downloaded once. The images' own tables (1.1 MB, about 90 requests) always stay, so a later start needs no network. A segment that was damaged is downloaded again.
- **No connection.** The store tries a request of iOS again every few seconds until the download works, for as long as ikernel waits (5 minutes). The app shows that the server cannot be reached meanwhile. An install does not wait: it stops with the error.
- **Preparation.** A piece of the dyld cache comes as Apple made it: the store slides its 16 KB pages, then applies `rewriteTpidrro` and the processor rewrite. `fwprep job` makes the code patches, as with the PC source.
- **Metered networks.** The setup screen asks once more before it downloads on one.

| Download | Size |
|---|---|
| Everything, as iDroid does | 10.8 GB |
| Making the index, once, on a computer | 0.24 GB (measured) |
| Installing on a phone, with `app.profile` | 1.47 GB (measured): 1.38 GB for the profile, the rest for the preparation |
| Opening the first app after it | about 8 MB (measured) |

`app.profile` wants 1.03 GB. It lies in 2,023 segments of the dyld cache's image (0.76 GB) and 834 of the system's (0.62 GB). The processor rewrite reads the headers of the libraries it changes, which adds 98 segments (0.04 GB).

The store takes the IPSW with `-source ipsw` (Apple's server) or `-source "ipsw URL"` (the mirror). Beside the root it needs the index, as `ios.index.gz`.

`fwprep plan -index INDEX -cache FILE PROFILE...` says how much a profile downloads. It writes to FILE and its list of ranges: do not give it the mirror's.

The index of iOS 27.2.1 has 259,842 folders, 2,749 links and 262,414 file names, in 4.6 MB. 174,131 of its files, those whose contents came with the metadata, were read through it and are the same as in the archive from a phone. They are mostly small ones, stored in their attribute (type 9) or not compressed; type 4 was compared on 272 files, and type 14 only on made-up ones.

#### Installing from Apple

`IpaSetupActivity` offers the download when iOS is missing: it shows the size, and nothing is fetched before the tap. `IosDownloadService` then runs `fwprep net-install` with a notification. Pause ends it; it goes on from there the next time.

    fwprep net-install -root files/root -ikernel PATH [-source "ipsw [URL]"]

It works in `files/root.new` and prints its steps:

1. `tables`: the images' keys and tables (1.1 MB).
2. `files`: makes the root from `ios.index.gz`. A file has its size and no contents. An entry that nothing needs yet goes to `root.names.gz` ([lazy names](#lazy-names)). 17,609 entries are made, in about 3 seconds on a computer.
3. `prepare`: downloads the files `fwprep` reads itself, the dyld cache's headers and what `newfs_apfs` uses (136 MB on the S23), then makes the cache's code patches, the IOKit registry and the Data volume.
4. `download`: the profile, `store.prefetch`. Then `root.new` becomes `root`.

A stop in step 2 or 3 starts the root over; what was downloaded stays in `ios.ipsw` up to its limit. A stop in step 4 loses nothing, and the progress goes on from where it was (`net-install.total` keeps the whole size).

The APK has the index and the profile in `assets/ios/`: names, sizes and places, no contents. The index is in `overlay/app/ios/index.gz` (1.6 MB): English only, without the files in `tools/slim/recipes/unused.txt`. To make it again from the full one:

    fwprep index -from FULL.index.gz -langs en -skip tools/slim/recipes/unused.txt -o overlay/app/ios/index.gz

Checked on a computer: the root has every entry of the package that runs on the Poco, apart from what the app and iOS make themselves. With the archive as the source, the preparation and `fwprep job`, `registry`, `locale` and `wifi` read no file with missing parts.

#### Testing without downloading twice

`slim mirror` stands between the phone and Apple. It keeps every range it downloads in one file on the computer and answers from it, and never downloads more than `-limit`, counted over all runs:

```
tools/slim/slim.exe mirror -url IPSW_URL -cache ios/ios.ipsw -limit 700
```

With `-limit 0` it downloads nothing and serves only what it has.

## Boot set

What is unpacked at install, before any fetch, and must never be fetched:

- `fwprep data` and boot: `/usr/lib/dyld`, `newfs_apfs` and what they read (`tools/slim/recipes/app2-install.json`).
- In the dyld cache: every header and load-command page; the cache's own tables; the libraries that ikernel patches at map time (`patch_shared_cache_fast_svc`: libsystem_kernel, the cache's dyld, IOKit, libsystem_malloc, libdispatch, libsystem_pthread) and the pages that `idroid-cpu`, `idroid-cpu-apps` and `idroid-restore*` patch.
- The store's own needs: the cache headers, for the rewrite.

`tools/slim/boot_set.py` lists it (`tools/slim/recipes/boot.json`: 3.3 MB of the cache, 21 other files), and `slim pack` builds the root from it; prefetch profiles add to it:

```
python tools/slim/boot_set.py ios/ios-27.2.1-iPhone14,7-system.tar --loader overlay/kernel/loader.cpp --files tools/slim/recipes/app2-install.json -o tools/slim/recipes/boot.json
tools/slim/slim.exe pack -tar ios/ios-27.2.1-iPhone14,7-system.tar -pages tools/slim/recipes/boot.json -block 64K -small 0 -o ios/ios-boot.tar
tools/slim/slim.exe pack -tar ios/ios-27.2.1-iPhone14,7-system.tar -pages tools/slim/recipes/boot.json -block 64K -small 0 -langs en -o ios/ios-boot-en.tar
```

The root holds 14.2 MB of data; the tar is 535 MB, nearly all of it the headers of 245,299 folders and 256,404 files. `ios-boot-en.tar` (`-langs en`, other languages' `.lproj` folders left out) is 410 MB, with 52,939 folders and 239,056 files; with `-skip tools/slim/recipes/unused.txt` too, 158 MB, 42,999 folders and 77,925 files; with `-names` too, 27 MB: 10,551 entries, and 113,119 in the list. On f2fs each file and folder takes at least 4 KB.

## Prefetch profiles

The store's log from a run of an app is a profile: the pieces it needed. One profile per kind of app (Swift/UIKit, SwiftUI, Flutter, React Native, KMP). After install, the store fetches the profile's pieces in the background, many at a time, so a first launch rarely waits.

Record mode records what iOS used, not what was fetched. With an empty file `files/store.record`, ikernel covers every page of the root's files and the dyld cache, whether it is there or not. It logs the first use of each 16 KB page, by any process, to `files/store-use.log`; `files/store-use.table` keeps each page logged once. The log has the fetch log's columns, so `slim profile -o app.profile store-use.log` turns it into a profile. Prefetch can stay on while recording: pieces fetched ahead and never used stay out of the log.

`recipes/app.profile` is recorded this way on a Galaxy S23 Ultra, from the install of a new iOS and its first start to three apps: CountriesSwiftUI (SwiftUI), Wonderous (Flutter) and ExampleMVVM (UIKit, with the keyboard). They used 13,839 runs of pages, 0.69 GB in 5,056 files. The profile takes the dyld cache in 64 KB pieces and the other files as the profile before it had them, since the download is nearly the same: 9,112 runs in 5,049 files, 1.03 GB (the dyld cache 0.75 GB). `slim profile -o OUT PROFILE FETCH.log` joins a log to a profile.

`recipes/web.profile` is what a web page uses: 1,315 runs in 55 files, 76 MB (112 MB from Apple), from the Poco's fetch log of YouTube's page in Wonderous. It is not part of the install. The app puts it in `files/web.profile`, and the store fetches the ranges that are missing, 8 at a time (4 from Apple), at one of two moments:

- An app whose program or `Frameworks` link WebKit comes on screen, on a network that is not metered: `WebParts` sends the store `soon web`. While iOS has requests of its own, one fetch at a time goes on beside them.
- A process of WebKit starts: ikernel sends `ahead web`, and all go on beside iOS's requests, also when `soon web` had begun.

With a source that answers in 45 ms the profile took under 10 seconds, against about 4 minutes piece by piece. What playing a video uses is not in it, and comes as iOS asks for it.

## Compression

Pieces stay as written: plain, in the file. Compression on the phone (pieces kept compressed and unpacked into memory on fault) is a later step on top of this one; the fault path is the same, only the store's source becomes a local compressed file.

## Running it

[slim-ios.md](slim-ios.md) has the steps, with the computer as the source.

The GPU library must have the Adreno 618 patch: iDroid's has it since v0.11.0. Without it the Adreno 618 has no Metal device: the Home Screen draws on the CPU, and apps that need Metal stop at launch.

`install-slim.sh` runs a store of its own while it makes the Data volume, sets up `adb reverse`, writes `files/store.source`, and copies the prefetch profile (`tools/slim/recipes/boot.profile`, or `PROFILE=FILE`; `PROFILE=none` for none) to `files/store.prefetch`. The `adb reverse` goes when the phone is unplugged: run `adb reverse tcp:47124 tcp:47124` again before opening the app. Open an app from IpaEngine's list, and watch `files/store-fetch.log`. While the prefetch runs, the app shows its progress (`files/store.progress`: done and total bytes of the profile, bytes fetched, the time of the last failed fetch, and whether the prefetch has ended).

## Steps

1. `boot_set.py` and `slim pack`: a root holding only the boot set (done).
2. ikernel: `PROT_NONE` holes in the cache, the fault step, completion at open, `EFAULT` retry (done).
3. `fwprep store` with the PC source; the PC server (`slim serve`) (done).
4. Test: boot set only, then app mode with TestIosBuid. Every part comes from the PC; the log is the first profile. Boot set: done. The Poco reached the Home Screen from `ios-boot.tar`; install and first boot fetched 2.59 GB (the cache 1.36 GB in 64 KB pieces, 1.23 GB of whole files in 8,845 files). App mode: done, later, with ipa-board.
5. Apple source:
   1. `slim mirror`, with a download limit (done).
   2. `fwprep index` and reading files through it (done).
   3. The index of iOS 27.2.1, made through the mirror; its files compared with the local archive (done).
   4. The store reads from the IPSW: segments, their cache, and the preparation of the dyld cache by pieces (done). 163,623 pieces of ordinary files, 82 MB, are the same as in the archive, and so are 9.3 MB of the dyld cache from six of its files, after the processor rewrite for the Poco.
   5. The app makes the root from the index, and asks before the first download (done; [Installing from Apple](#installing-from-apple)).
   6. Test on phones. Galaxy S23 Ultra, through the mirror: installed, iOS started and CountriesSwiftUI opened; the first start took 7 minutes, because the profile lacked what a new iOS needs. It has it now. Galaxy S25 Ultra, streamed, straight from Apple with the app's button: 45% before the session ended, with a pause; its network could not reach Apple's key server, so the two keys were copied to it. Galaxy S23 Ultra, straight from Apple with the app's button and no computer: 9 minutes over Wi-Fi, 1,465.5 MB, no part twice; the first import took 43 s with iOS's first start, and the app opened.
6. Profiles and background prefetch (done). `slim profile -o boot.profile FETCH.log...` joins a fetch log's ranges by file, in the order iOS first used them; `recipes/boot.profile` is from the boot and TestIosBuid's first launch (14,940 runs, 2.17 GB). At start the store fetches the profile in 1 MiB pieces, four at a time, while iOS boots; while ikernel's own requests are being fetched, one piece at a time goes on. A range being fetched is claimed, and a fetch overlapping it waits for it. When all of it is there the profile becomes `store.prefetch.done`. Prefetched lines in the fetch log have a seventh column, `prefetch`, which `slim profile` leaves out. On the Poco, the first boot reached the Home Screen in about 4 minutes, from about 8: the prefetch fetched 1.43 GB in 126 s, iOS waited on the network only in the first 100 s, and the rest is iOS's own first start.
7. Lazy names (done). On a computer, thinning the package's root and then listing every folder gave the same 123,670 entries back. The Poco's installed iOS was thinned and three apps opened ([numbers](optimizations.md#what-the-files-themselves-take)). An install from Apple lists its unused entries the same way, and runs on the Galaxy S23 Ultra. A fresh install of a package made with `slim pack -names` is not tested yet.

## Limits

- A new install is idle, and Android gives an idle app no network, adb reverse included: `install-slim.sh` runs `am set-inactive PKG false`.
- dyld's prebuilt loaders hold each file's mtime: the store keeps a file's times when it writes into it.
- `slim pack -langs en` leaves out other languages' `.lproj` folders (209,708 entries). A fresh install of `ios-boot-en.tar` with `recipes/app.profile` on the Poco, in app mode with ipa-board, the Data volume kept: root 1.83 GB (System 0.47 GB instead of 1.08), the app's files 2.06 GB instead of 2.69, and CountriesSwiftUI opens. The stall at the Apple logo after `budd`, seen once with SpringBoard, did not happen.
- Every ikernel path that opens a file the guest names fetches it first (`lazy::complete`): open, exec, code signatures (`codesign.cpp`), open by ID, file copies.

- A part used for the first time needs the network, and with Apple as the source it is downloaded on a metered one too.
- A fault waits for one fetch: about a round trip plus the piece. Prefetch hides most of them.
- A fault on a page another thread has just fetched is tried again once.
- About 1,400 present runs in the cache at 64 KB pieces for app mode: about 2,800 mappings per process, far below Linux's 65,530.
- The Poco's kernel (4.14) needs nothing new: `PROT_NONE` and SIGSEGV only, no userfaultfd.
