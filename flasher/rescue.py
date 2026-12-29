#!/usr/bin/env python3
"""Builds the rescue area for the Modxo's flash (modxo/modxo/include/modxo/rescue.h): all that a console with an empty TSOP needs.

  rescue.py IMAGE OUT.uf2 [options]

  --erase-and-write      it ERASES AND WRITES the TSOP. Without this the console runs the flasher's check only: nothing is erased or written
  --board BOARD          the whole dongle in one file: the firmware and the program for the TV (out/app/tsop_rescue_BOARD.bin) in front of the area
  --mcpx 1.0|1.1|all     which consoles the image is for: 1.0 (only the oldest boards), 1.1 (console 1.1 to 1.4), all (most mod BIOSes). Known images need no option
  --name TEXT            what the TV calls the image, at most 31 characters; else the file's name
  --and IMAGE2           another BIOS for other consoles, up to two times: say 4034 for the 1.0, 4817 for 1.1 to 1.3 and 5713 for the 1.4. The program on the TV takes the one
                         that fits the console. --and-name TEXT for each; which consoles an unknown one is for follows from the others
  --dump                 check only: also prints the TSOP's contents on the Modxo's USB, 1 minute more (usblog.py, then tsop_dump.py)
  --no-long-route        never try it
  --loop, --long         for tests: on a 1.1 to 1.4 the loop route, or the long one, comes first
  --pull DELAY,LENGTH    ms, for tests: when the short route pulls D0 low, and for how long. Else the program on the TV goes by the console's MCPX (app/main.cpp)

IMAGE: the stock BIOS, 256 KB, or 1 MB that is the same 256 KB four times. The X-codes are OXOS's (they only jump relatively and never read the flash), with another jump at RAM 0.
"""
import argparse, hashlib, os, struct, sys, zlib
import decoy

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
FLASH, LOADER, HEADER, PROGRAM, END = 0x10100000, 0x40000, 0x40800, 0x43C00, 0x47000
PROGRESS = 0x1000  # behind it: progress.h's sector, empty
HEADERS, IMAGES = (HEADER, 0x40A00, 0x40B00), (0, 0x48000, 0x88000)  # up to three BIOSes, for different consoles; the later ones behind progress.h's sector (rescue.h)
# SHA-256 of 256 KB retail images, first digits: 4817 to 5838 from OXOS spec stock/21; 3944 and 4034 only from files of 1 MB, four equal copies
KNOWN = {"af9b28f4": ("Microsoft 3944", "1.0"), "61e96cbe": ("Microsoft 4034", "1.0"), "17fa24f0": ("Microsoft 4817", "1.1"), "f8b77144": ("Microsoft 5101", "1.1"), "d4873903": ("Microsoft 5530", "1.1"), "fcde15fd": ("Microsoft 5713", "1.1"),
         "148d279b": ("Microsoft 5838", "1.6")}
OPTION_NO_LONG, OPTION_NOT_KNOWN, OPTION_NO_FOCUS, OPTION_LOOP, OPTION_LONG = 2, 4, 8, 16, 32  # app/main.cpp. NOT_KNOWN: not one of KNOWN. NO_FOCUS: see ENCODER
# Which video encoder a stock BIOS can use: 60 (3944, 4034) and 70 (4817) here: Conexant only, consoles up to 1.3. 80 (5101, 5530, 5713): it asks an input of the MCPX (port
# 80CE, bit 5) whether the console has a Focus (1.4), and hangs in its X-codes if the answer is wrong, as on a 1.1 (measured with 5713). app/main.cpp asks as well
ENCODER = 0x78
MCPX = {"1.0": 0x10, "1.1": 0x11, "all": 0xFF}
RAM_LIST = 0x42000  # for the fast route (1.0): what the program on the TV puts into RAM: address, length, bytes (up to a multiple of 4); address FFFFFFFF ends it
EARLY_PULL = 5, 7000  # 0.1 us: D0 low after the reset, while the chipset reads its settings (docs/how-it-works.md, "Fast route")
START_OF_IMAGE = bytes.fromhex("090000ff080000ff")  # every BIOS seen so far
XCODES, XCODES_END = 0x4233F, 0x43000  # where MCPX 1.1 lands
XCODES_1_0 = 0x43000  # for MCPX 1.0: the Modxo gives these from the first address below 10000000 that is read from it (rescue.c)
XCODES_DECOY = 0x46000  # decoy.py
CHECK, WRITE, ANSWERED, CONFIRM = 3, 4, 0x100, 0x45534152  # tsop_flasher.cpp
RP2040 = 0xE48BFF56


