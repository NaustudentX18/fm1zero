# FM-1Zero Guides

Practical guides for FM-1Zero, an unofficial FM-1 firmware manager for
Cardputer Zero. The emulator is a slow-motion preview, and hardware flashing is
still being verified on a real unit. Back up before writing and read the
warnings on the flash screen.

## Getting started

1. Install FM-1Zero on the Cardputer Zero from the `.deb` package (v0.1.0), or
   build it with the presets in the README.
2. Plug the FM-1 into the Cardputer Zero USB-A port with a data cable, then
   power it on normally.
3. Launch FM-1Zero from APPLaunch. The home screen shows six tiles: Store,
   Check device, Preview, Flash, Settings and Rescue.
4. Open Check device and press Enter to run the checker. If the FM-1 is on and
   talking, the screen shows its identity, mode, flash chip and chip source.
5. Open Store. The list is filtered to the chip found in step 4. Press `B` to
   show or hide beta firmwares.
6. Open an entry with Enter. Press Enter to download and verify it against the
   catalog SHA-256, or `P` to preview it, or `F` to go to the flash screen.
7. Before the first write, go to Rescue and press `B` to request a full 1 MiB
   backup. The Flash screen blocks writes until a backup `.bin` exists.
8. On the Flash screen, check that all five rows are green, then press Enter to
   start. Do not unplug the FM-1 while a write is in progress.

Data lives in `~/.local/share/fm1zero` (or `$XDG_DATA_HOME/fm1zero`, or
`$FM1ZERO_HOME` if set). The Settings screen shows the active data directory.

## Identifying your chip

The FM-1 ships with one of two 1 MiB SPI flash parts. The two JEDEC IDs are:

| Variant | Chip | JEDEC ID | Store marker | Store tag |
| --- | --- | --- | --- | --- |
| Old | Puya P25Q80 | `0x856014` | Amber, `OLD` | `old` entries + `any` |
| New | UCUN UC25HQ80 | `0xB36014` | Cyan, `NEW` | `new` entries + `any` |

Run Check device (Enter) and read the "Flash chip" and "Chip source" rows.
`reported` means the FM-1 answered the USB-MIDI handshake with its JEDEC ID.
`user_set` means no ID was reported and you chose the chip with `U` on the
Check device screen. Unknown chips cannot flash: the Flash screen stays red.

The two parts are not interchangeable. Firmware built for one chip can load on
the other but silently refuse saves and updates. If you do not know which chip
is in your unit, use Check device before downloading anything. Do not use the
manual chip setting to bypass a real mismatch: it is a bench fallback, not a
licence to write wrong-chip firmware.

## Emulator preview limits

Preview boots the selected downloaded package in the vendored `fm1-emu 0.6.0`
emulator and shows its 240x240 panel on the 320x170 Cardputer Zero screen.
The emulator is an ARM Cortex-M0 interpreter on the CM0, so expect roughly
**0.2-0.6x real time**. That means:

- Use it to confirm that a firmware boots and draws its main screen.
- Do not judge timing, audio latency or playability from preview.
- A full second of synth time can take two to five wall-clock seconds.
- Preview is not a substitute for reading the package identity and chip tag.

On the Preview screen, Enter boots the selected package. The status column
shows "booting in emulator...", then "showing frame" when a frame arrives.
Audio is routed to the speaker when enabled in Settings (`A` toggles preview
audio). The Preview screen itself states "Slow-mo preview, ~0.2-0.6x real
time". v0.2 adds interactive key mapping; v0.1 preview is an inspection frame.

## Flashing safely

The Flash screen is a checklist. All five rows must be green before Enter
starts a write:

1. **device** - an FM-1 is connected and its identity was read.
2. **chip** - the flash chip is known (reported or user-set).
3. **match** - the package chip tag matches the unit (new accepts `new` or
   `any`; old accepts `old` or `any`).
4. **package+sha** - the package is downloaded and its SHA-256 matches the
   catalog.
5. **backup** - a `.bin` backup exists in `~/.local/share/fm1zero/backups`.

How to get a backup before the first flash:

1. Disconnect the FM-1 from the Cardputer Zero, or power it off.
2. Put it in download mode (see the Rescue section below).
3. Open Rescue on the Cardputer Zero and press `B`. The helper reads all 1 MiB
   twice, compares the reads and writes `fm1-backup-YYYYMMDD-HHMMSS.bin` to
   the backups directory. Keep the FM-1 connected while this runs.
4. Return the FM-1 to normal mode and run Check device again.

If Rescue reports "rescue helper missing" or a backup fails, stop. Do not
attempt a write without a backup you can see in the backups directory. Rescue
backup needs the helper installed at
`/usr/share/fm1zero/helper/fm1_rescue_dl.py` and `python3-usb`; the helper may
run without sudo first and then with `sudo -n` if raw USB access is needed.

