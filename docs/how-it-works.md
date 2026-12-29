# How it works

*Measured* below means seen on real consoles: "Fast route" on a 1.0 (MCPX 1.0), "Short route" on a 1.0, a 1.1 and a 1.4, "Loop route" on a 1.1, "Long route" on a 1.4 with its chip switched off and on a 1.1 with an empty
chip (both MCPX 1.1). What is only simulated or inferred is marked.

## The problem

At power-on the MCPX (the southbridge) reads the first dword of the flash window. If bit 0 is 1, the window FF000000-FFFFFFFF is the TSOP. If it is 0, the window
goes to the LPC header. A modchip forces this by holding data line D0 low. There is no known way to change it while the console runs: only a reset makes the MCPX
look again.

- Started from the modchip, our code runs, but the TSOP cannot be reached.
- Started from the TSOP, the TSOP can be reached, but the console runs what is in it, which is broken.

So we need the console in *TSOP mode* and *our code* running. There are four ways in. All end with a program in RAM that erases and writes the TSOP.

| Route | Consoles | TSOP contents | Time to get in | Connections besides Modxo's own |
|---|---|---|---|---|
| Fast | 1.0 | Empty, Cerbios, retail 4034 (by computation also 3944 and Complex 4627) | Under a second | None |
| Short | 1.0 to 1.4 | Startup code intact | Under a second | SDA and SCL |
| Loop | 1.1 to 1.4 | The first KB intact; also a BIOS that hangs in its startup code | Under a second | SDA and SCL |
| Long | 1.1 to 1.4 | Empty; damaged with one wire more | 8 to 11 minutes | SDA, SCL, power button input, D1, and CE for a damaged chip |

The other three rely on two properties of the boot ROM, the 512 bytes inside the MCPX that run first:

1. It has an interpreter for *X-codes*, simple 9-byte instructions (opcode, two 4-byte operands) that start at FF000080 in the flash. They set up the
   chipset and the RAM. **Unknown opcodes are skipped.**
2. It then checks the next boot stage in the flash. If the check fails, it hides itself and is meant to stop, but execution rolls over from FFFFFFFF **to
   RAM address 0**. This is the known "visor" bug. Whatever the X-codes left at address 0 runs.

## Fast route: a 1.0

On a 1.0, a reset through I/O port CF9 is different from a power-on: the MCPX looks at D0 again, but **the boot ROM stays switched off** and RAM keeps its contents (*measured*).
The CPU then starts at FFFFFFF0 in the TSOP itself.

1. The console boots from the Modxo. Our program fills the interrupt table at RAM address 0 with pointers to a small handler of ours, lets go of D0 and writes 2, then 6 to port CF9.
2. The CPU starts in the TSOP. In an empty chip it finds FF FF, an invalid instruction. That is an exception, so it goes through the table to our handler. The end of a Cerbios is not
   code either, and leads there after a few bytes.
3. The handler jumps to the Modxo, which has the 1.0's X-codes, the loader, the flasher and the image. From there it is as in the long route, only that the boot ROM takes no part.

Two cases needed more:

- **An empty chip hangs the console before the CPU starts.** At the end of a reset the chipset reads its settings from the start of the flash, and FF there stops it. So the Modxo
  pulls D0 low from 0.5 to 700 us after the reset. The MCPX has already chosen the TSOP by then. The pointer to the settings then reads as FEFEFEFE instead of FFFFFFFF, which is an
  LPC address, and the Modxo supplies the settings. Starting 2 us after the reset is too late (*measured*).
- **A retail BIOS has a real jump at FFFFFFF0.** It leads into a decoy, a copy of an old boot ROM that takes the image's first bytes for X-codes. On that path 4034 always reads its next X-code
  from RAM address 000504E3, so our program puts its own there. [decoy.py](../flasher/decoy.py) computes the address from an image: 3944 and the two versions of the modified Complex 4627 lead
  to the same one (only 4034 was tried on a console). If bits have flipped in the first 1.3 KB, the path can change too: 309 of the 10,496 single bits do that. Then the short route is left, which the program tries by itself.

A 1.1 and a 1.4 hang after the same reset. On the 1.1 the chipset still reads its settings, but then nothing more is read from the chip (*measured*). With the newer MCPX a read of the top 512 bytes,
where the boot ROM was, hangs the console once the boot ROM is off, and there the CPU would start: probably that is the reason.

## Short route: the startup code is intact