def xcodes():
    data = open(os.path.join(ROOT, "oxos/build/kernel/quiet/bios_256k.bin"), "rb").read()
    codes, at = [], 0x80
    while True:
        code = struct.unpack_from("<BII", data, at)
        codes.append(code)
        at += 9
        if code[0] == 0xEE:
            break
    # Their end: mov eax, FFFC1000; jmp eax at RAM 0.
    assert codes[-3:-1] == [(3, 0, 0xFC1000B8), (3, 4, 0x90E0FFFF)], "OXOS's X-codes have changed"
    jump = b"\xb8" + struct.pack("<I", 0x90000000 + LOADER) + b"\xff\xe0\x90"
    codes[-3:-1] = [(3, 0, struct.unpack("<I", jump[:4])[0]), (3, 4, struct.unpack("<I", jump[4:])[0])]
    # X-codes 17 and 18: "not a 1.6: go on at 1B2" and "go to the 1.6 program", which is not here. Both go on at 1B2.
    assert codes[17] == (8, 0xD0, 0x90) and codes[18] == (9, 0, 0x60D5), "OXOS's 1.6 test has changed"
    codes[18] = (9, 0, 0x87)
    for i, (op, a, b) in enumerate(codes):  # every jump lands on an X-code
        if op in (8, 9):
            distance = struct.unpack("<i", struct.pack("<I", b))[0]
            target = (i + 1) * 9 + distance
            assert target % 9 == 0 and 0 <= target < len(codes) * 9, f"X-code {i} jumps out"
        if op == 2:
            assert a < 0xFF000000 or a >= 0xFF000000 + 0x1000000, f"X-code {i} reads the flash"
    return b"".join(struct.pack("<BII", *code) for code in codes)


def xcodes_1_0():
    """They run at some address above 64 MB, so the memory limit (host bridge 84) must never be more."""
    codes = bytearray(xcodes())
    for at in range(0, len(codes), 9):
        if codes[at:at + 5] == b"\x04\x84\0\0\x80":
            codes[at + 5:at + 9] = struct.pack("<I", 0x03FFFFFF)
    return bytes(codes)


def ram_list():
    """The vector table at 0 (all of it to 0000:0400), its handler, and the X-codes for stock BIOSes (decoy.py)."""
    items = [(0x400, open(os.path.join(ROOT, "out/flasher/rescue_loader.bin"), "rb").read()[0x600:0x700])]
    items += [(address, decoy.in_ram(address)) for address in decoy.RAM]
    out = b"".join(struct.pack("<II", address, len(data)) + data + bytes(-len(data) % 4) for address, data in items)
    return out + struct.pack("<II", 0xFFFFFFFF, 0)


def winners(images):
    """Which image the program on the TV takes on a 1.0, on a 1.1 to 1.3 and on a 1.4 (app/main.cpp, FindImage()): the first known one that fits, else the first other
    one for this MCPX. images: (image, mcpx, known)."""
    def fits(image, mcpx, known, console):
        return mcpx in ("all", "1.0" if console == 0 else "1.1") and (not known or console == 0 or (image[ENCODER] < 0x80) == (console == 1))
    return [next((i for want in (True, False) for i, (image, mcpx, known) in enumerate(images) if bool(known) == want and fits(image, mcpx, known, console)), None)
            for console in range(3)]


def area(images, write, options=0, delay=0, length=0, dump=False):
    """images: one to three of (image, mcpx, name, known)."""
    out = bytearray(images[0][0]) + bytearray(b"\xff" * (END - len(images[0][0])))

    def put(at, data, end):
        assert at + len(data) <= end, f"{at:x}: too long"
        out[at:at + len(data)] = data

    put(LOADER, open(os.path.join(ROOT, "out/flasher/rescue_loader.bin"), "rb").read(), HEADER)
    program = bytearray(open(os.path.join(ROOT, "out/flasher/tsop_flasher.bin"), "rb").read())
    program[16:20] = struct.pack("<I", (WRITE if write else CHECK) | ANSWERED)
    put(PROGRAM, program, XCODES_DECOY)
    for at, (image, mcpx, name, known) in zip(HEADERS, images):
        assert len(image) == 0x40000, "the image must be 256 KB"
        put(at, b"RESC" + struct.pack("<IIIII", len(program), CONFIRM if write else 0, zlib.crc32(image), dump, mcpx) +
            struct.pack("<IHHI32s", options | (OPTION_NOT_KNOWN if not known else OPTION_NO_FOCUS if image[ENCODER] < 0x80 else 0), round(delay * 10), round(length * 10), mcpx, name.encode("latin-1", "replace")[:31]) +
            struct.pack("<HH", *EARLY_PULL), at + 0x100)
    put(RAM_LIST, ram_list(), XCODES)
    put(XCODES, xcodes(), XCODES_END)
    put(XCODES_1_0, xcodes_1_0(), PROGRAM)
    put(XCODES_DECOY, decoy.from_modxo(xcodes_1_0()), END)
    out += b"\xff" * PROGRESS
    assert len(out) == IMAGES[1]
    return bytes(out) + b"".join(image[0] for image in images[1:])