While flashing: leave the Cardputer Zero and FM-1 powered, keep the cable
still, and do not open other apps that could claim the USB-MIDI port. If the
FM-1 stops answering or the update loader does not appear, replug USB and run
the check again before retrying. After a successful write the FM-1 restarts;
run Check device and confirm its identity matches the package. Hardware
flashing is still being verified on a real unit in v0.1, so treat it as beta
and start with a firmware you can re-flash or restore.

## Rescue and download mode

Download mode is the FM-1 bootloader (`WL80UBOOT1.00`, USB ID `4c4a:8057`)
used for full-flash backup and recovery. The usual entry is:

- **OCT- at power-on** - hold the OCT- key while powering the FM-1 on.
- **OCT- and OCT+ for 5 seconds** - use this if Felucca or SLOOP is running
  and the plain OCT- power-on sequence does not enter download mode.
- **REC** - mentioned in the project plan as the recovery entry for fm1-base;
  use it when that firmware is installed and the OCT- sequence is not
  recognised.

Once in download mode, plug the FM-1 into the Cardputer Zero USB-A port. It
appears as `WL80UBOOT1.00`. Check device describes it as mode `download` and
notes that the chip can be read by the rescue tool only. The Rescue screen
explains the sequence:

1. Hold OCT- at power-on; hold OCT- and OCT+ for 5 seconds if Felucca or SLOOP
   is running.
2. Plug into the USB-A port; it appears as WL80UBOOT1.00.
3. Backup reads the whole 1 MiB flash twice and saves a `.bin`.
4. Only then may a compatible package be written to `[0x4000, end)`.
5. Restore stock V15/V16 or a compatible package.

v0.1 implements the backup request (`B`) when the helper is installed. The helper script (`tools/fm1_rescue_dl.py`) also has `info` (read chip key and
JEDEC), `backup` (read the full 1 MiB twice and save) and `restore <pkg.fwsc>
--yes` (write only differing 4 KiB sectors in `[0x4000, end)`, read-back
verify each sector, final full-image compare, then restart; the boot head
`[0, 0x4000)` is never written and a 1 MiB backup is taken first). The Rescue
screen does not call restore yet; the "R = restore stock" footer is a planned
control, not a finished in-app flow. Until the screen wires it, use the helper
from a shell only after reading its warnings:

```sh
python3 tools/fm1_rescue_dl.py info --wait 60
python3 tools/fm1_rescue_dl.py backup backup.bin --wait 60
# destructive; requires --yes
python3 tools/fm1_rescue_dl.py restore FM-1_V15.fwsc --yes --wait 60
```

If raw USB access is blocked, install `tools/99-fm1zero.rules` in
`/etc/udev/rules.d/` or run the helper with `sudo` (the app tries without sudo
first, then `sudo -n`). The helper requires `python3-usb` / pyusb and
libusb-1.0.

## FAQ

**Is FM-1Zero official?**
No. It is unofficial and not affiliated with M-VAVE. FM-1 is a trademark of
M-VAVE.

**Which chip does my unit have?**
Run Check device. New units report `UCUN UC25HQ80 (0xB36014)`; old units report
`Puya P25Q80 (0x856014)`. The author's unit is the new-chip variant.

**Why does the store hide some firmwares?**
They are tagged for the other chip, or they are beta builds with beta display
turned off. Press `B` in Store to show beta entries. Wrong-chip entries are
never shown for a known unit and are blocked from flashing.

**Can I play the emulator in real time?**
No. Preview is a slow-motion inspection at roughly 0.2-0.6x real time.
Interactive key mapping is planned for v0.2.

**Can I flash without a backup?**
No. The Flash screen requires a `.bin` backup in the device's backups
directory. Create one from the Rescue screen first.

**Where are downloads, backups and logs?**
Under `~/.local/share/fm1zero`: `packages/` for verified `.fwsc` files,
`backups/` for `.bin` backups, `logs/` for rescue logs, plus `catalog.json`,
`device.json` and `settings.txt`.

**The app says "catalog not loaded".**
The bundled snapshot is installed as `/usr/share/fm1zero/catalog.json`. If it
is missing, reinstall the package or build from source; the app also checks the
source tree's `assets/catalog.json` during development.

**Why does the flash path say "still being verified"?**
The USB-MIDI preflight and write path are implemented, but real-hardware
verification is an open task. Treat v0.1 flashing as beta.

**Where is the full attribution?**
See `docs/ATTRIBUTION.md`. The Firmware Hub catalogue is CC BY 4.0; fm1-emu is
MIT; firmware licences belong to their makers.
