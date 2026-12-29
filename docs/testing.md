# Testing

Thank you! What we need most, in this order:

1. **A console with a bit-flipped BIOS, any version from 1.0 to 1.4.** That is what this was made for. So far it has repaired one, our 1.4, with a PC, and flips that we made ourselves without one.
2. Any 1.2 or 1.3, even a healthy one: check only. Also a console with 5101 or 5530 in its chip.
3. Chips other than Atmel AT49F002, ST M29F080 and Hynix HY29F080.
4. A Pico, XIAO RP2040 or YD-RP2040 as the dongle.

## What can go wrong

- **Check only** erases and writes nothing.
- **The repair** erases the chip. If it fails, the console does not start by itself, only with a modchip or the dongle on it. A bit-flipped console is in that state already. **Do not try the repair
  on a console that works**, unless you have another way to write its chip.
- What was in the chip is gone after the repair.

## Steps

1. Do everything in [use.md](use.md) with **check only**.
2. Take a photo of the TV with the result. The version of this build is in the grey line at the top.
3. **For a damaged chip, please report the check before you repair it.** How many bytes are different tells us a lot, and after the repair that is gone.
4. Make the file for the repair, run it, and take a photo of the result.
5. Switch off, take the dongle off, switch on. Does it start by itself, several times in a row?

## What to report

Open an issue with the "Test report" form. If you cannot, these are the questions:

- The console: version (or manufacturing date from the sticker), what it did before (nothing, blinking lights, error number), hard disk in it or not
- The BIOS chip: everything that is printed on it
- The board you used, and which wires
- Which BIOS version you put on the dongle. **Please do not attach BIOS files**
- The photos of the TV: the first screen and the result
- If the screen stayed black: for how long, and what the console's front light and the board's light did

If the board is also connected to a PC by USB, it prints a detailed log there (a serial port, any speed). With this repository, `python3 flasher/usblog.py log.txt` records it on Linux; any
serial terminal does as well. **Connect USB only if your wiring has the diode** that [Modxo's instructions](https://github.com/Team-Resurgent/Modxo#wiring-diagrams) show, or if the board
does not take its power from the console. That log helps us most when something fails.
