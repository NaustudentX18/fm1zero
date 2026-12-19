#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Charles Vestal (from fm1-x0x)
# Adapted for FM-1Zero (Cardputer Zero): self-contained download-mode rescue helper.
#
# Attribution: protocol, cipher maths, package layout and write policy are ported from
# fm1_rescue.py in fm1-base (SPDX-License-Identifier: MPL-2.0, Copyright (C) 2026
# Charles Vestal (from fm1-x0x)), which in turn follows FM-1-transporter's protocol
# (github.com/kurogedelic/FM-1-transporter, docs/PROTOCOL.md), verified on hardware.
# The JieLi flash loader (wl82loader.bin) is taken from github.com/kagaimiq/jl-uboot-tool
# at a pinned commit and checked against its sha256 before use.
#
# fm1_rescue_dl: talk to an FM-1 in the chip's mask-ROM UBOOT download mode
# ("WL80UBOOT1.00", USB VID:PID 4C4A:8057; it also enumerates as USB disk
# "WL82 UBOOT1.00" via SCSI bulk-only), read the chip key + flash JEDEC, back up
# the full 1 MiB flash, and restore a .fwsc package's app area [0x4000, end).
#
#   python3 -m venv ~/fm1-rescue && ~/fm1-rescue/bin/pip install pyusb libusb-package
#   sudo ~/fm1-rescue/bin/python fm1_rescue_dl.py info --wait 60
#   sudo ~/fm1-rescue/bin/python fm1_rescue_dl.py backup backup.bin --wait 60
#   sudo ~/fm1-rescue/bin/python fm1_rescue_dl.py restore FM-1_V15.fwsc --yes --wait 60
#
# On a Cardputer Zero (FogoPuter): python3 3.13, python3-usb 1.2.1 (import usb works)
# and libusb-1.0 are installed system-wide, so no venv is needed there.
#
# Subcommands:
#   info     read-only: read the chip key + flash JEDEC and print the chip name
#            (Puya P25Q80 for 0x856014, UCUN UC25HQ80 for 0xB36014)
#   backup   read-only: full 1 MiB flash read twice, compare sha256 of both reads,
#            save the verified image to OUT.bin
#   restore  choose the package boot head matched to the unit's flash head [0, 0x4000)
#            (or accept it via --head-offset), write only differing 4 KiB sectors in
#            [0x4000, end), erase + write + readback-verify each sector, final
#            full-image compare, then restart the FM-1 via CMD_RUN_APP.
#            Requires --yes.
#
# Safety policy (from upstream fm1_rescue.py):
#   - the boot head [0, 0x4000) (flash header, SPL, isd_config) is NEVER written;
#   - the chip key must be 0x980F and the flash JEDEC must be one of 0x856014 or
#     0xB36014 (both 1 MiB), otherwise nothing is written;
#   - the full flash is read twice and sha256-compared, and saved as a backup,
#     before any write;
#   - each written sector is read back and must equal the expected bytes;
#   - after writing, the whole flash must equal (package image + original tail).
#
# udev rule (tools/99-fm1zero.rules), so the helper can run without sudo:
#
#   SUBSYSTEM=="usb", ATTR{idVendor}=="4c4a", ATTR{idProduct}=="8057", MODE="0660", GROUP="plugdev", TAG+="uaccess"
#
# Install it with:
#
#   sudo install -m 0644 tools/99-fm1zero.rules /etc/udev/rules.d/99-fm1zero.rules
#   sudo udevadm control --reload-rules
#   sudo udevadm trigger --subsystem-match=usb
#
# and make sure your user is in the plugdev group (`sudo usermod -aG plugdev "$USER"`,
# then log in again) or is at a local seat so TAG+="uaccess" grants access. Without
# the rule, run the helper with sudo (on Linux the kernel usb-storage/usbhid driver
# is detached automatically when permitted).
#
# Requirements:
#   - Python 3 and pyusb (`import usb.core`, `import usb.util`) plus a libusb-1.0
#     backend (system libusb-1.0, or the pip `libusb-package` wheel).
#   - On a host without pyusb (e.g. an omarchy desktop), create the venv above or
#     install the system package (`python3-usb` on Debian/FogoPuter).
import argparse
import hashlib
import os
import struct
import sys
import time
import urllib.request