def uf2(data, base):
    count = len(data) // 256
    blocks = [struct.pack("<8I", 0x0A324655, 0x9E5D5157, 0x2000, base + i * 256, 256, i, count, RP2040) + data[i * 256:(i + 1) * 256].ljust(476, b"\0") +
              struct.pack("<I", 0x0AB16F30) for i in range(count)]
    return b"".join(blocks)


def load(path):
    """The image, and what is known about it: name and consoles."""
    image = open(path, "rb").read()
    if len(image) not in (0x40000, 0x100000) or image != image[:0x40000] * (len(image) // 0x40000):
        sys.exit(f"{path}: neither 256 KB nor four times the same 256 KB")
    image = image[:0x40000]
    if not image[0] & 1:
        sys.exit(f"{path}: not a BIOS for the onboard flash: bit 0 of its first byte must be 1, else the console never starts from there")
    if image[:8] != START_OF_IMAGE:
        print(f"{path}: does not begin like the BIOSes known so far. Is it really a BIOS image?")
    known, fits = KNOWN.get(hashlib.sha256(image).hexdigest()[:8], (None, None))
    if fits == "1.6":
        sys.exit(f"{path} is {known}, for the 1.6 and 1.6b. They have no TSOP, and the others show no picture with it")
    return image, known, fits


def main():
    parser = argparse.ArgumentParser(usage=__doc__)
    parser.add_argument("image")
    parser.add_argument("out")
    parser.add_argument("--erase-and-write", action="store_true")
    parser.add_argument("--board")
    parser.add_argument("--mcpx", choices=tuple(MCPX))
    parser.add_argument("--name")
    parser.add_argument("--and", dest="others", action="append", default=[])
    parser.add_argument("--and-name", action="append", default=[])
    parser.add_argument("--dump", action="store_true")
    parser.add_argument("--no-long-route", action="store_true")
    parser.add_argument("--loop", action="store_true")
    parser.add_argument("--long", action="store_true")
    parser.add_argument("--pull", default="0,0")
    o = parser.parse_args()
    if o.dump and o.erase_and_write:
        sys.exit("--dump is for a check only")
    paths, names = [o.image] + o.others, [o.name] + o.and_name
    if len(paths) > len(IMAGES) or len(names) > len(paths):
        sys.exit("at most three BIOSes, and one name for each")
    names += [None] * (len(paths) - len(names))
    loaded = [load(path) for path in paths]
    fits = [loaded[0][2] or o.mcpx] + [known[2] for known in loaded[1:]]
    if loaded[0][2] and o.mcpx not in (None, loaded[0][2]):
        sys.exit(f"{o.image} is {loaded[0][1]}, for MCPX {loaded[0][2]}")
    used = lambda: len(set(winners([(image, fit, known) for (image, known, _), fit in zip(loaded, fits) if fit])) - {None}) == len([fit for fit in fits if fit])
    for i, fit in enumerate(fits):
        if not fit and any(fits):  # for the consoles that the others leave
            fits[i] = next((guess for guess in ("1.0", "1.1") if fits.__setitem__(i, guess) or used()), None)
    if None in fits:
        sys.exit("unknown image: say with --mcpx which consoles it is for. The wrong one does not start")
    if not used():
        sys.exit("two of these BIOSes are for the same consoles: one of them would never be used")
    images = [(image, MCPX[fit], name or known or os.path.splitext(os.path.basename(path))[0], known) for (image, known, _), fit, name, path in zip(loaded, fits, names, paths)]
    delay, length = map(float, o.pull.split(","))
    if o.pull != "0,0" and not (4 < delay < 1000 and 0 < length <= 10):
        sys.exit("--pull: DELAY more than 4 ms, LENGTH at most 10 ms (it works against the TSOP's output)")
    options = (OPTION_NO_LONG if o.no_long_route else 0) | (OPTION_LOOP if o.loop else 0) | (OPTION_LONG if o.long else 0)
    built, base = area(images, o.erase_and_write, options, delay, length, o.dump), FLASH
    if o.board:
        if o.board == "official_pico2":
            sys.exit("the one-file dongle is for RP2040 boards")
        firmware = open(os.path.join(ROOT, f"out/app/tsop_rescue_{o.board}.bin"), "rb").read()
        assert len(firmware) == 0x100000
        built, base = firmware + built, 0x10000000
    open(o.out, "wb").write(uf2(built, base))
    open(os.path.splitext(o.out)[0] + ".bin", "wb").write(built)
    print(f"{o.out}: {' and '.join(f'{image[2]}, for MCPX {fit}' for image, fit in zip(images, fits))}, {'ERASES AND WRITES' if o.erase_and_write else 'check only'}, "
          f"{'with' if o.board else 'without'} the firmware, {len(xcodes()) // 9} X-codes")


if __name__ == "__main__":
    main()
