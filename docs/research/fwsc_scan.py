#!/usr/bin/env python3
"""Decode .fwsc package identity, flash entry and flash-chip compatibility by static analysis.

Usage: python3 fwsc_scan.py FILE.fwsc [FILE2.fwsc ...]
Prints one JSON value per file.
"""
import binascii
import hashlib
import json
import sys

KEEP, BLK, BLOCKS = 0x2F, 0x30, 20
JEDEC_OLD = 0x856014  # Puya P25Q80
JEDEC_NEW = 0xB36014  # UCUN UC25HQ80


def product_of(raw):
    if len(raw) < BLOCKS * BLK:
        return None
    return "".join(chr((m - i - 1) & 0xFF) for i in range(BLOCKS) if (m := raw[i * BLK + KEEP]) != 0x7D and m)


def logical_image(raw):
    out = bytearray()
    for i in range(BLOCKS):
        out += raw[i * BLK:i * BLK + KEEP]
    return bytes(out + raw[BLOCKS * BLK:])


def scan(path):
    raw = open(path, "rb").read()
    r = {"file": path, "size": len(raw), "sha256": hashlib.sha256(raw).hexdigest()}
    r["product"] = product_of(raw)
    r["logical_len"] = len(logical_image(raw))
    # header blocks after first 20: 0x2F every 0x30 too, up to the first block whose KEEP byte is 0x7D
    # count how many marker blocks exist (identity markers are in the first 20)
    r["has_loader_mark"] = b"FELUCCA-LOADER-1" in raw
    # try to find both JEDEC ids in the package payload (the app/loader usually embeds the allowlist)
    img = logical_image(raw)
    r["jedec_old_refs"] = img.count(JEDEC_OLD.to_bytes(4, "little")) + img.count(JEDEC_OLD.to_bytes(3, "big"))
    r["jedec_new_refs"] = img.count(JEDEC_NEW.to_bytes(4, "little")) + img.count(JEDEC_NEW.to_bytes(3, "big"))
    # Look at doc/UW header for embedded product identity strings
    r["ident_in_image"] = img[:0x2000].find((r["product"] or "").encode())
    return r


if __name__ == "__main__":
    for p in sys.argv[1:]:
        print(json.dumps(scan(p)))