VID, PID = 0x4C4A, 0x8057
# M-VAVE's stock FM-1 packages, recognised by sha256 for display only.
STOCK = {"db1642b2b6fa5c2cccb11ffd13878068bb28601678d3644049f99dc40e7edb8a": "V15",    # FM-1_015
         "d017fb65e70aca97ee29d944470c3515a74581df5c0576bf70de917c7b2b61d5": "V16"}    # FM-1_016, 2026-10-23
LOADER_URL = ("https://raw.githubusercontent.com/kagaimiq/jl-uboot-tool/"
              "c32b28e7a04f873f526ba929cb1bae9f05442fe9/data/loaderblobs/usb/wl82loader.bin")
LOADER_SHA256 = "d41da6126760c9d66660bcc0cac8d27d221806c5e369a8036921efe68dca5376"
LOADER_ADDR, LOADER_ARG = 0x1C02000, 0x0001

FLASH_SIZE = 0x100000
FLASH_IDS = (0x856014, 0xB36014)     # Puya P25Q80 (stock), UCUN UC25HQ80 (newer units): both 1 MiB
CHIP_NAMES = {0x856014: "Puya P25Q80", 0xB36014: "UCUN UC25HQ80"}
APP_MAX = 0xE0000          # the .fwsc flash entry is raw flash [0, end): V15 0x93000, V16 0xA9000
WRITE_MIN = 0x4000         # flash header, SPL, isd_config: never written
SECTOR = 0x1000
IO = 512

# ROM UBOOT1.00
CMD_WRITE_MEMORY, CMD_READ_MEMORY, CMD_JUMP = 0xFB06, 0xFD07, 0xFB08
# loader
CMD_ERASE_SECTOR, CMD_WRITE_FLASH, CMD_READ_FLASH = 0xFB01, 0xFB04, 0xFD05
CMD_READ_KEY, CMD_GET_ONLINE_DEVICE, CMD_RUN_APP = 0xFC09, 0xFC0A, 0xFC0C


class Fail(Exception):
    pass


# ------------------------------------------------------------------ maths ---
def crc16(data, crc=0):
    """CRC-16/XMODEM (poly 0x1021, no reflection)"""
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


MAGIC = bytes([0xC3, 0xCF, 0xC0, 0xE8, 0xCE, 0xD2, 0xB0, 0xAE,
               0xC4, 0xE3, 0xA3, 0xAC, 0xD3, 0xF1, 0xC1, 0xD6])


def crc_cipher(buf):
    """JieLi's CrcDecode cipher, key 0xFFFFFFFF (in place)"""
    crc = crc16(b"\xFF\xFF", 0xFFFF)
    for i in range(len(buf)):
        crc = crc16(MAGIC[i % 16:i % 16 + 1], crc)
        buf[i] ^= crc & 0xFF


def enc(buf, key=0xFFFF):
    """JieLi ENC stream cipher (in place)"""
    for i in range(len(buf)):
        buf[i] ^= key & 0xFF
        key = ((key << 1) ^ (0x1021 if key & 0x8000 else 0)) & 0xFFFF


