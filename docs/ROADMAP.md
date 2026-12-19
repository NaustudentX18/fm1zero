# FM-1Zero Roadmap

FM-1Zero is an unofficial M-VAVE FM-1 firmware manager for Cardputer Zero.
This roadmap separates what is implemented in v0.1 from what is planned. It is
deliberately short on dates and long on scope.

## v0.1 - Store, checker, preview, flash, rescue backup

Status: current preview release (0.1.0).

- Store over the bundled Firmware Hub snapshot (517 entries, snapshot
  2026-12-19 06:03 UTC).
- Chip filter using the FM-1 flash JEDEC ID: new units see `new` and `any`,
  old units see `old` and `any`, unknown units see `any` only.
- Beta toggle. Beta entries are hidden by default.
- Detail screen showing maker, kind, version, licence, package identity, size
  and SHA-256 prefix.
- Download with SHA-256 verification. A mismatched package is rejected and the
  partial file is removed.
- Device checker over USB-MIDI: identity, running/loader mode and flash JEDEC
  ID, with a persisted chip source (`reported`, `user_set` or `unknown`).
- Manual chip fallback (`U` on the Check device screen) for bench work with no
  FM-1 attached.
- Slow-motion emulator preview using the vendored `fm1-emu 0.6.0` arm64
  binaries. The 240x240 FM-1 panel is shown beside a status column.
- Flash screen with five visible preflight rows (device, chip, chip match,
  package and SHA-256, backup) and a USB-MIDI write path.
- Rescue screen with download-mode instructions and the 1 MiB backup
  prerequisite.
- Rescue backup request: `B` on the Rescue screen runs the download-mode
  helper, reads the full flash, and saves a timestamped `.bin` to the data
  directory. The helper is installed at
  `/usr/share/fm1zero/helper/fm1_rescue_dl.py` when present in the build.
- Rescue helper script (`tools/fm1_rescue_dl.py`, MPL-2.0, adapted from
  fm1-base): `info` (read-only chip key and JEDEC), `backup` (full 1 MiB read
  twice with SHA-256 compare) and `restore` (write differing 4 KiB sectors in
  `[0x4000, end)` with per-sector read-back, final full-image compare and
  restart; boot head `[0, 0x4000)` never written, backup always taken first,
  requires `--yes`). The script is functional; the Rescue screen only calls
  `backup` so far.
- Data directory `~/.local/share/fm1zero` with catalog, settings, device state,
  packages, backups, probes and logs.

Known limits in v0.1:

- Emulator preview runs at roughly 0.2-0.6x real time and is for inspection.
- Hardware flashing is implemented but is still being verified on a real unit.
- In-app restore and the download-mode write button are not wired in v0.1.
  There is no working restore control on the Rescue screen yet; the helper's
  `restore` subcommand exists but must be run from a shell with `--yes`.
- Rescue requires `python3-usb` / pyusb and libusb-1.0. If the helper is
  missing from an installed build, Rescue reports that the helper is missing
  and no backup is created.
- Preview is a single captured frame per run; interactive playback and key
  mapping are v0.2 work.

## v0.2 - Interactive preview and catalog sync

- Interactive preview key mapping on the Cardputer Zero keyboard: note keys,
  octave down/up, emulator buttons, encoders and audio, with an on-screen
  legend.
- Catalog daily sync: fetch `https://thefirmwarehub.com/catalog.json` at most
  once per 24 hours, with an identifying User-Agent
  (`fm1zero/0.1 (Cardputer Zero; https://github.com/NaustudentX18/fm1zero)`).
- Keep only entries present in the refreshed catalog; show a clear error when
  the network or catalog is unavailable.
- Settings screen: last sync time and source.
- Preview snapshots and a clearer "showing frame" status.

## v0.3 - Download-mode writes in the UI, backup UI, store publish

- Wire the helper's download-mode write/restore path into the Rescue screen
  for stock and community packages, restricted to `[0x4000, end)`, behind
  typed confirmation.
- Backup verify UI: show the saved backup path, size, timestamp and SHA-256;
  verify read-back after a write.
- Restore stock images (V15/V16) and compatible community packages from the
  app UI, not only the helper CLI.
- Publish FM-1Zero to the CardputerZero application store through `czdev`
  after `czdev` packaging checks pass.
- Verify the USB-MIDI flash path on a real FM-1 and publish the evidence
  (read-only probe, backup, benign reflash).

## v0.4 - SMK-37 device filtering

- Separate FM-1 entries from SMK-37 Pro, SMK-37 Elite, MKE-P37 and other
  devices in the catalog filter.
- Add a device selector or automatically detect the connected model.
- Show only firmware whose `devices` list includes the connected model.
- Keep the FM-1 chip safety rules unchanged.

## Later - not versioned yet

- Boot smoke-test result cached per package and chip, shown on the detail
  screen.
- Snapshots and WAV recording from preview.
- External maker installer hand-off for `linkOnly` entries.
- Backup checksums and a list of saved backups in the UI.

## Ideas - not committed

- Compare two downloaded packages by identity and size.
- Read-only diagnostics export.
- Optional CJK UI text.
- Battery-friendly preview pacing.
- A desktop helper for inspecting backups.
