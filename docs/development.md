# Working on it

## Building

Linux with [Nix](https://nixos.org/download/). From a clone (submodules need no attention):

    nix-shell --run ./build.sh

It fetches OXOS, Modxo and XODK, applies our patches, builds the firmware for every board, the kernel, the programs and the page, and runs the tests that need no console. The results:

| | |
|---|---|
| `out/web/index.html` | The page: this is all a user needs |
| `out/app/tsop_rescue_BOARD.bin` | Firmware, kernel and the program on the TV; `rescue.py --board` adds the BIOS |

`BOARDS=rp2040_zero_tiny nix-shell --run ./build.sh` builds for one board only, without the page. `./package.sh VERSION` makes the zip for a release.

## oxos/ and modxo/

They are submodules, but you work in them as in any folder: edit, build, test. No commits are needed there. To keep the changes:

    ./setup.sh export       # rewrites patches/oxos.patch and patches/modxo.patch from what is in the folders

## The dongle's file from the command line

    python3 flasher/rescue.py IMAGE out/dongle.uf2 --board rp2040_zero_tiny                        # check only
    python3 flasher/rescue.py IMAGE out/dongle.uf2 --board rp2040_zero_tiny --and IMAGE2 --and IMAGE3   # more BIOSes, for other consoles
    python3 flasher/rescue.py IMAGE out/dongle.uf2 --board rp2040_zero_tiny --erase-and-write      # ERASES AND WRITES every console it is put on
    nix-shell --run "flasher/modxo_flash.sh out/dongle.uf2"                                      # onto the board over USB, without its BOOT button (once our firmware is on it)

With `--dump` a check also sends the chip's contents over USB: `flasher/usblog.py` records it, `flasher/tsop_dump.py` turns the recording into a file. Worth doing with a bit-flipped chip
before it is repaired.

The program on the TV can be seen without a console: `make -C app XODK_LLVM=$PWD/out/llvm DEMO=1` to `DEMO=14` build one screen each, for xemu.

## Rules

- No Microsoft code and no BIOS images in the repository, in issues, or in releases.
- Never send the Atmel chips `AA 55 80 AA 55 40`: it locks the boot block for good.
- Nothing may erase before the image, the console and the chip have been checked.
