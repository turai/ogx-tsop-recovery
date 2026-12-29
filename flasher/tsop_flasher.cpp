// Writes the image that the loader (rescue_loader.S) left in RAM to the TSOP, on the bare console (tsop_bare.h). Action 3: everything but the erase and the writing.
// +100: started by the Modxo's loader (rescue.py): Modxo has answered the SMC, we must not, and the result goes into the Modxo (progress.h).
// Action 4 with Confirm: erases and writes. If that fails it does not reset: the image is still in RAM and the way back in may be gone.
// (With +100 it does: the Modxo has the image, and the long route works for an empty chip.)
#include "tsop_bare.h"
#include "tsop_flash.h"
#include "progress.h"

struct Order { // at 018FFFF0, before the image
    u32 confirm, crc, dump, mcpx; // dump: 1: print 1 MB of the flash window (tsop_dump.py), only without Confirm. mcpx: the image is for 10: MCPX 1.0, 11: 1.1 and later
};
constexpr u32 CONFIRM = 0x45534152;
static auto &order = *(volatile Order *)0x018FFFF0;
static auto image = (const u8 *)0x01900000;

struct Console {
    // 1 MB of the window: all of a big chip, or a small one four times. Not the window's end: a read of FFFFFE00, where the boot ROM was, hangs the console.
    static constexpr u32 BASE = 0xFFE00000;
    u8 Read(u32 offset) { return *(volatile u8 *)(BASE + offset); }
    void Write(u32 offset, u8 v) { *(volatile u8 *)(BASE + offset) = v; }
    void WaitUs(u32 us) { for (auto end = Tsc() + us * 734ull; Tsc() < end;); }
    void Say(const char *text, u32 number) { Text("FLASH "), Text(text), Char(' '), Hex(number, 8), Char('\n'); }
};

// The Modxo may have had the chip switched off until now. Up to 10 s, until it has given the same ID for 1 s, one that is not what it reads as otherwise (a
// chip that ignores the commands never does: then we go on and Check refuses it).
static void WaitForChip(Console &bus) {
    Text("FLASH waiting for the chip\n");
    u32 last = 0;
    for (u32 tries = 0, good = 0; tries < 100 && good < 10; tries++) {
        u32 plain = bus.Read(0) | bus.Read(1) << 8;
        tsop::Command(bus, 0x90);
        bus.WaitUs(10);
        u32 id = bus.Read(0) | bus.Read(1) << 8;
        good = id == last && id != plain ? good + 1 : 0;
        last = id;
        tsop::Command(bus, 0xF0);
        bus.Write(0, 0xFF);
        Wait(100);
    }
}

// A chip Check does not know: what it answers to both kinds of ID command. The same bytes three times: it takes no commands (write enable not bridged?).
static void Unknown(Console &bus) {
    auto four = [&](const char *text) {
        bus.WaitUs(1000);
        bus.Say(text, (u32)bus.Read(0) << 24 | bus.Read(1) << 16 | bus.Read(2) << 8 | bus.Read(3));
    };
    four("unknown chip, bytes 0-3:");
    tsop::Command(bus, 0x90);
    four("the same, AMD's ID command:");
    tsop::Command(bus, 0xF0);
    bus.Write(0, 0xF0);
    bus.Write(0, 0x90);
    four("the same, Intel's:");
    bus.Write(0, 0xFF);
    four("after the reset commands:");
    // Do our writes reach the flash bus? D0 is seen by the Modxo (BUS_CONTROL_D0): bit 2 it has fallen, 3 it has risen. Reads first, to see that this works.
    auto edges = [&](const char *text, bool write, u8 first, u8 second) { // both with other values in bit 0
        Out8(0xDEBD, 0);
        for (int i = 0; i < 64; i++) {
            write ? bus.Write(0, first) : (void)bus.Read(first);
            write ? bus.Write(0, second) : (void)bus.Read(second);
        }
        bus.Say(text, In8(0xDEBD) & 0xF);
    };
    bus.Read(1);
    edges("D0 (4 fell, 8 rose) while nothing is read or written:", false, 1, 1);
    edges("while bytes 0 and 1 are read:", false, 0, 1);
    edges("while F0 and FF are written:", true, 0xF0, 0xFF);
}

