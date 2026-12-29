#!/usr/bin/env python3
"""Builds the page that turns a BIOS image into a dongle's file: out/web/index.html, one file that works offline. build.sh runs it. By hand:

  nix-shell --run "python3 web/build.py"        and, with node, the test: nix shell nixpkgs#nodejs nixpkgs#python3 -c node web/test.mjs

It holds our firmware, the program for the TV, OXOS and the flasher; no BIOS. The visitor's image stays in the browser.
"""
import base64, gzip, json, os, re, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "flasher"))
import rescue

OUT = os.path.join(rescue.ROOT, "out/web")
BOARDS = {"rp2040_zero_tiny": "RP2040-Zero / RP2040 Tiny", "official_pico": "Raspberry Pi Pico", "xiao_rp2040": "Seeed XIAO RP2040", "yd_rp2040": "YD-RP2040"}


def pack(data):
    return base64.b64encode(gzip.compress(data, 9, mtime=0)).decode()


def main():
    empty = b"\xff" * 0x40000
    area = rescue.area([(empty, rescue.MCPX["all"], "", True)], False)
    facts = {
        "base": 0x10000000, "family": rescue.RP2040, "confirm": rescue.CONFIRM, "mcpx": rescue.MCPX, "known": rescue.KNOWN, "start": list(rescue.START_OF_IMAGE),
        "action": {"check": rescue.CHECK | rescue.ANSWERED, "write": rescue.WRITE | rescue.ANSWERED},
        "option": {"notKnown": rescue.OPTION_NOT_KNOWN, "noFocus": rescue.OPTION_NO_FOCUS}, "encoder": rescue.ENCODER,
        "at": {"action": rescue.PROGRAM + 16, "confirm": rescue.HEADER + 8, "crc": rescue.HEADER + 12, "mcpxForFlasher": rescue.HEADER + 20, "options": rescue.HEADER + 24,
               "mcpx": rescue.HEADER + 32, "name": rescue.HEADER + 36},
        "header": rescue.HEADER, "headers": rescue.HEADERS, "images": rescue.IMAGES,
        "boards": BOARDS,
    }
    word = lambda at: struct.unpack_from("<I", area, at)[0]
    assert word(facts["at"]["action"]) == facts["action"]["check"] and word(facts["at"]["mcpx"]) == rescue.MCPX["all"], "rescue.py's layout has changed"
    firmware = {board: open(os.path.join(rescue.ROOT, f"out/app/tsop_rescue_{board}.bin"), "rb").read() for board in BOARDS}
    assert all(len(f) == 0x100000 for f in firmware.values())
    first, *others = firmware.values()
    split = 0x100000  # the boards differ only in the firmware at the start
    while split and all(o[split - 0x1000:split] == first[split - 0x1000:split] for o in others):
        split -= 0x1000
    data = {"area": pack(area), "rest": pack(first[split:]), **{board: pack(f[:split]) for board, f in firmware.items()}}
    read = lambda name: open(os.path.join(HERE, name), encoding="utf-8").read()
    script = re.sub(r"^export ", "", read("rescue.js"), flags=re.M) + re.sub(r"^import .*\n", "", read("page.js"), flags=re.M)
    page = read("page.html")
    for mark, text in (("/*STYLE*/", read("page.css")), ("/*SCRIPT*/", script), ("/*FACTS*/", json.dumps(facts)), ("/*DATA*/", json.dumps(data)), ("/*VERSION*/", os.environ.get("RESCUE_VERSION", "dev"))):
        assert page.count(mark) == 1 and "</script" not in text, mark
        page = page.replace(mark, text)
    os.makedirs(OUT, exist_ok=True)
    open(os.path.join(OUT, "index.html"), "w", encoding="utf-8").write(page)
    json.dump({"facts": facts, "data": data}, open(os.path.join(OUT, "test.json"), "w"))
    print(f"out/web/index.html: {len(page) // 1024} KB, {len(BOARDS)} boards")


if __name__ == "__main__":
    main()
