# REMOTE START ENABLER – unlocking remote start on EntryNav2

> [!WARNING]
> **Use at your own risk.** This software patches the code of the running iDrive HMI in memory. It is provided "as is",
> without any warranty. The author takes no responsibility for any damage to the head unit, the vehicle or any other
> property, for voided warranties, or for any other consequences of installing or using it. If you are not sure what
> you are doing, do not use it.

A small, self-contained iDrive app (PluginApp) for **EntryNav2 / EntryEVO** that unlocks the greyed-out **remote start**
item in the climate menu. It grew out of the CdsScan diagnostic tool after remote start was successfully enabled this
way on a specific car (F40, EntryEvo ID5 2211).

Menu: **ConnectedDrive → REMOTE START**. It can be installed alongside GaugeApp and CdsScan — it uses different IDs.

## Why the item is greyed out

In EntryNav2, the *Climate → Parked-car heating / ventilation* menu greys out remote start whenever the climate control
unit (IHKA) sends a non-zero *ClimateFunctionAvailability* value — and on the F-series it almost always does (the value
carries climate states, not just availability). This is driven by a single instruction in the HMI:

```
CDevCarClimate::onACFrontAvailabilityAndStates():  for view policy 8:  movne r2,#1
```

i.e. "set policy 8 if IHKA sent anything ≠ 0", and the menu keeps the item greyed out while policy 8 is set.
Changing this one byte `0x01` → `0x00` (`movne r2,#0`) means policy 8 is never set, so the item becomes clickable.
All other policies are left untouched. The click itself is handled by the HMI thread as usual (calling it directly
from the plugin crashed the HMI).

## Screen

Three rows (press = action):

1. **State in the car** – the remote start setting read from IHKA (read-only): `OFF` / `ON` /
   `not in the climate unit` / `cannot read`. Press = read again. It also refreshes by itself every 2 s.
2. **Un-grey the menu item** – pressing it applies the one-byte change in HMI memory. After a successful change:
   `Un-greyed - open the climate menu`.
3. **Hint** – what to do next.

## How to use it in the car

1. Install (see below) and `reboot`.
2. **ConnectedDrive → REMOTE START**. Row 1 shows the remote start state in IHKA.
3. Press **row 2** ("Un-grey the menu item"). "Un-greyed" should appear.
4. Toggle the air conditioning or the rear window defroster once, so that IHKA sends a new value and the menu refreshes.
5. Go to **Climate → Parked-car heating / ventilation** – the remote start item should now be active.
   Click it as usual and enable remote start.
6. The "on" setting is stored in IHKA, so it survives a restart. The menu unlock itself lives only in RAM and is gone
   after an iDrive restart — to change the setting again after a restart, repeat it (row 2).

Actually starting the engine still depends on IHKA, BDC and DME (car locked, fuel, **battery**). With a weak battery,
or one flagged as worn out, the start may be refused even with the function enabled — fix the battery first.

## Safety

- The change is written **only to the RAM of this process** (`mprotect` + byte write + instruction cache
  invalidation, private copy of the code). **The file on disk is not touched**, and an iDrive restart reverts the
  change. It also works with `/` mounted read-only.
- It is applied **only if the 14 bytes around the location match byte-for-byte** the EntryEvo ID5 2211 version
  (verified on that unit). Other firmware is left alone (the row shows "Different firmware - not patched").
- State reads call only `const` HMI getters, each verified by name via `dladdr`.
- A marker file `ungrey.started` prevents a retry in case the HMI crashed mid-way.
- Restart-loop protection: 3 HMI restarts within 2 min of loading disable the app (remove
  `/var/local/data/RemoteStart/app-guard` after checking the log). Kill switch: `touch /var/local/data/RemoteStart/app.disable`.
- Log: `/var/local/data/RemoteStart/remote-start.log` (512 KB, rotated); an empty `remote-start.log` file on a USB stick
  enables logging there.

**This modifies the code of the running HMI in memory.** The byte check guards against hitting the wrong location, but
if something goes wrong an iDrive restart is possible (the file on disk is not touched either way).

## Installation (EntryNav2)

Package: `dist/remote-start-entrynav2.tar` (approx. 40 KB).

```sh
scp dist/remote-start-entrynav2.tar root@169.254.1.0:/tmp/
ssh root@169.254.1.0
```

On the unit:

```sh
cd /tmp && rm -rf rse && mkdir rse && tar -xf remote-start-entrynav2.tar -C rse && cd rse
md5sum -c MD5SUMS
mount -o remount,rw /
mkdir -p /opt/hmi/data/ro/Plugins/RemoteStart
rm -f /opt/hmi/data/ro/Plugins/RemoteStart/*
cp opt/hmi/data/ro/Plugins/RemoteStart/* /opt/hmi/data/ro/Plugins/RemoteStart/
chmod 755 /opt/hmi/data/ro/Plugins/RemoteStart/libRemoteStart.so
sync
cd / && md5sum -c /tmp/rse/MD5SUMS
mount -o remount,ro /
reboot
```

**`mount: / is busy` during an update is normal** (the HMI still holds the old library open). The files are already
written (`sync` + `md5sum -c` above), so a `reboot` is enough. The `rm -f` before `cp` matters — do not overwrite in
place a library the HMI is using.

Uninstall:

```sh
mount -o remount,rw /
rm -rf /opt/hmi/data/ro/Plugins/RemoteStart
sync
mount -o remount,ro /
rm -rf /var/local/data/RemoteStart
reboot
```

## Building

- `python3 make_db.py`: XML, texts, icon, `src/enabler_ids.hpp` (no Pillow needed).
- `make check` (WSL, g++): lifecycle and logic tests against a fake framework, for both variants.
- EntryNav2: Docker image `gauge-entrynav2-tc` (the same as for GaugeApp/CdsScan), from PowerShell:
  `docker run --rm -v "${PWD}:/work" -w /work gauge-entrynav2-tc make entrynav2-dist`.
- NBT Evo (untested; the unlock applies to EntryNav2 only): `build_nbt.bat`.
- The BMW libraries in `lib/` are not part of the project (`.gitignore`). The library requires only `GLIBC_2.4`; HMI
  symbols (`hmiplugin`, `CDevCarClimate`, `CPxyClimate`) are resolved via `dlsym` at runtime, so their absence does not
  prevent loading.

## How it was found

The address and bytes of the greying instruction, the path to the climate object and the coding-variant mapping came
from analysing `HmiMain3D` and `libhmicoding.so` on this unit — documented in the history of the `../HU_Tools/CdsScan`
tool.

## Disclaimer

This project is not affiliated with, endorsed by or supported by BMW AG. All trademarks belong to their respective
owners. You use this software entirely at your own risk.

License: PolyForm Noncommercial 1.0.0 (patterns from NbtAad / entry-aad).