# ---------------------------------------------------------------- package ---
def package_flash_image(raw):
    """The .fwsc's type-0 entry: raw flash [0, the end of its app area). The logical image is
    the .fwsc without the marker byte after each of its first 20 0x2F-byte blocks; it starts
    with a 0x40-byte header and a list of 0x50-byte entries, each ENC'd."""
    logical = bytearray()
    for i in range(20):
        logical += raw[i * 0x30:i * 0x30 + 0x2F]
    logical += raw[20 * 0x30:]
    if len(logical) < 0x40:
        raise Fail("not an FM-1 package (too short)")
    hdr = bytearray(logical[0:0x40])
    enc(hdr)
    n = struct.unpack_from("<H", hdr, 8)[0]
    if hdr[16:22] != b"AC791N" or not 0 < n < 16:
        raise Fail("not an FM-1 package (header)")
    for i in range(n):
        if 0x40 + (i + 1) * 0x50 > len(logical):
            raise Fail("not an FM-1 package (truncated entry list)")
        e = bytearray(logical[0x40 + i * 0x50:0x40 + (i + 1) * 0x50])
        enc(e)
        typ, _, dcrc, _, off, size = struct.unpack_from("<HHHHII", e, 0)
        if typ == 0:
            data = bytes(logical[off:off + size])
            if len(data) != size or crc16(data) != dcrc:
                raise Fail("package flash entry: bad CRC")
            return data
    raise Fail("package has no flash entry")


# -------------------------------------------------------------- transport ---
class Bot:
    """USB mass storage bulk-only transport: one SCSI-style command per call."""

    def __init__(self, dev, usb):
        self.dev, self.usb, self.tag = dev, usb, 1
        cfg = dev.get_active_configuration() if self._configured() else None
        if cfg is None:
            dev.set_configuration()
            cfg = dev.get_active_configuration()
        intf = cfg[(0, 0)]
        self.intf = intf.bInterfaceNumber
        util = usb.util
        self.ep_out = util.find_descriptor(intf, custom_match=lambda e: util.endpoint_direction(
            e.bEndpointAddress) == util.ENDPOINT_OUT and util.endpoint_type(e.bmAttributes) == util.ENDPOINT_TYPE_BULK)
        self.ep_in = util.find_descriptor(intf, custom_match=lambda e: util.endpoint_direction(
            e.bEndpointAddress) == util.ENDPOINT_IN and util.endpoint_type(e.bmAttributes) == util.ENDPOINT_TYPE_BULK)
        if self.ep_out is None or self.ep_in is None:
            raise Fail("no bulk endpoints")
        util.claim_interface(dev, self.intf)

    def _configured(self):
        try:
            self.dev.get_active_configuration()
            return True
        except self.usb.core.USBError:
            return False

    def reset_recovery(self):
        """Bulk-only mass storage reset, then clear both halts (what a host does after a stall)."""
        try:
            self.dev.ctrl_transfer(0x21, 0xFF, 0, self.intf, None, timeout=2000)
        except self.usb.core.USBError:
            pass
        for ep in (self.ep_in, self.ep_out):
            try:
                self.dev.clear_halt(ep)
            except self.usb.core.USBError:
                pass

    def xfer(self, cdb, data_out=None, n_in=0, timeout=5000):
        tag = self.tag
        self.tag = (self.tag + 1) & 0xFFFFFFFF
        length = len(data_out) if data_out is not None else n_in
        flags = 0x80 if n_in else 0x00
        cbw = struct.pack("<4sIIBBB", b"USBC", tag, length, flags, 0, len(cdb)) + bytes(cdb).ljust(16, b"\0")
        self.ep_out.write(cbw, timeout)
        got = b""
        if data_out is not None and len(data_out):
            self.ep_out.write(bytes(data_out), timeout)
        elif n_in:
            got = bytes(self.ep_in.read(n_in, timeout))
        csw = bytes(self.ep_in.read(13, timeout))
        sig, ctag, _, status = struct.unpack("<4sIIB", csw)
        if sig != b"USBS" or ctag != tag:
            raise Fail(f"bad status block ({csw.hex()})")
        if status != 0:
            raise Fail(f"command failed (status {status})")
        return got


def cdb_for(cmd, args=b""):
    return (struct.pack(">H", cmd) + bytes(args)).ljust(16, b"\xFF")


