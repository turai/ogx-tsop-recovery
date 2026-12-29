# Repairing a console

## What you need

- **A console, version 1.0 to 1.4**, opened, with power and a TV. It needs no hard disk and no DVD drive.
- **A board:** RP2040-Zero or RP2040 Tiny (the ones we have used), or a Raspberry Pi Pico, XIAO RP2040 or YD-RP2040 (not tried yet).
- **A BIOS image** of 256 KB, or 1 MB that is the same 256 KB four times. [Which one](../README.md#which-bios)
- A soldering iron, for the write-enable points at least.

Take any other modchip off the LPC header.

## 1. Bridge the write-enable points

The factory left the BIOS chip write-protected. Two pairs of points next to it have to be bridged, as for any TSOP flash.

- **1.0:** R7D3 on the top and **R7R4** on the underside. R7R3, right above R7R4, has a small resistor on it and is the wrong one.
- **1.1 to 1.4:** we have not checked these ourselves. See ConsoleMods' [TSOP flashing guide](https://consolemods.org/wiki/Xbox:TSOP_Flashing), which has pictures.

If they are not bridged, nothing breaks. The dongle says that it does not know the chip, and writes nothing.

## 2. Wire the board

Wire it like a Modxo: [diagrams for each board](https://github.com/Team-Resurgent/Modxo#wiring-diagrams). Two things are different here:

- **D0 has to go to the board**, not to ground. The dongle switches it.
- **Two more wires**, SDA and SCL. Without them only a 1.0 can be reached.
- **For an empty chip in a 1.1 to 1.4 two more**, soldered to the board: [see below](#wires-for-an-empty-chip). Try without them first, unless you know that the chip is empty.

| LPC header | RP2040-Zero / Tiny | Pico, YD-RP2040 | XIAO RP2040 |
|---|---|---|---|
| Pin 14 (SDA) | GPIO 12 | GPIO 20 | GPIO 6 |
| Pin 13 (SCL) | GPIO 13 | GPIO 21 | GPIO 7 |

If the two are swapped, the dongle notices and swaps them back.

## 3. Make the dongle's file

1. Download the page from the releases, unpack it and open `index.html` in a browser. It works offline, and your BIOS stays on your computer.
2. Drop your BIOS on it. For a dongle that fits every console drop three: 4034 for the 1.0, 4817 for the 1.1 to 1.3 and 5713 for the 1.4. The page says whether it knows the image and whether it is undamaged.
3. Choose your board.
4. **The first time, open "More options" and choose the check only.** It shows whether everything is connected, and erases nothing.
5. Download the file.

Hold the board's BOOT button while you plug it into USB, and copy the file onto the drive that appears. The drive disappears by itself: that is right.

## 4. Switch the console on

The TV shows the console's version and the BIOS, counts down 30 seconds, and goes black for one to three minutes. Then it shows the result.

| The TV says | Meaning |
|---|---|
| The BIOS is already right | Every byte is as it should be. If the console does not start without the dongle, something else is broken |
| The chip can be repaired | The check worked. Make a file for the repair now |
| Wrong BIOS for this console | It would not start, or have no picture. Nothing was erased. The TV names one that works |
| Repaired | Written and compared. The console then starts from its own chip, as the last test |
| Unknown BIOS chip | The write-enable points are not bridged, or the chip is not on our list. Please [tell us](testing.md) the two numbers on the screen and what is printed on the chip |
| The quick ways did not work | The start of the chip is damaged, or it is empty. The dongle goes on with the long way: 10 to 15 minutes of black screen. It needs [more wires](#wires-for-an-empty-chip) |
| It did not work | The dongle did not reach the chip. The TV lists what to check |
| The chip could not be written | Try again. If it keeps failing, the chip is worn out |

While the screen is black, the board's LED shows what is going on: [LED colours](../README.md#the-led). Purple (turquoise on some boards) means that it is working on the chip.

For the repair, make the file again without "check only" and copy it onto the board in the same way. **It erases the chip of every console it is put on**, unless that chip already has the right BIOS.

- Do not switch the console off while it writes. If it happens anyway, switch it on again with the dongle still on: it goes on by itself. (If that was in the seconds of the erase, a 1.1 to 1.4
  needs the [extra wires](#wires-for-an-empty-chip) for it, CE included.)
- The fan runs at full speed while the dongle is on. That is on purpose.
- A console without a hard disk ends at the logo or at an error number (07, for example) after the repair. That is fine: its BIOS works.

At the end switch the console off, take the dongle off, and switch it on.

## Wires for an empty chip

Only for a 1.1 to 1.4 whose chip is empty, or damaged in the first few KB. The dongle then takes the long way, 8 to 11 minutes of black screen before it reaches the chip. It has repaired an empty
1.1 and an empty 1.4 this way, and with CE a chip whose erase was cut off. A 1.2 or 1.3 has not been tried.

There are only two board designs, one for 1.0 and 1.1 and one for 1.2 to 1.4. All points are on the top side.

| Point | From | 1.1 | 1.2 to 1.4 |
|---|---|---|---|
| Power button input | Pin 9 of the LPC header (3.3 V), **through a 2 k resistor** | R7E10, the end that is not ground | R7E3, the end that is not ground |
| D1 | The board's pin for D1 | The marked hole, or pin 26 of the chip (40 pins) | The marked hole, or pin 22 of the chip (32 pins) |
| CE: **only if the chip is damaged at its start but not empty**, or an erase was cut off | GPIO 14 of an RP2040-Zero or Tiny, **through a 2 k resistor** | R7D1, the end next to the chip | R7C13, the end that is not ground |

| | RP2040-Zero / Tiny | Pico, YD-RP2040 | XIAO RP2040 |
|---|---|---|---|
| Pin for D1 | GPIO 26 | GPIO 9 (not tried) | None free: it cannot repair an empty 1.1 to 1.4 |

| 1.0 and 1.1 | 1.2 to 1.4 |
|---|---|
| ![Points on a 1.0 or 1.1](images/points-1.0-1.1.jpg) | ![Points on a 1.2 to 1.4](images/points-1.2-1.4.jpg) |

Check with a meter before you switch on, with the console unplugged:

- D1 beeps to its pin of the chip, and **does not beep to D0**. The two holes are close together, on a 1.2 to 1.4 side by side.
- The marked end of R7E10 or R7E3 has about 10 k to ground.
- **A 1.1 has an R7E3 too, but that is another part.** There it is R7E10.

Take the 3.3 V from the console, not from the board. The dongle finds out by itself whether CE is connected.

The reasons for all this: [how-it-works.md](how-it-works.md#wiring-of-the-test-setup). Board scans: 1.0 and 1.1 by SICKmods, both from the [ConsoleMods wiki](https://consolemods.org/wiki/Xbox:Main_Page).
