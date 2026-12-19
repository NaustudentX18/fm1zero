# FM-1Zero

Unofficial M-VAVE FM-1 firmware manager for Cardputer Zero: browse a
chip-filtered store from The Firmware Hub, check the connected FM-1 over
USB-MIDI, preview a firmware in a slow-motion emulator, and flash it behind a
five-point preflight with a full-flash backup prerequisite.

FM-1 is a trademark of M-VAVE. FM-1Zero is not affiliated with, endorsed by or
sponsored by M-VAVE.

![FM-1Zero home screen on Cardputer Zero](screenshot/fm1zero-home.png)

## Features

- **Store, chip-filtered and verified.** Bundled snapshot of The Firmware Hub
  catalogue (517 entries, snapshot 2026-12-19 06:03 UTC; CC BY 4.0, filtered
  and reformatted). Only packages compatible with the unit's flash chip are
  listed. Downloads are accepted only when their SHA-256 matches the catalogue.
- **Device checker.** Reads the FM-1 identity, mode and flash JEDEC ID over
  USB-MIDI and stores the result with a chip source (`reported`, `user_set` or
  `unknown`).
- **Emulator preview.** Boots a downloaded package in vendored `fm1-emu 0.6.0`
  (arm64, MIT) with the matching flash part and shows the 240x240 panel on the
  Cardputer Zero screen. This is a slow-motion preview at roughly 0.2-0.6x real
  time, not a playable instrument.
- **Safe flash wizard.** Five preflight rows must pass before a write: device
  present, chip known, package chip match, downloaded package with SHA-256
  verification, and a backup on file. The USB-MIDI write path then runs with
  progress and a do-not-unplug warning. Hardware flashing is still being
  verified on a real unit; treat v0.1 flashing as beta.
- **Rescue and full backup.** For the `WL80UBOOT1.00` download mode: guides
  entry with OCT- at power-on (or OCT- + OCT+ for 5 seconds when Felucca/SLOOP
  is running), and requests a full 1 MiB backup that must exist before any
  flash. The backup helper reads the flash twice, compares SHA-256 and saves a
  timestamped `.bin`. The helper script (`tools/fm1_rescue_dl.py`, installed
  when present in the build) also has `info` and `restore` subcommands (restore
  is command-line only; the Rescue screen does not invoke it yet).
- **On-device settings.** Beta visibility, preview audio, catalogue count,
  snapshot date, data directory and the trademark notice.

## Screenshots

Real 320x170 captures from the app and a physical Cardputer Zero.

| Home | Store |
| --- | --- |
| ![FM-1Zero home](screenshot/fm1zero-home.png) | ![FM-1Zero store](screenshot/fm1zero-store.png) |
| **Firmware detail** | **Emulator preview** |
| ![FM-1Zero firmware detail](screenshot/fm1zero-detail.png) | ![FM-1Zero preview](screenshot/fm1zero-preview.png) |

More captures, including the checker, flash preflight, settings, rescue screen
and an emulator panel frame, are in `site/img/` and on the landing page
(`site/index.html`, which opens directly from `file://`).

## Why two flash chips matter

FM-1 units ship with one of two 1 MiB SPI flash parts:

| Variant | Part | JEDEC ID | Store tag |
| --- | --- | --- | --- |
| Old | Puya P25Q80 | `0x856014` | `old` |
| New | UCUN UC25HQ80 | `0xB36014` | `new` |

Firmware built for the wrong chip can boot and still silently refuse saves and
updates. FM-1Zero therefore filters the store by chip and blocks any write
whose package does not match the reported (or explicitly user-set) chip. A new
unit never sees `chip: old` entries; an unknown chip sees only `chip: any`
entries and cannot flash.

With beta builds off, the bundled snapshot offers 275 entries to a new unit
and 51 to an old unit (452 and 80 with beta on). Counts come from the
2026-12-19 snapshot; the exact table is on the landing page and in the guides.

## Controls

Global: `Z` / `C` move, `Enter` select, `Esc` back, hold `Esc` on Home to exit.
Arrow keys mirror movement on Home and Store.

| Screen | Keys |
| --- | --- |
| Home | `Z`/`C` or arrows move between the six tiles; `Enter` opens; hold `Esc` exits. |
| Store | `F`/`X` or up/down scroll; `Z`/`C` or left/right jump pages; `Enter` opens the detail screen; `B` toggles beta builds; `Esc` returns Home. |
| Firmware detail | `Enter` downloads and verifies; `P` starts emulator preview; `F` opens Flash; `Esc` returns to Store. |
| Check device | `Enter` runs the checker; `U` cycles the manual chip fallback; `Esc` returns Home. |
| Preview | `Enter` boots the selected package in the emulator; `Esc` returns Home. |
| Flash | `Enter` starts the write once all five preflight rows pass; `Esc` returns Home. |
| Settings | `Enter` or `B` toggles beta builds; `A` toggles preview audio; `Esc` returns Home. |
| Rescue | `B` starts a full backup request; `Esc` returns Home. |