// 1 MB; tsop_dump.py reads the lines.
static void Dump() {
    for (u32 offset = 0; offset < 0x100000; offset += 32) {
        u32 sum = offset;
        Text("T0 "), Hex(offset, 5), Char(' ');
        for (u32 i = 0; i < 32; i++) {
            u8 b = *(volatile u8 *)(Console::BASE + offset + i);
            Hex(b, 2), sum = (sum << 1 | sum >> 31) ^ b;
        }
        Char(' '), Hex(sum, 8), Char('\n');
    }
}

// The program on the TV has checked this already. Here once more, from the chip itself, because the wrong image would leave a console that does not start.
static bool RightConsole(u32 mcpx) {
    Out32(0xCF8, 0x80000808);
    u8 revision = (u8)In32(0xCFC); // of the MCPX's ISA bridge: up to B3 it is a 1.0
    Text("FLASH MCPX revision "), Hex(revision, 2), Char('\n');
    return (mcpx != 0x10 && mcpx != 0x11) || (mcpx == 0x10) == (revision <= 0xB3);
}

static progress::Record Load() {
    progress::Record r;
    Out8(progress::PORT_INDEX, 0);
    for (u32 i = 0; i < sizeof(r); i++)
        ((u8 *)&r)[i] = In8(progress::PORT_DATA);
    if (r.magic != progress::MAGIC) {
        for (u32 i = 0; i < sizeof(r); i++)
            ((u8 *)&r)[i] = 0;
        r.magic = progress::MAGIC;
    }
    return r;
}

// Not waited for longer than 3 s: the repair goes on without it.
static void Save(const progress::Record &r) {
    Out8(progress::PORT_INDEX, 0);
    for (u32 i = 0; i < sizeof(r); i++)
        Out8(progress::PORT_DATA, ((const u8 *)&r)[i]);
    Out8(progress::PORT_COMMIT, 1);
    for (u32 ms = 0; ms < 3000 && In8(progress::PORT_COMMIT) == 1; ms++)
        Wait(1);
}

extern "C" void Main() {
    bool rescue = Action & 0x100;
    Start(!rescue);
    bool write = (Action & 0xFF) == 4 && order.confirm == CONFIRM;
    order.confirm = 0; // once
    Console bus;
    progress::Record record{};
    if (rescue) {
        Out8(0xDEB7, 6); // the TSOP on in any case
        record = Load();
        record.stage = progress::WORKING;
        record.flags = (u8)((record.flags & progress::LONG_ROUTE) | (write ? progress::WRITE : 0));
        Save(record);
        WaitForChip(bus);
    }
    u32 crc = tsop::Crc32(image, tsop::SIZE), id = 0;
    bool good = crc == order.crc;
    bus.Say("image crc", crc);
    bus.Say("image good", good);
    const tsop::Chip *chip = nullptr;
    tsop::Result result = good ? tsop::Check(bus, &id, &chip) : tsop::BAD_IMAGE;
    if (!RightConsole(order.mcpx) && write && result == tsop::OK)
        result = tsop::WRONG_CONSOLE;
    bus.Say("check", result);
    if (result == tsop::WRONG_CHIP)
        Unknown(bus);
    u32 size = chip ? chip->size : tsop::SIZE;
    u32 different = tsop::Differences(bus, image, size);
    bus.Say("bytes different", different);
    if (result == tsop::OK && !different)
        record.flags |= progress::ALREADY_RIGHT;
    if (write && result == tsop::OK && different) {
        if (rescue) {
            record.stage = progress::WRITING;
            Save(record);
        }
        result = tsop::Flash(bus, image, order.crc);
        different = tsop::Differences(bus, image, size);
    }
    if (write)
        bus.Say("result", result);
    if (rescue) {
        record.stage = progress::FINISHED;
        record.result = result;
        record.maker = (u8)(id >> 8), record.device = (u8)id, record.size = (u8)(size / tsop::SIZE);
        record.different = different;
        Save(record);
    } else if (result == tsop::ERASE_FAILED || result == tsop::PROGRAM_FAILED) {
        Text("FLASH stopped, power stays on\n");
        return;
    }
    if (!write && order.dump == 1) // last: the result is saved, should this hang
        Dump();
    Finish();
}
