# FM-1Zero Attribution and Licences

FM-1Zero's own code is MIT licensed (author: forest, GitHub
`NaustudentX18`; repository `https://github.com/NaustudentX18/fm1zero`).
It also consumes a CC BY 4.0 catalogue, a vendored MIT emulator, and
firmwares whose licences belong to their makers. This page lists the rules and
notices that apply.

## The Firmware Hub catalogue

The store uses the machine-readable catalogue from
[The Firmware Hub](https://thefirmwarehub.com) (`catalog.json`). The bundled
snapshot has 517 entries and is dated 2026-12-19 06:03 UTC. The catalogue is
licensed CC BY 4.0; the attribution required by its `license` block is:

> Firmware list: The Firmware Hub - thefirmwarehub.com (CC BY 4.0; filtered and reformatted)

Show that line wherever the catalogue is presented (the landing page, this
repository's README, the store/about surface). The Hub's terms also say to
name The Firmware Hub with its address so the link works where links work; on
a device with no browser, write the address where people see it.

Rules FM-1Zero follows:

- **Read the catalogue at most once a day.** The snapshot is bundled so the app
  works offline. Any refresh must be gated to at most one fetch per 24 hours
  and must identify itself with the
  `fm1zero/0.1 (Cardputer Zero; https://github.com/NaustudentX18/fm1zero)` User-Agent.
- **Credit and note changes.** Keep the attribution line and make clear that
  FM-1Zero filters and reformats the list rather than republishing it as the
  original file.
- **Name each maker and link its repository.** Each entry carries an author and
  repo. The detail screen shows maker, kind, version and licence; the full repo
  URL is resolved from the catalogue.
- **SHA-256 is required.** A downloaded package is accepted only when its
  SHA-256 matches the catalogue value. A mismatch removes the partial file and
  reports a rejection.
- **Never offer `chip: old` on a new-chip unit.** New units accept `new` or
  `any`; old units accept `old` or `any`; unknown chips see `any` only. This is
  enforced in the store filter and again before flashing.
- **Do not redistribute firmware binaries in this repository.** FM-1Zero
  downloads packages from the URL in the catalogue and verifies them locally.

Card texts and pictures belong to their makers (their `fmhub.json` files and
repositories), not to the catalogue licence. If a card or image is reused,
credit the maker and link the repository.

## fm1-emu (vendored, MIT)

FM-1Zero preview uses the unmodified linux-arm64 binaries of
[`joakimeriksson/fm1-emu`](https://github.com/joakimeriksson/fm1-emu) release
v0.6.0:

- Archive: `fm1-emu-0.6.0-linux-arm64.tar.gz`
- Archive SHA-256: `0364a44c12c3e3e5f826b89a6ed8077cdf955ddb7cf12a469b33bf73f32cbf33`
- `fm1-live` SHA-256: `1b055a8e9d05b9bb4dfe9b259661288b89551a980f8eecd2bf0badf3d204a520`
- `fm1-emu` SHA-256: `c26bc533f707bc29865044d03567138b8553f6a59a9f372d267593e71e59a5ff`

Upstream licence notice:

```text
MIT License

Copyright (c) 2026 Joakim Eriksson

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

The emulator is an inspection preview only. It runs at roughly 0.2-0.6x real
time on the Cardputer Zero, and a preview pass is not evidence that a firmware
is suitable for a given unit.

## Rescue helper (tools/fm1_rescue_dl.py, MPL-2.0)

The download-mode helper is adapted for FM-1Zero from `fm1_rescue.py` in
fm1-base (SPDX-License-Identifier: MPL-2.0, Copyright (C) 2026 Charles Vestal
(from fm1-x0x)), which in turn follows the protocol documented by
kurogedelic/FM-1-transporter (`docs/PROTOCOL.md`), verified on hardware. The
JieLi flash loader (`wl82loader.bin`) comes from kagaimiq/jl-uboot-tool at a
pinned commit and is checked against its SHA-256 before use. Keep the SPDX
header and this credit with any copy of the helper. It is not MIT like the rest
of FM-1Zero's own code.

## Firmware licences

Individual firmwares are not part of FM-1Zero and are not covered by its MIT
licence. Each entry's licence is shown on the detail screen and belongs to its
maker; check the maker's repository before using or redistributing a package.
FM-1Zero only downloads the package URL listed by the Hub and verifies its
SHA-256.

## Trademark and affiliation

FM-1Zero is unofficial. It is not affiliated with, endorsed by or sponsored by
M-VAVE. FM-1 is a trademark of M-VAVE. All firmware names, card text and
screenshots belong to their respective makers. The Firmware Hub name and
address are credited as required by its catalogue licence.

## Third-party assets

The app bundle includes LVGL, FreeType/SDL dependencies and font assets under
their own licences. See `assets/fonts/LICENSE.txt` and the package's
`third-party-assets-license.txt` for those notices. Own code and documentation
in this repository are MIT licensed.
