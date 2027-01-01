# Galaxy Tab S8 to Galaxy S20 over wireless ADB

The S8 runs Termux and acts as the ADB host. The S20 runs IPAEngine and provides Android's wireless debugging connection. No PC or root was needed. This setup was used on 2026-12-30 for the [Frenzy keyboard investigation](frenzy-compatibility-notes.md#s20-standard-keyboard).

## First connection

1. On both devices, join the same trusted Wi-Fi network. On the S20 open **Settings → Developer options → Wireless debugging** and enable it. On the S8 open Termux. Run every command below in Termux.
2. Install the tools. Python is for the local keyboard helper. ADB itself needs only `android-tools`.

```sh
pkg install -y android-tools python
adb version
python --version
```

3. On the S20 tap **Pair device with pairing code**. Keep the popup open. Replace `PHONE_IP` and `PAIR_PORT` in the command with the values in that popup. Enter the temporary code at the prompt only.

```sh
adb pair PHONE_IP:PAIR_PORT
```

4. Return to the S20's main **Wireless debugging** screen. Use the **IP address & port** there for `PHONE_IP:CONNECT_PORT`. The connection port usually differs from the pairing port and can change when Wi-Fi reconnects.

```sh
adb connect PHONE_IP:CONNECT_PORT
adb devices
adb shell getprop ro.product.model
```

If `adb` reports more than one device/emulator, use `adb -s PHONE_IP:CONNECT_PORT shell getprop ro.product.model` with the exact live transport from `adb devices`. Apply the same `-s` selection to each manual command. The helper below expects a single connected target. Wireless debugging sometimes switched off during these sessions. Verify it is enabled on the S20 and check its current port before reconnecting. [S20 settings and rollback](s20-adb-performance-experiments.md).

Proceed with one target listed as `device`, model `SM-G981U1`. The S20 can still list the tablet as paired when Termux has no live connection. Keep IPs, ports, codes and device IDs private.

## Reconnect without pairing again

Use `adb devices` on the S8. For one stale wireless entry use `adb disconnect OLD_IP:OLD_PORT` with the exact stale address. If a target shows `offline`, `adb reconnect offline` can retry offline connections. If the list is empty, repeat step 4 using the current S20 address. If needed, restart the S8's ADB server with `adb kill-server` then `adb start-server` and repeat step 4. This interrupts all S8 ADB sessions.

If a firewall blocks local connections, check the blocked destination in RethinkDNS before changing rules. On the S8, **Configure → Apps → Termux → Exclude** bypasses filtering for all Termux traffic. **Configure → Network → Do not route Private IPs** is broader and affects all apps' local traffic on that device. Android's **Block connections without VPN** can prevent these bypasses. Neither exception was confirmed necessary here. Restore any temporary network exceptions after testing and switch off wireless debugging when finished.

## Access to the standalone build

The tested v0.3.17 package keeps v0.3.19's identifier. This is separate from the experimental, recovery and 0.14 builds. Confirm access before using the package-specific helper.

```sh
adb shell run-as dev.wenli767.ipaengine.standalone019 id
adb shell run-as dev.wenli767.ipaengine.standalone019 ls -lh files/root/System/Library/xpc/
```

The S20 returned the app's UID. Both the active `launchd.plist` and firmware copy `launchd.plist.orig` were present. The S8 had Python 3.13.13. The browser download could not be found on either device, so the helper was pasted into Termux under `$HOME`. This route needs no shared storage permission or `termux-setup-storage`.

## Existing keyboard test