# ----------------------------------------------------------------- device ---
class Uboot:
    def __init__(self, bot):
        self.bot = bot

    def inquiry(self):
        r = self.bot.xfer(bytes([0x12, 0, 0, 0, 36, 0]), n_in=36)
        return r[8:16].decode(errors="replace").strip(), r[16:32].decode(errors="replace").strip()

    def cmd(self, cmd, args=b""):
        r = self.bot.xfer(cdb_for(cmd, args), n_in=16)
        if struct.unpack(">H", r[0:2])[0] != cmd:
            raise Fail(f"command {cmd:04X} answered as {r[0:2].hex()}")
        return r[2:]

    def write_block(self, cmd, addr, data):
        args = struct.pack(">IH", addr, len(data)) + b"\0" + struct.pack("<H", crc16(data))
        self.bot.xfer(cdb_for(cmd, args), data_out=data)

    def start_loader(self, blob):
        for off in range(0, len(blob), IO):                  # shipped already ciphered: send raw
            self.write_block(CMD_WRITE_MEMORY, LOADER_ADDR + off, blob[off:off + IO])
        self.cmd(CMD_JUMP, struct.pack(">IH", LOADER_ADDR, LOADER_ARG))

    def chip(self):
        p = self.cmd(CMD_READ_KEY, struct.pack(">I", 0x00AC6900))
        k = bytearray([p[5], p[4]])
        crc_cipher(k)
        key = k[0] | k[1] << 8
        p = self.cmd(CMD_GET_ONLINE_DEVICE)
        return key, p[0], struct.unpack_from("<I", p, 2)[0]

    def read(self, addr, n):
        out = bytearray()
        while len(out) < n:
            k = min(IO, n - len(out))
            out += self.bot.xfer(cdb_for(CMD_READ_FLASH, struct.pack(">IH", addr + len(out), k)), n_in=k)
        return bytes(out)

    def write_sector(self, addr, data, end):
        if addr < WRITE_MIN or addr >= end or end > APP_MAX or addr % SECTOR or len(data) != SECTOR:
            raise Fail(f"refusing to write {addr:#x}")
        self.cmd(CMD_ERASE_SECTOR, struct.pack(">I", addr))
        for off in range(0, SECTOR, IO):
            self.write_block(CMD_WRITE_FLASH, addr + off, data[off:off + IO])
        if self.read(addr, SECTOR) != data:
            raise Fail(f"sector {addr:#07x} did not verify")

    def run_app(self):
        try:
            self.cmd(CMD_RUN_APP, struct.pack(">I", 1))
        except Exception:
            pass                                             # it may reset before it answers


# ------------------------------------------------------------------- flow ---
def open_chip(dev, loader, say=print):
    """Detect the WL82 UBOOT, upload the loader, read key + JEDEC, verify FM-1 chip/flash.
    Returns (key, type, jedec, chip_name)."""
    vendor, product = dev.inquiry()
    say(f"  device: {vendor} {product}")
    if vendor != "WL82":
        raise Fail(f"not a WL82 UBOOT ({vendor!r})")
    dev.start_loader(loader)
    key, typ, fid = dev.chip()
    say(f"  chip key {key:04X}, flash type {typ}, id {fid:06X}")
    if (key, typ) != (0x980F, 3) or fid not in FLASH_IDS:
        raise Fail("this is not the FM-1's chip and flash (expected key 980F, type 3, id 856014 or B36014); "
                   "nothing written")
    return key, typ, fid, CHIP_NAMES[fid]


