# tsop-rescue

Repairs an original Xbox whose onboard BIOS chip (the TSOP) is bit-flipped or empty: the "coma" or FRAG console. It writes a working BIOS back into the
chip, and the console starts by itself again, with no modchip left inside.

You need a Raspberry Pi Pico or a similar small board, a few wires, and a BIOS image. No chip programmer, no hard disk, no disc, no PC at the console: messages
on the TV say what is happening.

> **Work in progress.** It has repaired consoles, but only a few. See [what works](#what-works) before you use it on yours.

- **Want to repair a console?** [docs/use.md](docs/use.md)
- **Want to help testing?** Bit-flipped consoles are what we need most: [docs/testing.md](docs/testing.md)
- **Want to know how it is possible?** [docs/how-it-works.md](docs/how-it-works.md)
- **Want to work on it?** [docs/development.md](docs/development.md)

For versions 1.0 to 1.4. Not for the 1.6 and 1.6b, which have no TSOP. (Some guides also list a 1.5. It does not exist.)

## The idea

An Xbox picks its BIOS as it leaves reset: from the TSOP, or from a modchip on the LPC header. Started from the modchip, it cannot reach its own TSOP. Started
from the TSOP, it runs what is broken. So people replace the chip, use a programmer, or leave a modchip in.

This dongle lets the console pick the TSOP and gets its own program to run all the same, through quirks in the console's boot ROM and reset. From there it can
erase, write and verify the chip. It works even if the chip is empty (shown on a 1.0, a 1.1 and a 1.4).

The board runs a changed [Modxo](https://github.com/Team-Resurgent/Modxo). The program on the TV runs on [OXOS](https://github.com/kooscode/oxos), a free
Xbox kernel.

## What works

As of 2026-12-29, on three consoles: a 1.0, a 1.1 and a 1.4.

| | 1.0 | 1.1 | 1.2, 1.3 | 1.4 |
|---|---|---|---|---|
| Finds the console's version and picks the right BIOS | Yes | Yes | Not tried | Yes |
| Check only, without a PC | Yes | Yes | Not tried | Yes, also the long way |
| Repair without a PC | Yes, twice | Yes, eight times | Not tried | Yes, four times |
| Chip completely empty | Yes, with a PC | Yes, once, without a PC. Needs [two more wires](docs/use.md#wires-for-an-empty-chip) | Not tried | Yes, the same way |
| Chip with bit flips | Not tried | Yes, with [flips we made](docs/how-it-works.md#bit-flips) | Not tried | Yes: a [real one](docs/how-it-works.md#bit-flips) with a PC, and flips we made without |

- **Boards:** used on consoles: RP2040-Zero / RP2040 Tiny. Built, but not tried: Raspberry Pi Pico, XIAO RP2040, YD-RP2040.
- **Flash chips:** written on consoles: Atmel AT49F002(N)T, ST M29F080A and Hynix HY29F080. 12 more are in the
  [list](flasher/tsop_flash.h), tried on simulated chips only. Any other (Winbond and Sharp among them) is left alone, and the TV shows its ID.
- **Power cut while writing:** it goes on by itself at the next start. Tried on a 1.1, once while it was writing and once while it was erasing; console and dongle both lost their power. On a
  1.1 to 1.4 a cut-off **erase** can only be repaired with all [three extra wires](docs/use.md#wires-for-an-empty-chip), CE included.

## The LED

The TV tells you everything you need. The board's colour LED shows what happens while the screen is black:

| LED | On boards that swap red and green | Meaning |
|---|---|---|
| Red | Green | The console is on and has not read anything from the dongle. Normal for a moment after every reset, and for 10 seconds when the console tries its own BIOS |
| Yellow, blue, turquoise | Yellow, blue, purple | The console is starting from the dongle: first bytes, then set-up, then the kernel. Each lasts a moment only |
| Green | Red | The program on the TV is running. After a repair: the console has been running from its own BIOS for 10 seconds |
| Blue, blinking slowly | The same | The long way, 8 to 11 minutes. Leave it alone |
| **Purple** | **Turquoise** | **The dongle is working on the BIOS chip. Do not switch the console off** |
| Red, blinking fast | Green, blinking fast | The console keeps resetting with its own BIOS: it does not start with it |

**Which column is yours?** Look at the LED while our program is on the TV: green means the first column, red the second. The RP2040-Zero and the RP2040 Tiny use the same file, but our Tiny (from
AliExpress) has another LED than the file expects, so it swaps the two.

If it stays in one of the three starting colours with a black screen, the console hangs. Wait: the dongle switches it off and on by itself, after 15 seconds on the quick ways and after 20 minutes
on the long one.

The RP2040-Zero, RP2040 Tiny, XIAO RP2040 and YD-RP2040 have this LED. The Raspberry Pi Pico does not.

## Which BIOS

You supply the image; there is none here. One dongle can hold three, for the 1.0, for the 1.1 to 1.3 and for the 1.4, and takes the right one by itself. With 4034, 4817 and
5713 it is ready for any of them.

| BIOS | Consoles |
|---|---|
| 3944, 4034 | 1.0 |
| 4817 | 1.1, and by its code also 1.2 and 1.3. A 1.4 would have no picture with it |
| 5101, 5530, 5713 | 1.4. **Our 1.1 hangs with 5713**; whether a 1.2 or 1.3 starts with them is not known |
| 5838 | 1.6 and 1.6b only: refused |

Before it erases anything, the dongle asks the console the same question as the BIOS will (which video chip is it?) and refuses a stock BIOS that would not start there or
show no picture.

Mod BIOSes of 256 KB work too, also on the 1 MB chips of the 1.0 and 1.1.

## Safety

- Before it erases anything it checks the image, that the image fits the console, and that it knows the chip and can write it.
- The TV says what will happen and waits 30 seconds.
- After writing it reads every byte back, twice.
- "Check only" goes all the way to the chip and compares it, but erases and writes nothing.
- If a repair fails, the console does not start without the dongle or a modchip, as before.

There is no warranty: you use it at your own risk.

## Layout

| | |
|---|---|
| [app/](app/) | The program on the TV |
| [flasher/](flasher/) | What runs on the console's bare hardware: the loader and the flasher. `rescue.py` makes the dongle's file |
| [web/](web/) | The page that makes the dongle's file in a browser |
| [packer/](packer/) | Joins the firmware, the kernel and a program |
| `modxo/`, `oxos/` | Submodules at pinned revisions; [patches/](patches/) has our changes to them |

## Licence and thanks

[GPL-3.0](LICENSE). The changes to OXOS are under its GPL-2.0.

- [Modxo](https://github.com/Team-Resurgent/Modxo) by Shalx and Team Resurgent (GPL-3.0), and [OXOS](https://github.com/kooscode/oxos) by kooscode (GPL-2.0).
- [Cromwell](https://github.com/XboxDev/cromwell) (GPL-2.0 or later): the SMC's challenge and the first transfer to the video encoder. XBlast OS and Cromwell: the flash chips' IDs.
- [smcx](https://github.com/Team-Resurgent/smcx): its documentation told us that the SMC waits for the RAM test result. No code was taken.
- [xbox_watchdog_bypass](https://github.com/tatokis/xbox_watchdog_bypass): answering the SMC from outside the CPU.
- SICKmods and the [ConsoleMods wiki](https://consolemods.org/wiki/Xbox:Main_Page): the board scans in the guide. They are not under this repository's licence.