For a chip whose damage is elsewhere. It takes less than a second.

1. The console boots from the Modxo. Our program loads the flasher and the BIOS image into RAM, and puts a jump at RAM address 0.
2. The Modxo lets go of D0 and the SMC resets the console. RAM keeps its contents. The MCPX looks at D0 again and picks the TSOP.
3. The TSOP's own X-codes run.
4. While the boot ROM checks the next stage, the Modxo pulls D0 low for 3 ms. D0 is also data bit 0 of the TSOP, so the check reads wrong bytes and fails.
5. Execution rolls over to RAM address 0 and our jump runs the flasher.

**When to pull.** Too early hits an X-code, too late hits nothing. All times are after the reset, *measured*:

| Console | BIOS in its chip | The check |
|---|---|---|
| 1.0 | 4034 | A single word, 66 to 67 ms |
| 1.1 | 4817 | 59 to 65.5 ms |
| 1.4 | 5713 | 50.5 to 55.9 ms |

The 1.1 and the 1.4 have the same MCPX revision, so the revision does not give the time. The Modxo finds it instead: it samples D0 every microsecond from the reset on. While X-codes run, D0
changes about 260 times in 512 us, during the check about 110 times. Below 170, from 30 ms on, it pulls: about 0.5 ms into the check (`find_check.h`, in [patches/modxo.patch](../patches/modxo.patch)).
By computation the X-codes of 5101 and 5530 look the same as those of 4817 and 5713. On a 1.0 the single word cannot be seen this way, so the pull there lasts from 62 to 71 ms.

The activity on D0 is not the X-codes themselves: it is the end of the chip, which answers on the data lines whenever the CPU fetches from the boot ROM above it. If a write was cut off, that end is still
empty and D0 changes at most 26 times in 512 us (*measured*). Then the Modxo does not pull at all: the check fails by itself.

## Loop route: out of a wait loop

For a chip whose check is never reached, or found by us. *Measured* on a 1.1, with a stock 4817 and with a 5713 that hangs there.

A stock BIOS's X-codes write to the video encoder over the SMBus, and wait for each transfer in a loop of two X-codes: read port C000, and "if it is not 10, jump by FFFFFFEE", 18 bytes back.

1. As in the short route, up to the TSOP's own X-codes.
2. 16 ms after the reset, among these transfers, the Modxo pulls D0 low. Every byte from the chip now reads with bit 0 clear, and the distance FFFFFFEE as **FEFEFEEE**. The jump leads out
   of the flash, to an address like FDFF022C, which nobody claims at that time: it reaches the LPC bus. Seen after 0.2 to 1.3 ms.
3. The Modxo lets go of D0 and answers with five X-codes: wait until the SMBus is idle, clear its results, jump to 8B1C233F. There it goes on as in the long route.
4. When the last of our X-codes is read, the Modxo pulls D0 low until our loader is read. So the boot ROM's check fails even if the chip is good.

An X-code takes about 0.2 ms from the flash. D0 low outside the loops does harm: "write" (03) becomes "read" (02), and jumps by an odd distance miss their target. At 10 ms, before the transfers, it
failed.

This way was found when we wrote 5713 into a 1.1. From 5101 on the X-codes ask bit 5 of port 80CE whether the encoder is the 1.4's (Focus). On that 1.1 the answer is yes, but it has a Conexant. So they
write to an encoder that is not there, and wait for ever. The program on the TV now reads the same port before it erases anything.

## Long route: the TSOP is empty

An empty flash reads FF everywhere, and FF is an unknown opcode. The interpreter skips through the whole window, leaves it, and reads its next instruction
from an address that reaches the LPC bus. There the Modxo answers with its own X-codes.

### Where it lands, and why always there

1. The first X-code is at FF000080, and every skipped one moves on by 9 bytes. The boot ROM shows itself in the top 512 bytes of the window, from FFFFFE00.
   Up to there the interpreter skips **1,864,063** entries and stands at FFFFFDF7. The 256 KB chip repeats 64 times in the 16 MB window, so its size
   makes no difference.
2. From there on it reads the boot ROM's own bytes as if they were X-codes. Most are skipped. A few happen to be valid: a memory read and writes to addresses
   where nothing is, which do no harm (*measured* from our own program).
3. The entry at FFFFFEEA happens to be a conditional jump that is always taken. Its distance is also just boot ROM bytes, so it is the same on every console
   with that boot ROM:

