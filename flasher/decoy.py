#!/usr/bin/env python3
"""Where a stock BIOS leads when the CPU starts in it without the boot ROM (after a CF9 reset; docs/how-it-works.md, "Fast route").

  decoy.py IMAGE [-v]

The last 512 bytes of a stock BIOS hold a copy of an old boot ROM. It runs X-codes from FFFC0000, but there lies the image's header, so it runs through data until
a "jump" takes it out of the flash. Prints the address of the first X-code outside the flash; -v: also every X-code that did something.
The decoy's X-codes: 01 read, 09 write, 12 and/or, 11 PCI write, 04 PCI read, 10 jump if not equal, 02 jump, 06 and/or on a second register, 05 out, 07 in, 08 in from
port 80 to memory, 03 another one with the accumulator as its operand, EE end.
"""
import struct, sys

SIZE = 0x40000
START = b"\xeb\xc6"  # at FFFFFFF0: a jump to FFFFFFB8, then the copy at FFFFFE00
POKE, POKE_PCI, OUT, JUMP, END = 0x09, 0x11, 0x05, 0x02, 0xEE
RAM = {0x000504E3: "3944 and 4034"}  # where the known images for MCPX 1.0 go on in RAM


def follow(image, verbose=False, limit=100000):
    """(address, None), or (None, why not). What RAM and devices hold is not known: taken as 0, and it must not matter."""
    image = image[-SIZE:]
    if image[0x3FFF0:0x3FFF2] != START:
        return None, "it does not start with a stock BIOS's jump"
    at, value, known, second = 0xFFFC0000, 0, True, 0
    for step in range(limit):
        code = bytes(image[(at + i) % SIZE] for i in range(9)) if at >= 0xFF000000 else None
        if code is None:
            return at, None
        op, a, b = struct.unpack("<BII", code)
        if op == 3:
            op, a, b = a & 0xFF, b, value
            if not known and op in (2, 0x08, 0x10):
                return None, f"X-code {at:08x} depends on what was read"
        text = None
        if op == 1:
            known = a >= 0xFF000000
            value = int.from_bytes(bytes(image[(a + i) % SIZE] for i in range(4)), "little") if known else 0
            text = f"read {a:08x}"
        elif op == 9:
            text = f"write {a:08x} = {b:08x}"
        elif op == 0x12:
            value = value & a | b
            text = f"value = {value:08x}"
        elif op == 0x11:
            text = f"PCI write {a:08x} = {b:08x}"
        elif op == 4:
            known, value, text = False, 0, f"PCI read {a:08x}"
        elif op == 7:
            known, value, text = False, 0, f"in {a & 0xFFFF:04x}"
        elif op == 5:
            text = f"out {a & 0xFFFF:04x} = {b & 0xFF:02x}"
        elif op == 6:
            second = second & a | b
            known, value, text = True, second, f"second = {second:08x}"
        elif op == 0x10:
            text = f"if value {value:08x}{'' if known else ' (not known)'} is not {a:08x}: jump {b:+x}"
            if value != a:
                at = (at + b) & 0xFFFFFFFF
        elif op == 2:
            text = f"jump {b:+x}"
            at = (at + b) & 0xFFFFFFFF
        elif op == 8:
            return None, f"X-code {at:08x} fills memory from port 80"
        elif op == END:
            return None, f"X-code {at:08x} is the end"
        if verbose and text:
            print(f"{step:5} {text}")
        at = (at + 9) & 0xFFFFFFFF
    return None, "it goes on for ever"


FROM_BOOT_ROM = {2: 1, 3: 9, 4: 0x11, 5: 4, 6: 0x12, 7: 3, 8: 0x10, 9: 2, 0x11: 5, 0x12: 7}  # the same X-codes with the boot ROM's numbers
MODXO = 0x90046000  # rescue.py XCODES_DECOY
TWIN = 0x03FFFE40  # the decoy writes PCI registers at FFFFFE59 and goes on at FFFFFE5A or FFFFFEAC


def text(words):
    return b"".join(struct.pack("<BII", OUT, 0x3F8, c) for c in words.encode() + b"\n")


def in_ram(address):
    """What must be in RAM where the decoy leaves the flash: a memory limit of 64 MB, so that addresses above it reach the Modxo, and a jump there."""
    return struct.pack("<BIIBII", POKE_PCI, 0x80000084, 0x03FFFFFF, JUMP, 0, (MODXO - address - 18) & 0xFFFFFFFF)


def set_up(xcodes):
    """The boot ROM's X-codes for the decoy, without their last three: a jump at RAM 0 and the end."""
    codes = [struct.unpack_from("<BII", xcodes, at) for at in range(0, len(xcodes) - 27, 9)]
    return b"".join(struct.pack("<BII", FROM_BOOT_ROM[op], FROM_BOOT_ROM[a & 0xFF] if op == 7 else a, b) for op, a, b in codes)


def poke(address, data):
    assert len(data) % 4 == 0
    return b"".join(struct.pack("<BII", POKE, address + i, int.from_bytes(data[i:i + 4], "little")) for i in range(0, len(data), 4))


def from_modxo(xcodes):
    """The rest, in the Modxo. X-codes cannot call code, but the decoy itself can be swapped for ours while it runs: with the memory limit at 4 GB its addresses are
    RAM, FFFFFExx the same as 03FFFExx, and the CPU's next instruction comes from there."""
    one_bank = struct.pack("<BII", POKE, 0xFD100200, 0x03070003)  # NV2A memory configuration: else address bit 26 picks chips that are not there
    # At 1000: limit back to 64 MB, then from_decoy in rescue_loader.S.
    leave = bytes.fromhex("b884000080 baf80c0000 ef b8ffffff03 b2fc ef b800070490 ffe0")
    swapped = b"\x90" * (0x03FFFEC0 - TWIN) + bytes.fromhex("b800100000 ffe0 90")  # wherever it goes on: jump to 1000
    return (text("DECOY") + set_up(xcodes) + one_bank + poke(0x1000, leave + b"\x90" * (-len(leave) % 4)) + poke(TWIN, swapped) +
            struct.pack("<BII", POKE_PCI, 0x80000084, 0xFFFFFFFF))


if __name__ == "__main__":
    address, why = follow(open(sys.argv[1], "rb").read(), "-v" in sys.argv[2:])
    print(f"X-codes outside the flash from {address:08x}" if why is None else why)