def read_flash_twice(dev, say=print):
    """Read the full 1 MiB flash twice and compare sha256. Returns the verified bytes."""
    say("  reading the whole flash (pass 1) ...")
    t0 = time.time()
    first = dev.read(0, FLASH_SIZE)
    s1 = hashlib.sha256(first).hexdigest()
    say(f"    pass 1: {time.time() - t0:.1f} s, sha256 {s1}")
    say("  reading the whole flash (pass 2) ...")
    t1 = time.time()
    second = dev.read(0, FLASH_SIZE)
    s2 = hashlib.sha256(second).hexdigest()
    say(f"    pass 2: {time.time() - t1:.1f} s, sha256 {s2}")
    if len(first) != FLASH_SIZE or len(second) != FLASH_SIZE:
        raise Fail(f"short flash read ({len(first)}, {len(second)} bytes)")
    if s1 != s2 or first != second:
        raise Fail("the two full-flash reads differ (unstable bus); nothing written")
    return first


def cmd_info(bot, loader, args, say=print):
    """Read-only: key + JEDEC, print chip name."""
    dev = Uboot(bot)
    key, typ, fid, name = open_chip(dev, loader, say)
    say(f"  chip: {name} (JEDEC 0x{fid:06X})")
    say("  read-only: nothing written")
    return 0


def cmd_backup(bot, loader, args, say=print):
    """Read-only: full 1 MiB flash read twice, compare sha256, save file."""
    dev = Uboot(bot)
    key, typ, fid, name = open_chip(dev, loader, say)
    say(f"  chip: {name} (JEDEC 0x{fid:06X})")
    image = read_flash_twice(dev, say)
    try:
        with open(args.out, "wb") as f:
            f.write(image)
    except OSError as e:
        raise Fail(f"cannot write {args.out}: {e}")
    say(f"  backup saved: {args.out} ({len(image)} bytes, sha256 {hashlib.sha256(image).hexdigest()})")
    return 0


def cmd_restore(bot, loader, args, say=print):
    """Restore PACKAGE.fwsc app area [0x4000, end) and restart."""
    if not args.yes:
        raise Fail("restore is destructive: pass --yes after reviewing the plan")
    try:
        raw = open(args.package, "rb").read()
    except OSError as e:
        raise Fail(f"cannot read {args.package}: {e}")
    pkg_sha = hashlib.sha256(raw).hexdigest()
    stock_name = STOCK.get(pkg_sha)
    image = package_flash_image(raw)
    if len(image) % SECTOR or not WRITE_MIN < len(image) <= APP_MAX:
        raise Fail(f"{args.package}: unexpected flash entry size ({len(image):#x})")
    pkg_name = stock_name or os.path.basename(args.package)
    say(f"  package: {pkg_name} (sha256 {pkg_sha})")
    if stock_name is None:
        say("  note: not M-VAVE's stock V15/V16 file; using the package's own flash image")
    say(f"  package flash area: [0, {len(image):#x}), protected head [0, {WRITE_MIN:#x}) never written")

    dev = Uboot(bot)
    key, typ, fid, name = open_chip(dev, loader, say)
    say(f"  chip: {name} (JEDEC 0x{fid:06X})")

    # Full 1 MiB backup first (two reads, sha256-compared), saved beside the package.
    now = read_flash_twice(dev, say)
    backup_dir = os.path.dirname(os.path.abspath(args.package))
    backup_path = os.path.join(backup_dir, time.strftime("fm1-backup-%Y%m%d-%H%M%S.bin"))
    try:
        with open(backup_path, "wb") as f:
            f.write(now)
    except OSError as e:
        raise Fail(f"cannot write backup {backup_path}: {e}; nothing else written")
    say(f"  backup saved: {backup_path}")

    # Head selection: by default the unit's protected head [0, 0x4000) must equal the
    # package's head. --head-offset N compares only [N, 0x4000); N == 0x4000 accepts any
    # package head (the head itself is never written in either case).
    if args.head_offset is not None:
        ho = args.head_offset
        if ho < 0 or ho > WRITE_MIN:
            raise Fail(f"--head-offset {ho:#x} out of range [0, {WRITE_MIN:#x}]")
        if ho == WRITE_MIN:
            say("  warning: --head-offset 0x4000 skips the boot-head check entirely")
        else:
            if image[ho:WRITE_MIN] != now[ho:WRITE_MIN]:
                raise Fail(f"unit head [{ho:#x}, {WRITE_MIN:#x}) does not match the package's head; not writing")
            if ho:
                say(f"  warning: boot head [{ho:#x}, {WRITE_MIN:#x}) matches; bytes [0, {ho:#x}) not checked (never written)")
            else:
                say("  boot head matches the unit's flash head [0, 0x4000)")
    else:
        if image[:WRITE_MIN] != now[:WRITE_MIN]:
            raise Fail("the protected head [0, 0x4000) of the flash does not match this package's head: "
                       "not writing; pass --head-offset to accept a different head, or use the package that matches this unit")
        say("  boot head matches the unit's flash head [0, 0x4000)")

    end = len(image)
    diff = [a for a in range(WRITE_MIN, end, SECTOR) if image[a:a + SECTOR] != now[a:a + SECTOR]]
    say(f"  {len(diff)} of {end // SECTOR} firmware sectors differ from {pkg_name}")
    if not diff:
        say("  flash already matches the package: nothing to write")
        return 0

    # High to low: start-up code low in the app area is the last thing replaced if the write is cut short.
    for i, a in enumerate(reversed(diff)):
        for attempt in range(3):
            try:
                dev.write_sector(a, image[a:a + SECTOR], end)
                break
            except Fail as e:
                if attempt == 2:
                    raise Fail(f"{e}; the FM-1 is still in update mode: run the script again")
        say(f"\r  writing {i + 1}/{len(diff)}", end="")
    say("")
    say("  final read ...")
    # Only [WRITE_MIN, end) is expected to equal the package: the protected head [0, WRITE_MIN)
    # and the tail [end, FLASH_SIZE) must still hold the unit's original bytes.
    expect = now[:WRITE_MIN] + image[WRITE_MIN:end] + now[end:]
    final = dev.read(0, FLASH_SIZE)
    if final != expect:
        bad = [a for a in range(0, FLASH_SIZE, SECTOR) if final[a:a + SECTOR] != expect[a:a + SECTOR]]
        raise Fail("final read differs in sectors " + " ".join(f"{a:#07x}" for a in bad)
                   + "; run the script again")
    say(f"  flash now holds {pkg_name}. Restarting the FM-1 ...")
    dev.run_app()
    say("  done")
    return 0