Download a package before preview or flashing: the detail screen marks it
`downloaded (sha256 ok)` when verified. Preview also needs the arm64 emulator
binaries installed or present in the emulator search path.

## Build

Device (aarch64 Cardputer Zero package):

```sh
cpz-cmake --preset cp0-cross
cpz-cmake --build --preset cp0-cross-rel
cpack --preset cp0-cross-deb
```

The package is written to `dist/` as `fm1zero_<version>_<rev>_<arch>.deb`.
The current v0.1.0 build is `dist/fm1zero_0.1.0_rev1_arm64.deb`. Install on the
device with:

```sh
sudo apt install --no-install-recommends ./dist/fm1zero_0.1.0_rev1_arm64.deb
```

Host (x86-64 Linux, SDL desktop simulator):

```sh
cmake --preset linux-x86-64
cmake --build --preset linux-x86-64-rel
./build/linux-x86-64/Release/fm1zero
```

The host build needs CMake, Ninja, SDL2 and the LVGL dependencies fetched by
the preset. The desktop simulator is for UI work and screenshots; the bundled
`fm1-live`/`fm1-emu` binaries are arm64.

The package layout is:

| Path | Content |
| --- | --- |
| `/usr/bin/fm1zero` | Application executable. |
| `/usr/share/fm1zero/catalog.json` | Bundled Firmware Hub snapshot. |
| `/usr/share/fm1zero/emu/` | Vendored `fm1-live` and `fm1-emu` (arm64). |
| `/usr/share/fm1zero/helper/` | `fm1_rescue_dl.py` when present in the build. |
| `/usr/share/APPLaunch/applications/fm1zero.desktop` | APPLaunch entry. |
| `/usr/share/APPLaunch/share/images/fm1zero*.png` | Launcher icons. |
| `/usr/share/doc/fm1zero/` | README and attribution/licence notices. |
| `/etc/fm1zero.conf` | System default config. |

Publishing to the CardputerZero store through `czdev` is planned for v0.3 and
is not done yet. Use the `.deb` or a source build for now.

## Data directory

State is stored under `~/.local/share/fm1zero` (or `$XDG_DATA_HOME/fm1zero`,
or `$FM1ZERO_HOME` when set):

| Path | Content |
| --- | --- |
| `catalog.json` | Cached catalogue, when refreshed. |
| `device.json` | Last checker result: identity, mode, port, JEDEC and chip source. |
| `settings.txt` | Beta visibility, preview audio, manual chip. |
| `packages/` | Verified `.fwsc` downloads. |
| `backups/` | Full-flash `.bin` backups and the precondition for flashing. |
| `probes/` | Emulator probe work directories (or `/dev/shm/fm1zero-probes`). |
| `logs/` | Rescue and helper logs. |

## Guides, roadmap and attribution

- `docs/GUIDES.md` - getting started, identifying your chip, emulator preview
  limits, flashing safely, rescue/download mode and FAQ.
- `docs/ROADMAP.md` - v0.1 through v0.4 and later ideas.
- `docs/ATTRIBUTION.md` - Firmware Hub CC BY 4.0 rules, fm1-emu MIT notice,
  rescue-helper MPL-2.0 credit, firmware licences and trademark note.
- `site/index.html` and `site/styles.css` - the landing page. It uses only
  local images and its own CSS, so it works opened directly from `file://`.

Required attribution:

> Firmware list: The Firmware Hub - thefirmwarehub.com (CC BY 4.0; filtered and reformatted)

FM-1Zero's own code and documentation are MIT licensed; author forest, GitHub
[NaustudentX18](https://github.com/NaustudentX18), repository
[NaustudentX18/fm1zero](https://github.com/NaustudentX18/fm1zero).

The rescue helper is adapted from `fm1_rescue.py` in fm1-base (MPL-2.0,
Copyright (C) 2026 Charles Vestal / fm1-x0x), which follows the protocol
documented by
[kurogedelic/FM-1-transporter](https://github.com/kurogedelic/FM-1-transporter).
The emulator is vendored from
[joakimeriksson/fm1-emu](https://github.com/joakimeriksson/fm1-emu) v0.6.0 and
is MIT licensed. Firmware packages are not part of FM-1Zero; each belongs to
its maker and keeps that maker's licence. The catalogue comes from
[The Firmware Hub](https://thefirmwarehub.com) and is CC BY 4.0.

Unofficial. FM-1 is a trademark of M-VAVE. The emulator is a slow-motion
preview at roughly 0.2-0.6x real time, and hardware flashing is still being
verified on a real unit.