| MCPX | Next X-code is read from | |
|---|---|---|
| 1.1 | `8B1C233F` | Simulated, then *measured* |
| 1.0 | `04C281F5` | Simulated. A read of this address does reach the Modxo on the 1.4 with 64 MB of RAM |

This only holds if the chip reads as empty. In a damaged chip some bytes look like valid instructions, and the walk can go anywhere. For such a chip the TSOP has to be
switched off through its CE pin (see "Wiring of the test setup"), from before the reset ends until our loader runs. The Modxo then drives D0 for the MCPX's look at it, and gives the chipset its
settings as for an empty chip. So what is in the chip plays no part at all (*measured* on a 1.1 and a 1.4, with a good chip and with a half-erased one).

### Why it takes 8 minutes

*Measured:* the first read from the Modxo came **490.47 s** after the reset. Divided by 1,864,063 entries that is **263 us per skipped entry**. A recording of D0
during the walk shows the same number independently: a pattern that repeats every 263 us.

Reading the 9 bytes is not what takes the time. A program of ours in RAM that does the same reads needs 13 us per entry. The rest is the boot ROM's own
loop: this early the CPU runs without a cache, so it fetches every instruction of that loop again for every entry, over a slow bus. (Inferred: the loop's
activity shows on the flash data bus, and the same reads are 20 times faster with the code in RAM.)

Neither the number of entries nor the loop can be changed from outside, so the 8 minutes stay. They apply to the long route only.

On a 1.4 whose chip was switched off through CE the same walk once took **646.5 s**, 1.32 times as long, and so did the X-codes after it (*measured*). The 44 bytes of settings from the Modxo were the same as
always. But the chipset also reads 8 bytes at FF000070, and there only D0 and D1 are driven. The other lines float, and on this console they were not all high: the pointer it read next was B0B0B0B0,
on another start 8E8E8E8C, where the 1.1 always gave FCFCFCFC. Probably these bytes choose a clock or bus speed as well (inferred). So the Modxo waits 20 minutes before it switches the console off and on.

### Keeping the console alive for 8 minutes

Normally the TSOP's X-codes keep three timers from stopping the console. An empty chip has none, so the Modxo and two wires do it.

**The SMC** (the microcontroller that controls power and reset) expects these over the SMBus. The Modxo sends them:

| After the reset | Transfer | Otherwise |
|---|---|---|
| 5 ms | A write to the video encoder, then SMC register 01 = 0 | On some consoles the SMC resets if its first transfer is not to the encoder (Cromwell) |
| 55 ms | The RAM test result: 13 = 0F, then 12 = F0 (four 16 MB chips, 64 MB) | Reset after 319 ms (*measured*), even if the challenge is answered |
| about 67 ms | The answer to its challenge: read 1C-1F, write 20 and 21 | Reset after 259 ms (*measured*, X-codes running) |

**The MCPX's power button input.** The MCPX has an input for a PC power button, and the board ties it to ground through a resistor of 10 k: R7E3 on a 1.2 to 1.4, R7E10 on a 1.0 and 1.1. To the MCPX the button is always held
down, so it switches the console off after 4.345 s (*measured*), as a PC does. The normal X-codes write 1 to I/O port 8026, which stops that. Only code on the console can do that write,
so for an empty chip the input has to be held high from outside: 3.3 V through 2 k to that resistor's side away from ground.

**The chipset's watchdog.** *Measured* on a 1.1 with an empty chip. The MCPX has a timer like the TCO timer of Intel's chipsets, at I/O ports 8040 to 804B. It counts down in 3.15 s, and when it
expires for the second time in a row it can reset the console: 6.324 s after the last reset. This reset comes from the chipset, so the boot ROM stays off after it and the console hangs. The normal
X-codes stop the timer (8 to port 8049).

Whether it may reset at all is one of the chipset's settings: bit 1 of the 8 bytes at FF000070, which the chipset reads first after a reset. A BIOS has `0F 00 00 00 00 44 00 40` there. An empty chip has
FF, or FE with D0 low. We held D0 low, had the Modxo play the chip, and changed only these bytes:

| Bytes at FF000070-77 | Lines low | Result |
|---|---|---|
| As in a BIOS | | No reset |
| `FE` | D0 | Reset after 6.324 s, then every 3.16 s |
| `FC` | D0 and D1 | **No reset** |
| `FA`, `F6`, `EE`, `DE`, `BE`, `7E` | D0 and one of D2 to D7 | Reset after 6.32 s |

