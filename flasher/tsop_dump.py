#!/usr/bin/env python3
"""Takes the last TSOP dump (rescue.py --dump) out of usblog.py's recording: tsop_dump.py USBLOG OUT.bin [IMAGE...]. IMAGE: compared with the first 256 KB."""
import re, sys

SIZE, PART = 0x100000, 0x40000


def main(log, out, *images):
    text = open(log, errors="replace").read()
    text = text[text.rfind("READER running"):]
    data, seen, bad = bytearray(b"\xff" * SIZE), set(), 0
    for m in re.finditer(r"T0 ([0-9a-f]{5}) ([0-9a-f]{64}) ([0-9a-f]{8})\b", text):
        offset, line = int(m[1], 16), bytes.fromhex(m[2])
        total = offset
        for b in line:
            total = ((total << 1 | total >> 31) & 0xFFFFFFFF) ^ b
        if total == int(m[3], 16):
            data[offset:offset + 32] = line
            seen.add(offset)
        else:
            bad += 1
    print(f"lines: {len(seen)} of {SIZE // 32}, {bad} with a bad checksum")
    if not seen:
        sys.exit("no dump")
    parts = [data[i:i + PART] for i in range(0, SIZE, PART)]
    for i in range(1, 4):
        n = sum(a != b for a, b in zip(parts[0], parts[i]))
        print(f"quarter {i + 1} against quarter 1: {n} bytes different")
    print(f"quarter 1: {parts[0].count(0xFF)} bytes FF, {parts[0].count(0)} bytes 00")
    for path in images:
        image = open(path, "rb").read()[:PART]
        flips = [(a, b) for a, b in zip(image, parts[0]) if a != b]
        print(f"{path}: {len(flips)} bytes different; bits 0 to 1: {sum((b & ~a).bit_count() for a, b in flips)}, 1 to 0: {sum((a & ~b).bit_count() for a, b in flips)}")
    open(out, "wb").write(data)
    print(f"saved {out}" + ("" if len(seen) == SIZE // 32 else " (missing lines are FF)"))


main(*sys.argv[1:])