# --------------------------------------------------------------- utilities ---
def get_loader(path):
    if path:
        try:
            blob = open(path, "rb").read()
        except OSError as e:
            raise Fail(f"cannot read loader {path}: {e}")
    else:
        print("downloading JieLi's flash loader (wl82loader.bin) ...", flush=True)
        with urllib.request.urlopen(LOADER_URL, timeout=30) as r:
            blob = r.read()
    if hashlib.sha256(blob).hexdigest() != LOADER_SHA256:
        raise Fail("wl82loader.bin: unexpected contents (sha256 mismatch)")
    return blob


def backend(usb):
    """libusb: pip's libusb-package (no Homebrew needed), else the system's or Homebrew's"""
    try:
        import libusb_package
        b = libusb_package.get_libusb1_backend()
        if b is not None:
            return b
    except ImportError:
        pass
    import usb.backend.libusb1 as lb
    for path in (None, "/opt/homebrew/lib/libusb-1.0.dylib", "/usr/local/lib/libusb-1.0.dylib"):
        b = lb.get_backend() if path is None else (lb.get_backend(find_library=lambda _: path)
                                                   if os.path.exists(path) else None)
        if b is not None:
            return b
    raise Fail("libusb not found: install libusb-1.0 or pip install libusb-package")


def open_device(usb, timeout):
    """Wait for 4C4A:8057 and take it from the host's mass storage driver."""
    print("waiting for the FM-1 in update mode (switch it on, or wait for it to cycle) ...", flush=True)
    print("  if it starts normally: hold REC while you switch it on, or, on a firmware with a countdown")
    print("  (X0X, MONK-1), hold OCT- and OCT+ until the countdown ends and the screen goes black")
    be = backend(usb)
    t0 = time.time()
    while time.time() - t0 < timeout:
        dev = usb.core.find(idVendor=VID, idProduct=PID, backend=be)
        if dev is not None:
            print(f"found it after {time.time() - t0:.1f} s", flush=True)
            try:
                try:
                    if dev.is_kernel_driver_active(0):
                        dev.detach_kernel_driver(0)
                except (NotImplementedError, usb.core.USBError) as e:
                    if getattr(e, "errno", None) not in (None, 2):
                        print(f"  (could not detach host driver: {e})")
                bot = Bot(dev, usb)
                try:
                    Uboot(bot).inquiry()
                except Exception:
                    bot.reset_recovery()
                return bot
            except Exception as e:
                print(f"  could not open it ({e}); waiting for the next cycle")
                time.sleep(1.0)
                continue
        time.sleep(0.02)
    raise Fail("the FM-1 did not appear in update mode")