So the Modxo also pulls **D1** low, from the reset until 0.7 ms after it. That is the second wire. With it the empty 1.1 came through the 8 minutes; without it the same console was reset after 6.324 s. A 1.4 did the same: reset after 6.324 s without D1, none with it. Switching the chip off through CE does not replace it: the bus then reads mostly FF as well.

### After the landing

*Measured*, from the first read at 8B1C233F:

1. The Modxo's X-codes (OXOS's, without their Xbox 1.6 branch) set up the chipset and the RAM and leave a jump to 90040000 at RAM address 0. This takes 53 ms.
2. The boot ROM's check fails, since the flash is empty, and execution rolls over to RAM address 0.
3. The loader at 90040000, still read from the Modxo, copies the flasher and the BIOS image from the Modxo's flash to RAM and starts the flasher.

Everything needed is in the Modxo; no network or PC takes part from here on.

## Bit flips

### A real one

This project was made for a bit-flipped 1.4, the one that is repaired in these tests. It was a "coma" console: it only started with a modchip. Its chip held a modified BIOS, EvoX M7, not a stock one. The X-codes and the
loader still ran, but the kernel crashed, with the same error in both starts that we recorded (*measured*: stop code 1E).

**One single bit had flipped, out of 2,097,152:** bit 5 of the byte at 22FF2, in the packed kernel, from 0 to 1 (24 instead of 04). That is the direction in which a flash cell goes when it loses its charge.
We had no intact copy to compare with. So we turned each bit of our dump over in turn, and compared the MD5 of every variant with the [list of BIOS hashes](https://consolemods.org/wiki/Xbox:BIOS_Hashes) in the
ConsoleMods wiki. With that one bit back at 0 the dump has exactly the MD5 of EvoX M7, `93db270779f5b964f50be075a5d5d2d2`. Four separate reads of the chip all had the wrong bit.

The short route got in and read the whole chip, twice with the same result. On 2026-12-29 it was erased and written, with a PC to start it, and the console has started from its own chip since then.

### Flips we made

To try each kind of damage without a PC as well, we wrote damaged copies of 4817 into a 1.1, and of 5713 into the 1.4, and repaired them (*measured*, once each). Only 0 to 1, as when a cell loses its charge:

| Damage | What the console does with it | The way in |
|---|---|---|
| 6 bits in the kernel (1.1 and 1.4) | Black screen, no reset ("coma") | Short route |
| 10 bits, 3 of them in the part that the boot ROM checks (1.1) | Reset after 259 ms, then the SMC switches it off and on ("FRAG") | Short route |
| 1 bit in the X-codes: they wait for the SMBus for ever (1.1 and 1.4) | Resets after 319, 259, 259 and 239 ms, then off and on ("FRAG") | Loop route; the short route found nothing |
| The last 64 KB empty, as after a write that was cut off (1.1) | Reset after 259 ms, then off and on | Short route, without a pull |

Other bits in the X-codes can stop both routes. Then only the long one is left, with the wire to CE.

**An erase that was cut off** is worse than an empty chip: a flash chip first writes 0 everywhere, then erases. We cut the power 4 s into the erase of a 1.1 (*measured*, once). Its chip then began with
0, so the MCPX always chose the LPC header, whatever the Modxo did with D0. The dongle went on by itself: the short and the loop route could not work, the long one with CE did.
On the 1.4 we wrote 0 over the first 128 KB instead of cutting the power, with the same result.

## The flasher

It runs from RAM without a kernel ([flasher/tsop_flasher.cpp](../flasher/tsop_flasher.cpp), [flasher/tsop_flash.h](../flasher/tsop_flash.h)).

1. It checks the CRC of the image in RAM, asks the chip for its ID, and checks that the boot block is not locked. If any of this is wrong, it erases nothing.
2. It erases the whole chip (the Atmel's top 16 KB have no erase command of their own) and reads all of it twice: only FF everywhere counts as erased.
3. It writes from the lowest address up, so the X-codes come first, and reads every byte back. A 1 MB chip gets the 256 KB image four times.
4. It compares the whole chip twice. If anything differs it starts over, up to 5 times.
5. If it still fails: started from the PC, it does not reset the console, because the image is still in RAM and the way back in may be gone. Started from the Modxo,
   it reports the failure and resets, because the Modxo has the image too.

On the 1.4 (256 KB) the erase took 6 s and writing 15 s, on the 1.0 (1 MB) 12 s and 55 s. On the 1.1 (1 MB) the erase took 17 s, and everything from the landing to the reset 94 s.

The chip must be writable: the write-enable points have to be bridged, as for any TSOP flash. On a 1.0 they are R7D3 on the top and **R7R4** on the bottom, not R7R3 right above it,
which has a resistor on it. Without them the chip answers no ID command, and the flasher stops because it does not know the chip.

Never send the Atmel `AA 55 80 AA 55 40`. It locks the boot block for good.

## Wiring of the test setup

A 1.0 needs nothing from this table on the fast route. Modxo pins are for the RP2040-Zero ("tiny") board. The usual Modxo connections (LAD0-3, LCLK, LRESET, D0, power) stay as they are.

| From | To | Needed for |
|---|---|---|
| GPIO 12 | LPC header pin 14 (SDA) | Long route: SMC |
| GPIO 13 | LPC header pin 13 (SCL) | Long route: SMC |
| LPC header pin 9 or 15 (3.3 V), through 2 k | R7E3 (1.2 to 1.4) or R7E10 (1.1), the end that is not ground | Long route: power button input |
| GPIO 26 (GPIO 9 on a Pico or YD-RP2040, not tried), directly like D0 | D1 of the TSOP: pin 26 of a 40-pin chip (1.0, 1.1), pin 22 of a 32-pin one (1.4). Next to D0, which is pin 25 or 21 | Long route: chipset watchdog |
| GPIO 14, through 2 k | TSOP pin 30 (CE; the board has 10 k to ground there) | Switching the TSOP off, to make a damaged or good chip look empty |

- There are two board designs: 1.0 and 1.1 share one, 1.2 to 1.4 the other, with the same part numbers within each. On a 1.0 and 1.1 the power button input is at **R7E10** (used on a 1.1), and the
  TSOP's CE at **R7D1**, the end next to the chip (used on a 1.1). Not pin 30 there: the chip is in another package.
- On both designs D1 also comes up at a via outside the chip, and has a round test pad on the underside. Pictures: [use.md](use.md#wires-for-an-empty-chip). The via was used on a 1.1; the one of the
  1.2 to 1.4 was found by following the tracks on scans, and used on a 1.4.
- CE of a 1.2 to 1.4 is also at R7C13, the end that is not ground (from the scans). We used pin 30.
- Check with a meter, console off, before connecting: the resistor's far end and TSOP pin 30 each have about 10 k to ground, and pin 30 does not touch pins 29 or 31.
  The part numbers come from one schematic and were checked on a 1.4 only.
- The Modxo finds out by itself whether the wire to CE is there: it lets go of GPIO 14 for 20 us, with its weak pull-up on, and the console's 10 k pull a connected wire low (*measured*: yes with
  the wire on a 1.4, no on an unused pin). Without the wire it never drives D0 high, since the chip would work against that.
- Do not ground TSOP pin 9 (RESET) to switch the chip off. In the schematic it is tied to A18, an output of the MCPX, and grounding it shorts that output.
- Take the 3.3 V from the console, not from the Modxo: the Modxo also runs from USB, and would feed the MCPX while the console is off.
- With the TSOP off nobody drives D0, and it falls to 0, which means "boot from LPC". So the Modxo drives it high itself, except for the 0.7 ms in which the chipset reads its settings.

## The long route on a really empty chip

The first tests on the 1.4 only made its chip look empty: it was switched off through CE 0.5 ms after the reset, so the chipset still read valid settings from it. An empty chip gives FF there, and
needs D0 and D1 low instead. With both, an empty 1.1 (Hynix HY29F080) was repaired in one go, from power-on and without a PC (*measured*, once). So was an empty 1.4
(Atmel AT49F002), without the wire to CE, and as fast up to the landing. The 1.1:

| Time | |
|---|---|
| 0:00 | Power on. The program on the TV starts, counts down, and tries the short route, then the loop route. Neither can work with an empty chip |
| 2:18 | Reset into the empty chip |
| 10:28 | The first read at 8B1C233F, after 490 s |
| 12:02 | Erased, written and compared: no byte different. Reset |
| 12:46 | The TV has shown "Repaired", and the console starts its own BIOS |

Not shown yet:

- A 1.2 or 1.3. They have the same board design as the 1.4.
