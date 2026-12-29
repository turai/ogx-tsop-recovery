// Writes a whole TSOP: the 5 V chips with AMD's commands at 5555/2AAA. A 1 MB chip gets the 256 KB image four times, which is what the MCPX sees of a small one.
// Bus: Read(offset), Write(offset, value), WaitUs(us), Say(text, number). Tested against simulated chips: tsop_flash_test.cpp.
#pragma once
#include <stdint.h>

namespace tsop {
constexpr uint32_t SIZE = 0x40000, BOOT_BLOCK = 0x3C000; // the image's size; the Atmel's top 16 KB
constexpr int ROUNDS = 5, TRIES = 20, STILL_MS = 20000;

enum Result { OK, WRONG_CHIP, LOCKED, BAD_IMAGE, ERASE_FAILED, PROGRAM_FAILED, WRONG_CONSOLE }; // the last: tsop_flasher.cpp

struct Chip {
    uint8_t maker, device;
    uint32_t size;
    int eraseSeconds;   // more than the datasheet's limit: an old chip gets time
    const char *name;
};
// IDs and sizes as in XBlast OS and cromwell (both GPL-2.0). Winbond's are left out: how their boot block lock is read has to be looked up first.
constexpr Chip CHIPS[] = {
    {0x1F, 0x08, 0x40000, 30, "Atmel AT49F002(N)T"}, // a 1.4
    {0x20, 0xF1, 0x100000, 200, "ST M29F080"},       // a 1.0
    {0x01, 0xD5, 0x100000, 200, "AMD Am29F080"},
    {0x04, 0xD5, 0x100000, 200, "Fujitsu MBM29F080"},
    {0xAD, 0xD5, 0x100000, 200, "Hynix HY29F080"},
    {0xC2, 0xD5, 0x100000, 200, "Macronix MX29F080"},
    {0x01, 0xB0, 0x40000, 60, "AMD Am29F002T"},
    {0x01, 0x34, 0x40000, 60, "AMD Am29F002B"},
    {0x04, 0xB0, 0x40000, 60, "Fujitsu MBM29F002T"},
    {0x04, 0x34, 0x40000, 60, "Fujitsu MBM29F002B"},
    {0x20, 0xB0, 0x40000, 60, "ST M29F002T"},
    {0x20, 0x34, 0x40000, 60, "ST M29F002B"},
    {0xAD, 0xB0, 0x40000, 60, "Hynix HY29F002T"},
    {0xC2, 0xB0, 0x40000, 60, "Macronix MX29F002T"},
    {0xC2, 0x34, 0x40000, 60, "Macronix MX29F002B"},
};

inline uint32_t Crc32(const uint8_t *data, uint32_t length) {
    uint32_t crc = 0xFFFFFFFF;
    while (length--) {
        crc ^= *data++;
        for (int i = 0; i < 8; i++)
            crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320 : 0);
    }
    return ~crc;
}

template <class Bus> void Command(Bus &bus, uint8_t command) {
    bus.Write(0x5555, 0xAA);
    bus.Write(0x2AAA, 0x55);
    bus.Write(0x5555, command);
}

// Only a chip of the list, and only if none of it is protected. Changes nothing. id: maker << 8 | device. chip: the list's entry, null if there is none.
template <class Bus> Result Check(Bus &bus, uint32_t *id = nullptr, const Chip **chip = nullptr) {
    Command(bus, 0x90);
    bus.WaitUs(10);
    uint8_t maker = bus.Read(0), device = bus.Read(1);
    const Chip *found = nullptr;
    for (const Chip &c : CHIPS)
        if (c.maker == maker && c.device == device)
            found = &c;
    // Address 2 of each sector: bit 0 is its protection. The smallest sectors are 8 KB. The Atmel has it for the boot block only.
    uint32_t locked = 0;
    if (found && maker == 0x1F)
        locked = bus.Read(BOOT_BLOCK + 2) & 1;
    else if (found)
        for (uint32_t sector = 0; sector < found->size; sector += 0x2000)
            locked += bus.Read(sector + 2) & 1;
    Command(bus, 0xF0);
    bus.Write(0, 0xFF); // the way back for chips with Intel's commands (Sharp); no command to the others
    bus.WaitUs(10);
    if (id)
        *id = (uint32_t)maker << 8 | device;
    if (chip)
        *chip = found;
    bus.Say("chip", (uint32_t)maker << 8 | device);
    if (!found)
        return WRONG_CHIP;
    bus.Say(found->name, found->size);
    bus.Say("protected", locked);
    return locked ? LOCKED : OK;
}

template <class Bus> uint32_t Differences(Bus &bus, const uint8_t *image, uint32_t size = SIZE) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < size; i++)
        n += bus.Read(i) != image[i % SIZE];
    return n;
}