def parse_int(s):
    try:
        return int(s, 0)
    except ValueError:
        raise argparse.ArgumentTypeError(f"invalid integer: {s!r}")


def main(argv=None):
    ap = argparse.ArgumentParser(
        prog="fm1_rescue_dl.py",
        description="FM-1 download-mode rescue helper (WL80UBOOT1.00 / 4C4A:8057) over libusb.",
        epilog="udev rule: install tools/99-fm1zero.rules in /etc/udev/rules.d/ (see module docstring).",
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_info = sub.add_parser("info", help="read-only: key + JEDEC, print chip name")
    p_info.add_argument("--wait", type=float, default=120, help="seconds to wait for the FM-1 (default 120)")
    p_info.add_argument("--loader", metavar="PATH", help="a local wl82loader.bin instead of downloading it")
    p_info.set_defaults(func=cmd_info)

    p_bak = sub.add_parser("backup", help="read-only: full 1 MiB read twice, compare sha256, save file")
    p_bak.add_argument("out", metavar="OUT.bin", help="output backup file (1 MiB)")
    p_bak.add_argument("--wait", type=float, default=120, help="seconds to wait for the FM-1 (default 120)")
    p_bak.add_argument("--loader", metavar="PATH", help="a local wl82loader.bin instead of downloading it")
    p_bak.set_defaults(func=cmd_backup)

    p_res = sub.add_parser("restore", help="restore PACKAGE.fwsc app area [0x4000, end) and restart")
    p_res.add_argument("package", metavar="PACKAGE.fwsc", help=".fwsc firmware package to restore")
    p_res.add_argument("--yes", action="store_true", help="required: confirm the destructive write")
    p_res.add_argument("--head-offset", type=parse_int, default=None, metavar="N",
                       help="compare only the top head bytes [N, 0x4000) (N=0x4000 accepts any package "
                            "head); the head is never written")
    p_res.add_argument("--wait", type=float, default=120, help="seconds to wait for the FM-1 (default 120)")
    p_res.add_argument("--loader", metavar="PATH", help="a local wl82loader.bin instead of downloading it")
    p_res.set_defaults(func=cmd_restore)

    args = ap.parse_args(argv)

    if args.wait < 0:
        print("fm1_rescue_dl: --wait must be >= 0", file=sys.stderr)
        return 2
    try:
        try:
            import usb.core
            import usb.util
        except ImportError:
            raise Fail("pyusb is missing: pip install pyusb libusb-package (or apt install python3-usb)")
        loader = get_loader(args.loader)
        bot = open_device(usb, args.wait)
        try:
            return args.func(bot, loader, args, say=lambda *a, **k: print(*a, **k, flush=True))
        finally:
            try:
                usb.util.dispose_resources(bot.dev)
            except Exception:
                pass
    except Fail as e:
        print(f"fm1_rescue_dl: {e}", file=sys.stderr)
        return 1
    except OSError as e:
        print(f"fm1_rescue_dl: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
