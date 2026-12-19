# FM-1 Flasher for Cardputer Zero — Implementation Plan (draft, awaiting acceptance)

Date: 2026-12-19. Companion to `docs/research/DOSSIER.md`. Nothing in this plan has been built yet — this is the plan pass forest asked for before any implementation.

## 1. Product statement

An all-in-one M-VAVE FM-1 firmware hub on the Cardputer Zero: browse a self-serving store of FM-1 firmwares filtered to the connected synth's flash chip, preview any firmware in an on-device FM-1 emulator, verify it boots cleanly against your chip, then flash it over USB from the CPZ — with an on-device checker that identifies exactly what the synth is running and hard safety gates before any write, plus a rescue path. Professional GitHub repo with landing page, screenshots, guides and roadmap.

Working title: **FM-1 Flasher** (`fm1-flasher` package; display "FM-1 Flasher"). Open question Q2 asks if forest wants a brand name instead.

## 2. Goals / non-goals

**Goals (v1)**
- On-device checker: FM-1 identity, model, version, running/update/download mode, flash chip (JEDEC `0x856014` old Puya / `0xB36014` new UC25HQ80) with source-of-truth badges (reported / assumed / rescue-read).
- Store: bundled snapshot of the Firmware Hub catalog (CC-BY-4.0, attributed) + rate-limited daily sync; filter by connected chip (hide incompatible), search, kind, beta toggle; download package with sha256 verification; show maker, licence, repo, identity pattern.
- Emulator preview: launch any downloaded package in vendored `fm1-emu 0.6.0` (arm64, MIT) with the right `--flash-chip`; render the FM-1 240×240 panel on the CPZ screen with key/encoder mapping, audio to ES8389; honest slow-motion indicator; snapshot; WAV record; automated "boot smoke test" returning PASS/FAIL used as pre-flash gate for packages not yet verified on the user's chip.
- Flash wizard: preflight checklist, identity/model/chip/sha256 checks, explicit per-package confirmation, live progress, post-reboot identity verification, failure → rescue offer.
- Rescue (advanced): full 1 MiB flash backup, download-mode (`WL80UBOOT1.00`) detect, key `0x980F` + JEDEC check, restore stock V15/V16 or community package `[0x4000,end)` with readback verify; all destructive steps behind typed confirmation.
- Safety defaults that make a wrong-chip/wrong-package flash impossible from the UI.
- Landing page (GitHub Pages) + docs: README, guides (Getting started, Which chip do I have?, Emulator preview, Flashing, Rescue, FAQ), ROADMAP, CREDITS/ATTRIBUTION, CHANGELOG.

**Non-goals (v1)**
- Real-time emulation (measured 0.19–0.6× real time on CPZ — will be presented as slow-motion preview).
- Publishing custom FM-1 firmwares, building FM-1 firmware (out of scope; existing tooling).
- Windows/macOS host apps; browser WASM emulator on device.
- SMK-37 / MKE-P37 support (device field filter excludes non-FM-1; future).
- Redistributing firmware binaries in our repo/store package.

## 3. Architecture

Repo: `~/Work/projects/fm1-flasher` (GitHub `NaustudentX18/fm1-flasher`, pending Q3/Q4).

```
fm1-flasher/
  app/                      CPZ app (C++17, LVGL 9.5, CMake presets from cardputerzero-template)
    src/                    screens/, core/ (catalog, store, checker, flash, emu launcher), platform/ (fbdev pwrite, evdev keys, ALSA audio, subprocess)
    assets/                 icons, fonts (Montserrat 10/12/14; optional Source Han CJK), LICENSES
    app-builder.json        store metadata, 4 screenshots 320x170
  tools/                    fm1-emu vendor/verify script (fetch 0.6.0 arm64 tarball, sha256 0364a44c...),
                            catalog snapshot bundler, img->PPM converters, screenshot harness (Xvfb)
  helper/                   Python helpers shipped in .deb (rescue_download_mode.py, adapted from fm1_rescue.py
                            with full backup + read-only chip check; invoked only from Rescue screen with sudo -n)
  docs/                     research/DOSSIER.md, guides, CREDITS.md, ROADMAP.md, screenshots/
  site/                     landing page (static HTML/CSS, GitHub Pages)
  packaging/                debian/, PUBLISH.md, postinst (udev rule for 4c4a:8057, 1209:0001? read-only; desktop entry)
  tests/                    host tests (catalog filter logic, fwsc parser, identity parser, safety gates)
```