**Start here if already paired.** For a registration check, use the [read-only registration and process check](frenzy-compatibility-notes.md#on-device-change-and-recovery). Do not repeat `enable` to check status. ADB offline errors can interrupt a command. Reconnect and check state before assuming a change succeeded.

- `python ~/ipa-kbd-s20.py status` reads the active service table. It does not establish process health.
- `python ~/ipa-kbd-s20.py enable` was used once on standalone versionCode `103242`. It force-stops IPAEngine, creates the backup in the S20 app's private files and registers the on-demand job. Typing initially failed. The owner later reported working Standard input after downloads finished. See [result and attribution limits](investigation/compatibility.md#continue-login-and-standard-keyboard).
- `python ~/ipa-kbd-s20.py undo` restores the backup if the active configuration still matches the experiment. Save work before either write. Leave the firmware original untouched. If the table differs, stop and preserve the existing data.

### How the two earlier captures were collected

In IPAEngine, **Settings → Logging** was on. **Frenzy → ⋮ → Keyboard options** kept **Standard iOS keyboard** and enabled **Log keyboard events without typed text**. Performance logging was also on. The second session added `--log` and `time` on separate lines in `files/ikernel.args` through `run-as` before **Restart iOS and open**. The one-boot wrapper refused to overwrite existing arguments and removed its own temporary file when it detected a new kernel start or timed out. The S20's **Settings → Share logs** export included the service timeline in `ikernel.log` before another restart. Keep exports private. The current process check needs neither a restart nor another capture.

<details>
<summary>Restore the exact S8 helper if the local copy is missing</summary>

The following block only creates the script in the S8 home directory. It refuses to overwrite an existing copy. The helper was tested against simulated ADB transfers, backup, rollback and conflicting settings. Only the registration and subsequent visible keyboard were reported on this S20. Rollback on the phone has not been tested.

```sh
(set -C; cat > "$HOME/ipa-kbd-s20.py" <<'PY'
import sys,subprocess as sp,plistlib as pl,shlex,hashlib,uuid
app='dev.wenli767.ipaengine.standalone019'
def adb(cmd,data=b''):
    return sp.check_output(['adb','shell','-T',cmd],input=data,timeout=90)
def run(cmd,data=b''):
    return adb('run-as '+app+' sh -c '+shlex.quote(cmd),data)
def need(ok,msg):
    if not ok: sys.exit('STOP: '+msg)
def sha(b): return hashlib.sha256(b).hexdigest()
def read(p): return run('cat '+p)
d='files/root/System/Library/xpc/'
f=d+'launchd.plist'
b='files/kbd-103242.bak'
k='com.apple.TextInput.kbd'
j='LaunchDaemons'
need(adb('getprop ro.product.model').strip()==b'SM-G981U1','Wrong phone')
info=adb('dumpsys package '+app).split()
need(b'versionCode=103242' in info and b'versionName=0.3.17' in info,'Wrong build')
old=read(f)
live=pl.loads(old)
mode=sys.argv[1]
if mode=='status':
    print('kbd registered:',any(v.get('Label')==k for v in live[j].values()))
    sys.exit()
need(mode in ('enable','undo'),'Use enable, status or undo')
orig=read(f+'.orig')
hits=[(p,v) for p,v in pl.loads(orig)[j].items() if v.get('Label')==k]
need(len(hits)==1,'No unique kbd job')
p,v=hits[0]
need((v.get('Program') or v['ProgramArguments'][0])=='/System/Library/TextInput/kbd','Unexpected program')
need({'com.apple.TextInput','com.apple.TextInput.preferences'}<=set(v.get('MachServices',{})),'Service mismatch')
need(not v.get('Disabled'),'kbd disabled')
for t in ('KeepAlive','RunAtLoad','LaunchEvents'): v.pop(t,None)
base=old if mode=='enable' else read(b)
doc=pl.loads(base)
labels={a.get('Label') for a in doc[j].values()}
need('com.apple.InputUI' in labels and not labels.intersection([k,'com.apple.assistantd','com.apple.corespeechd']),'Check Standard mode or existing kbd')
need(p not in doc[j] and not any(set(a.get('MachServices') or {}) & v['MachServices'].keys() for a in doc[j].values()),'Service conflict')
doc[j][p]=v
if mode=='enable':
    need(b'app-v8\nboard' in read(d+'.launchd.pruned'),'Unexpected startup settings')
    x='files/root/private/var/db/com.apple.xpc.launchd/disabled.plist'
    if run('if [ -f '+x+' ]; then echo yes; fi'):
        need(not pl.loads(read(x)).get(k),'Disabled override')
    new=pl.dumps(doc,fmt=pl.FMT_BINARY,sort_keys=False)
    need(pl.loads(new)==doc,'Conversion failed')
else:
    need(sha(base)==read(b+'.sha').decode().strip(),'Backup mismatch')
    need(live==doc,'Other settings changed. Refusing to overwrite.')
    new=base
adb('am force-stop --user current '+app)
need(read(f)==old and read(f+'.orig')==orig,'Files changed')
if mode=='enable':
    run(f'set -eC; umask 077; if [ ! -e {b} ]; then cat {f} > {b}; echo {sha(old)} > {b}.sha; fi')
    need(read(b)==old and read(b+'.sha').strip()==sha(old).encode(),'Backup mismatch')
tmp=f+'.'+uuid.uuid4().hex
try:
    run('umask 077; set -C; cat > '+tmp,new)
    need(read(tmp)==new and read(f)==old,'Transfer incomplete or cache changed')
    run('chmod 644 '+tmp+' && mv -f '+tmp+' '+f)
    need(read(f)==new,'Read-back failed')
finally:
    run('rm -f '+tmp)
print('kbd registered. Test Standard keyboard.' if mode=='enable' else 'Backup restored.')
PY
)
```

</details>