// Bit 6 changes with every read while the chip works. With bit 5 set as well it has given up, and stays so until F0.
template <class Bus> bool GaveUp(Bus &bus) {
    uint8_t a = bus.Read(0), b = bus.Read(0);
    if (!((a ^ b) & 0x40) || !(b & 0x20))
        return false;
    a = bus.Read(0), b = bus.Read(0); // it may have finished in between
    return (a ^ b) & 0x40;
}

template <class Bus> uint32_t FirstNotErased(Bus &bus, uint32_t from, uint32_t size) {
    while (from < size && bus.Read(from) == 0xFF)
        from++;
    return from;
}

// Only a chip that reads FF everywhere, twice, has finished. A 1.0's M29F080 looked finished after some 4 s, and gave status bytes for 4 s more; taken at its word,
// a good erase counted as failed (2026-12-29).
template <class Bus> bool Erase(Bus &bus, const Chip &chip) {
    Command(bus, 0x80);
    Command(bus, 0x10);
    bus.WaitUs(1000);
    uint32_t at = 0;
    int still = 0, shown = 0; // ms without a sign of work
    uint8_t last = 0;
    for (int ms = 0; ms < chip.eraseSeconds * 1000 && still < STILL_MS; ms++) {
        uint32_t next = FirstNotErased(bus, at, chip.size);
        ms += (int)((next - at) / 256); // about as long as that takes
        at = next;
        if (at == chip.size) {
            at = FirstNotErased(bus, 0, chip.size);
            if (at == chip.size) {
                bus.Say("erased, ms", (uint32_t)ms);
                return true;
            }
        }
        uint8_t a = bus.Read(at), b = bus.Read(at);
        still = a == b && a == last ? still + 1 : 0; // two reads in a row are often the same while it works: the console reads the chip more than once for each
        last = b;
        if (!still && shown < 6) { // for the log: what the chip shows meanwhile
            shown++;
            bus.Say("erasing, ms", (uint32_t)ms);
            bus.Say("  address, two reads", at << 16 | (uint32_t)a << 8 | b);
        }
        if (GaveUp(bus)) {
            bus.Say("the chip gave up erasing, ms", (uint32_t)ms);
            break;
        }
        bus.WaitUs(1000);
    }
    Command(bus, 0xF0);
    uint32_t left = 0;
    for (uint32_t i = 0; i < chip.size; i++)
        left += bus.Read(i) != 0xFF;
    bus.Say("bytes not erased", left);
    return left == 0;
}

// Clears bits only: fails on a bit that is 0 and should be 1.
template <class Bus> bool ProgramByte(Bus &bus, uint32_t offset, uint8_t value) {
    for (int attempt = 0; attempt < TRIES; attempt++) {
        uint8_t now = bus.Read(offset);
        if (now == value && bus.Read(offset) == value)
            return true;
        if (value & ~now)
            return false;
        Command(bus, 0xA0);
        bus.Write(offset, value);
        bool done = false;
        for (int us = 0; us < 1000 && !done; us += 2) { // 50 us at most by the Atmel's datasheet; the 1 MB chips take longer, some 10 to 300
            bus.WaitUs(2);
            done = bus.Read(offset) == value && bus.Read(offset) == value;
        }
        if (!done) { // it may have given up, and then answers nothing but F0
            Command(bus, 0xF0);
            bus.WaitUs(10);
        }
    }
    return false;
}

// Erases and writes the chip until it holds the image. crc: the image's, from the PC, so that an image damaged in RAM is noticed before the erase.
// From the lowest address up: the X-codes come first, and with them back our short way in works again, should the rest be interrupted. On a 1.0 the
// way in is the chip's empty end (docs/how-it-works.md, "Fast route"), which is written last.
template <class Bus> Result Flash(Bus &bus, const uint8_t *image, uint32_t crc) {
    if (Crc32(image, SIZE) != crc)
        return BAD_IMAGE;
    const Chip *chip = nullptr;
    if (Result r = Check(bus, nullptr, &chip); r != OK)
        return r;
    if (Differences(bus, image, chip->size) == 0)
        return OK;
    Result result = PROGRAM_FAILED;
    for (int round = 0; round < ROUNDS; round++) {
        bus.Say("round", (uint32_t)round);
        if (!Erase(bus, *chip)) {
            result = ERASE_FAILED;
            continue;
        }
        result = PROGRAM_FAILED;
        uint32_t failed = 0;
        for (uint32_t i = 0; i < chip->size; i++) {
            if (i % 0x8000 == 0)
                bus.Say("writing", i);
            failed += !ProgramByte(bus, i, image[i % SIZE]);
        }
        uint32_t different = Differences(bus, image, chip->size);
        bus.Say("bytes failed", failed);
        bus.Say("bytes different", different);
        if (!different && !Differences(bus, image, chip->size))
            return OK;
    }
    return result;
}
} // namespace tsop