**Runtime pieces on CPZ (installed by the .deb, all inside `/usr/share/APPLaunch/...` or `/usr/lib/fm1-flasher/`)**
1. `fm1-flasher` — native CPZ LVGL app; writes `/dev/fb0` 320×170 (pwrite 108800 B, single writer under APPLaunch).
2. `fm1-emu`/`fm1-live` 0.6.0 arm64 binaries (vendored; MIT; sha256 pinned in build script + reported in About). Headless mode (`--bench`/`--shot`/`--record`/`--wav`) and under `xvfb-run` for interactive preview window — but interactive `fm1-live` uses X11 window; our app owns the framebuffer, so design decision below.
3. `helper/fm1_rescue_dl.py` (download-mode libusb via system `python3-usb` 1.2.1) — only for Rescue, run with sudo -n after explicit confirm. Optional in v1 if udev/root blocked; documented.
4. `catalog.json` snapshot + SQLite/JSON cache under `/var/lib/fm1-flasher/` (or `~/.local/share/fm1-flasher/`, user-writable; prefer user dir), downloaded packages cached under `<user>/fm1-flasher/packages/<sha256>.fwsc`.

**Emulator integration decision**
- v1 uses vendored `fm1-live` in **interactive** mode under Xvfb inside the app? No: simpler and deterministic is our own headless driver: run `fm1-live --fwsc PKG --record DIR --shot ...`? Those are batch modes (no input). For interactive preview with input we need either:
  - **(a)** `fm1-live` in its own X11 window under Xvfb, with our app acting as a thin input injector (`xdotool` exists on CPZ) and screenshotter; but our app cannot share `/dev/fb0` with another window, and Xvfb renders to a virtual buffer — we'd need to grab frames (xwd) and convert → doubled latency, extra CPU, ~80 MB RSS. Workable for v1 but clunky.
  - **(b) Rust sidecar** linking `fm1-core`+`fm1-soc` directly with shared-memory framebuffer + input/audio rings (no X11, no minifb/cpal; ~20 MB RSS, no Xvfb). Cleanest UX. Requires building aarch64 Rust on omarchy (need target std: install `rustup` or distro `rust-aarch64-unknown-linux-gnu`? check; or build sidecar on FogoPuter? no cargo there — build on omarchy with `cargo build --release --target aarch64-unknown-linux-gnu` after adding the std component; rustc here is Arch's 1.100.1, `rustup` absent → `pacman`/apt? verify during Phase 1; fallback: download official rustup toolchain for x86_64 host with aarch64 target, or cross via Zig/`cargo-xwin` not applicable).
  - **(c)** Port `fm1-core`+`fm1-soc` via C ABI? No.
  Plan: **Phase E1 = try (b) sidecar build; if Rust aarch64 std can't be installed within a day, fall back to (a) wrapping vendored `fm1-live` under Xvfb with xdotool + xwd capture**, hidden behind the same IPC interface so the app doesn't care.
- Panel rendering: 240×240 RGB565 → LVGL canvas in the 320×170 frame scaled to fit height (0.708 scale → 170×170) with side columns for CPZ control legend/labels; or 1:1 crop/scroll toggle. Store `240*240*2=115 KB` frames at 30 fps over shared memory is cheap.
- Input map on CPZ keyboard: 27 note keys (F3–G5) on the letter rows (documented on-screen legend), OCT−/OCT+ on Z/X, buttons `1..0` + `- =` on number row, encoders on arrows + `, .` + `[ ]`, MASTER pot on `M`+up/down, `Tab` toggles help legend.

**Firmware store logic**
- `catalog.json` fields we consume: `id, name, version, author, lic, repo, what, kind, chip, beta, pkg, sha256, size, product, ident, base, devices, externalInstall, linkOnly, notice, updated`.
- Snapshot bundled in the .deb (`/usr/lib/fm1-flasher/catalog.json`), provenance line with snapshot date + sha256; sync command reads Hub at most once per 24 h (user-triggered or automatic if >24 h old and online), sends `User-Agent: fm1-flasher/0.1 (Cardputer Zero; +repo URL)`. Merge: only keep entries present in new catalog (rule 4: drop removed).
- Compatibility rule (hard gate): `new` device accepts `chip == 'new'` or `'any'`; `old` accepts `'old'` or `'any'`. Unknown device: hide all chips except show neutral "any"; user can run checker first. `linkOnly` entries show "Open maker installer" info card with URL (no download/flash from app).
- Download: try `pkg` URL (if relative to hub, use hub URL only if maker release unavailable). Verify `sha256` and `size`; verify `product`/`ident` regex against extracted identity; then mark downloaded. Store keeps per-file verification log.
- Attribution: string "Firmware list: The Firmware Hub – thefirmwarehub.com (CC BY 4.0; filtered/reformatted)" in Store title/About; maker + repo per entry; `docs/CREDITS.md` and landing page.

**On-device checker**
- Transports, in order: (1) ALSA rawmidi ports → send `HS_QUERY` (and `HS_FULL` if 3-digit answer) → parse identity + flash + mode; (2) screen-reader HELLO on unknown ports (3 tries each, skip loopbacks); (3) USB descriptors scan via `/sys/bus/usb/devices` for `4c4a:8057` (WL80UBOOT1.00) / `1209:0001` / USB disk `WL82 UBOOT1.00` (`/sys/class/scsi_generic/*/device/model` vendor WL82); (4) download mode deep-check (Rescue screen only): libusb helper reads chip key+JEDEC, then returns.
- Chip status model: `chip_source = reported | rescue_read | catalog_assumed | user_set | unknown`; UI color: green reported/rescue, amber assumed/user_set, grey unknown. Any flash requires green/amber + chip match; unknown requires running checker or setting chip in Settings with warning.
- Persist last device state `~/.local/share/fm1-flasher/device.json`.

**Flashing**
- Native C++ ALSA rawmidi implementation of the `fm1_install.py` protocol (SysEx pack7/unpack7, request parsing, response, fast sector table CRC16/CRC32, serve loop with timeouts, exit codes). Host test: run against `fm1-live --usb` (emulated USB-MIDI device shows up on host) to prove the protocol end-to-end without hardware.
- Preconditions (hard): device discovered + identity matches package model (`FM-1`); package sha256 verified; package product matches device model; chip compatibility (device chip known or user-confirmed; catalog chip in allowed set); backup policy: first flash on a unit must be preceded by (a) `fm1_backup.py` object backup if firmware supports it (optional, post-flash backup if unavailable), and (b) recommended full-flash backup via Rescue (skip allowed only after explicit warning with checkbox "I understand no full backup exists").
- Flow: confirm with full package name → arm/start (`UPGRADE`) → loader wait → write (fast if loader answers 0x31; else classic) → progress → verify post-reboot identity equals package product or its prefix → PASS. On lost/timeout: state "device in update mode; replug and retry — install resumes" (fast protocol resumes). Never power-cycle twice into ROM boot reminder.
- M-VAVE stock quirks: Open-firmware arm (cmd 49/50) only when product is M-VAVE stock; installing community over stock: follow fm1_install rules.
- Rescue screen: instructions per firmware (REC for fm1-base; OCT−+OCT+ 5 s for Felucca/SLOOP; OCT− at power-on for stock update mode); detect; require backup: read full 1 MiB twice + compare sha256 → save to SD `~/fm1-flasher/backups/<date>-<identity>.bin`; only then allow write of chosen package region; verify readback sha256; restart.

**Landing page** (`site/`, deploy via GitHub Pages from `main`/`docs` or `gh-pages`):
- Hero: product name, one-liner, hero screenshot of CPZ app on device (real capture), badges (license, version, build).
- Sections: The problem (two flash chips, wrong firmware = silent save loss), Features grid (Store, Checker, Preview emulator, Safe flash, Rescue, Roadmap), Screenshots gallery (4–6 real 320×170 screens + emulator preview), Safety model (diagram chips→gates), Install (czdev store if published, .deb download, source build), Guides links, Firmware compatibility explainer table, Attribution & licences, Roadmap (Now/Next/Later/Ideas), Credits, Footer disclaimer (not affiliated with M-VAVE/Yamaha; FM-1 and DX7 trademarks of owners).
- Engineering: single static HTML + CSS (dark, OLED look like fretforge "Stage Dark"), no build step required, responsive, accessible, prints well; architecture diagram as inline SVG; images optimized.

## 4. Phases & deliverables

**Phase 0 — Decisions & ground truth (0.5 day)**
- Forest answers open questions Q1–Q7 below.
- Confirm Rust cross-build path for sidecar (E1); otherwise fallback (a).
- Confirm FM-1 availability for hardware tests.

**Phase 1 — Repo skeleton + core libraries (2–3 days)**
- `czdev new`-based scaffold (`cpz-new fm1-flasher` style) with our `-nostdinc` toolchain; host simulator target.
- Modules with host tests: `fwsc` identity parser, catalog model + filter rules + sha256 verify, device identity parser, chip compatibility gate, ALSA SysEx packet codec (pack7/unpack7/CRC16/sector table).
- Vendor `fm1-emu 0.6.0` arm64 tarball into build (sha256 pinned), helper script to fetch; `fm1-live --usb` end-to-end installer test harness on host.
- Deliverable: `make test` green; `docs/` skeleton.

**Phase 2 — Device I/O & checker (2–3 days)**
- LVGL shell with 6 screens + navigation (Esc short/long), settings persistence.
- ALSA rawmidi port discovery + HS handshake; `/sys` USB scan; (optional) Rescue deep-check helper.
- Host simulator fake-FM-1 backend to exercise every state (running/loader/download/absent, both chips, stock/community).
- Deliverable: Checker screen correctly reports every simulated state; Xvfb screenshots.

**Phase 3 — Store (2–3 days)**
- Bundled catalog snapshot; Store list UI with filters/search/beta/chip; detail view; download via HTTPS (curl subprocess or libcurl vendored), verify sha256+dentity, cache; sync gate 1/day + attribution.
- Deliverable: browse 517 entries offline snapshot; download+verify zp12/felucca in simulator; screenshots.

**Phase 4 — Emulator preview (3–5 days, highest risk)**
- Sidecar (b) with shm fb/input/audio IPC or fallback (a) wrapper: load package with `--flash-chip` matching device, render 240×240 → LVGL canvas, key mapping, audio to ES8389, snapshot PNG, WAV record (via fm1-emu `--record`/`--wav` if batch, or sidecar direct), slow-mo badge.
- Automated boot smoke test: boot N emulated ms, assert no halt/exception, panel non-blank, optional scripted key → audio non-silent; result stored per (package sha256, chip) so repeat flashes skip.
- Performance measurement on FogoPuter; if interactive preview too slow for usable input latency, default to "record 5 s preview + interactive slow mode optional".
- Deliverable: preview zp12 and felucca on FogoPuter; smoke test gates pass/fail correctly for old-chip firmware on new chip (salt-old should FAIL save check).

**Phase 5 — Flash wizard + Rescue (3–4 days)**
- Native installer port + preflight + confirmation + progress + verify; test against `fm1-live --usb`.
- Rescue helper (full backup, key/JEDEC check, write region, readback) with typed confirmation; udev rule; `sudo -n` gating; host test against emulator or dry-run.
- Real hardware session with forest's FM-1: read-only identity/chip first, then backup, then a benign flash round-trip (e.g. reflash same firmware), then a community firmware; evidence saved.
- Deliverable: end-to-end flash log + device screenshots; rescue backup file checked.

**Phase 6 — Landing page, guides, packaging, store publish (2–3 days)**
- `site/` landing page with real screenshots; README + guides + ROADMAP + CREDITS + CHANGELOG.
- `.deb` build via CPack (package `fm1-flasher`, desktop entry, icon generated via `generate_app_icon.py`, four 320×170 store screenshots, `app-builder.json`, `PUBLISH.md`).
- Install on FogoPuter via dpkg; verify APPLaunch entry/icon/launch; `prepublish_check.py`.
- Publish decision by forest: GitHub repo push + GitHub Pages + optional `czdev publish`.

**Phase 7 — Hardening (1–2 days)**
- Failure injection on simulated device (drop MIDI mid-write, wrong sha256, wrong identity, old-chip package on new chip, absent device, USB unplug) → UI messaging + logs.
- Memory/RSS budget measurement on FogoPuter with APPLaunch+app+sidecar; downscale if > ~150 MB combined.
- Final docs sweep, attribution check, licence files.

## 5. Acceptance criteria (v1)

1. On FogoPuter with FM-1 attached (or host simulator when hardware absent, clearly labelled): app launches from APPLaunch with icon; Checker shows exact identity/model/version/mode and flash chip (`0x856014`/`0xB36014`) with provenance badge; re-check works after replug.
2. Store lists firmwares filtered to the detected chip (only `new|any` for a new-chip FM-1; `old` never shown there), verified sha256, maker/licence/repo shown, Hub attribution visible in Store/About; catalog sync respects ≤1/day.
3. Preview: selected package boots in emulator with the device's flash part; FM-1 panel visible and controllable from CPZ keyboard; audio out on ES8389 (or muted by setting); slow-motion badge shown; snapshot saved; automated smoke test returns PASS for a good package and FAIL for an incompatible `chip:old` package when device is new.
4. Flash: preflight blocks any mismatch (chip/identity/model/sha); after explicit confirmation writes via fast/classic protocol, shows progress, reboots, and verifies new identity; simulated protocol test against `fm1-live --usb` passes on host; real FM-1 flash round-trip recorded with evidence.
5. Rescue: enters download mode, detects WL80UBOOT1.00, verifies key `0x980F` + JEDEC, full 1 MiB backup saved and hashed (two reads equal), restores stock V15/V16; simulated/host dry-run test passes; instructions cover REC/OCT−+OCT+/OCT− cases.
6. Landing page live with real screenshots, features, safety explainer, guides links, full roadmap, credits/attribution, disclaimers; repo has README, LICENSE(s), ROADMAP, CHANGELOG, docs/guides, PUBLISH.md; `prepublish_check.py` passes for the .deb; APPLaunch on FogoPuter shows the app and it launches.
7. All host unit tests pass; no regression to existing FogoPuter apps; APPLaunch service state restored after tests.

## 6. Verification strategy
- Host unit tests (C++/Python) for parsers, filters, gates, codec.
- Host simulator with fake FM-1 states for every screen; Xvfb screenshot harness → PNGs 320×170 for docs/store.
- Emulator protocol test: `fm1-live --usb` exposes USB-MIDI device on Linux; run our installer against it.
- Emulated firmware checks: `--bench/--shot/--wav` on real packages (zp12 new, felucca new, salt old) for PASS/FAIL gate calibration.
- Device verification on FogoPuter per `cardputer-zero-deployment-verification`: package installed (`dpkg -l`), binary exists, desktop entry/icon, settings dir; launch from APPLaunch; real FM-1 read-only probe first.
- No fabricated results: every claim tied to a command output; hardware-untested items listed explicitly.

## 7. Risks (top) & mitigations
- Real FM-1 hardware not yet attached → schedule hardware phase; read-only first; backup before write; dry-run on emulator USB.
- Emulator integration (Rust cross / sidecar IPC) is the riskiest engineering → Phase 4 spike first day; fallback (a).
- Performance: preview slow (~0.2–0.6×) → label, record mode, batch smoke test; document.
- CPZ RAM 446 MB total, free ~97–178 MB → measure combined RSS; sidecar lighter than fm1-live X11; disable preview audio buffer bloat; kill sidecar after preview.
- USB port/hub availability on FogoPuter → verify a free port and power; use external powered hub if needed.
- Hub ToS / attribution / licence compliance → built into Store UI + docs + landing.
- APT/root actions on device → only rescue path uses sudo; document; ask before installing packages.

## 8. Open questions for forest (need answers before/at start)
- **Q1** Is an FM-1 available to plug into FogoPuter's USB-A for live verification, and is it the new-chip unit? Can we do read-only probes now?
- **Q2** App/brand naming: keep "FM-1 Flasher" or a nicer name (e.g. "FirmForge", "FM-1 Deck", "SynthDeck")? Repo `NaustudentX18/<name>`?
- **Q3** Publish to the CardputerZero Application Store via `czdev publish` after acceptance, or personal build only? Push repo to GitHub + enable GitHub Pages?
- **Q4** Scope of v1 store: all Hub `new`+`any` firmwares (~452 incl. betas) with filter, or non-beta only first (~263 new/any non-beta) + "show betas" toggle? (Plan currently: show all with beta/untested badges and toggle; default show non-beta.)
- **Q5** Emulator preview default audio: on (ES8389 speaker) or muted until user presses play?
- **Q6** CJK UI (zh/ja) in v1 or English-only first?
- **Q7** Landing page domain/URL and design direction (dark OLED like fretforge Stage Dark vs other).

## 9. Immediate next step after acceptance
Phase 0: record answers, then scaffold repo and run the two first spikes in parallel: (a) Rust sidecar feasibility check on omarchy (`cargo` target aarch64 std), (b) `fm1-live --usb` + native ALSA installer host test. Report findings before Phase 1 proceeds.
