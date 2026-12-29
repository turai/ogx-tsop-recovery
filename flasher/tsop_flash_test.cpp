// Tests tsop_flash.h against simulated chips on the PC: the 1.4's AT49F002T and the 1.0's 1 MB M29F080. They are strict: a wrong command sequence, a command
// while busy, a boot block lockout command or a write from 0 to 1 ends the test.
#include "tsop_flash.h"
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <vector>

#define REQUIRE(x) do { if (!(x)) { printf("%s: FAILED line %d: %s\n", name, __LINE__, #x); exit(1); } } while (0)
static const char *name = "";

struct Chip {
    std::vector<uint8_t> cells = std::vector<uint8_t>(tsop::SIZE);
    uint8_t maker = 0x1F, device = 0x08;
    int protectedSector = -1;         // of the 1 MB chip's 16
    int hangingPrograms = 0, hangingErases = 0; // these fail as the 1 MB chip does it: bit 6 toggles on, bit 5 is 1, until F0
    bool gaveUp = false;
    int looksFinished = 0;            // in the middle of an erase, for 3 s: 1: the same status byte again and again; 2: FF at address 0
    uint32_t Size() const { return (uint32_t)cells.size(); }
    bool Big() const { return Size() > tsop::SIZE; }
    bool locked = false, id = false, strict0to1 = true;
    uint64_t now = 0, busyUntil = 0;
    int step = 0, erases = 0, programs = 0;
    bool erasePrefix = false, program = false, erasing = false;
    uint32_t busyAt = 0; uint8_t busyValue = 0; bool toggle = false;
    // Faults
    int weakErases = 0;               // this many erases leave a byte unerased
    int failingPrograms = 0;          // this many programs do nothing
    int stuckLow = -1;                // a byte whose bit 0 is always 0
    int cutAfter = -1;                // power is lost after this many programs
    struct PowerLost {};

    uint8_t Cell(uint32_t a) { return (int)a == stuckLow ? cells[a] & 0xFE : cells[a]; }
    uint8_t Read(uint32_t a) {
        REQUIRE(a < Size());
        now += 1;
        if (now < busyUntil || gaveUp) {
            if (looksFinished && erasing && busyUntil - now > 20000000 && busyUntil - now < 23000000) {
                if (looksFinished == 1)
                    return 0x4C;
                if (a == 0)
                    return 0xFF;
            }
            toggle = !toggle;
            return (uint8_t)((erasing ? 0x00 : ~busyValue & 0x80) | (toggle ? 0x40 : 0) | (gaveUp && now >= busyUntil ? 0x20 : 0));
        }
        if (id && Big()) {
            REQUIRE(a < 2 || a % 0x2000 == 2); // where the datasheet says something about it
            return a == 0 ? maker : a == 1 ? device : (int)(a >> 16) == protectedSector;
        }
        if (id)
            return a == 0 ? maker : a == 1 ? device : a == tsop::BOOT_BLOCK + 2 ? (cells[a] & 0xFE) | locked : cells[a] & 0xFE;
        return Cell(a);
    }
    void Write(uint32_t a, uint8_t v) {
        now += 1;
        REQUIRE(now >= busyUntil);
        if (gaveUp) { // it takes the F0, alone or after AA 55
            if (v == 0xF0)
                gaveUp = false;
            return;
        }
        if (program) {
            program = false;
            if (cutAfter >= 0 && programs >= cutAfter)
                throw PowerLost{};
            programs++;
            REQUIRE(!(v & ~cells[a]) || !strict0to1);
            if (failingPrograms > 0)
                failingPrograms--;
            else if (hangingPrograms > 0)
                hangingPrograms--, gaveUp = true;
            else if (!(locked && a >= tsop::BOOT_BLOCK))
                cells[a] &= v;
            busyUntil = now + (Big() ? 150 : 12), busyAt = a, busyValue = v, erasing = false;
            return;
        }
        if (step == 0 && v == 0xFF) return; // no command
        if (step == 0) { REQUIRE(a == 0x5555 && v == 0xAA); step = 1; return; }
        if (step == 1) { REQUIRE(a == 0x2AAA && v == 0x55); step = 2; return; }
        step = 0;
        REQUIRE(a == 0x5555);
        if (erasePrefix) {
            erasePrefix = false;
            REQUIRE(v == 0x10); // not 40, the lockout
            erases++;
            erasing = true;
            if (hangingErases > 0) {
                hangingErases--, gaveUp = true, busyUntil = now + 2000000;
                return;
            }
            for (uint32_t i = 0; i < (locked ? tsop::BOOT_BLOCK : Size()); i++)
                cells[i] = 0xFF;
            if (weakErases > 0)
                weakErases--, cells[0x1234] = 0x7F;
            busyUntil = now + (Big() ? 60000000 : 4000000);
            return;
        }
        REQUIRE(!id || v == 0xF0);
        if (v == 0x90) id = true;
        else if (v == 0xF0) id = false;
        else if (v == 0x80) erasePrefix = true;
        else if (v == 0xA0) program = true;
        else REQUIRE(!"unknown command");
    }
    void WaitUs(uint32_t us) { now += us; }
    void Say(const char *, uint32_t) {}
};

int main(int argc, char **argv) {
    std::vector<uint8_t> image(tsop::SIZE), old(tsop::SIZE);
    srand(1);
    for (auto &b : image) b = (uint8_t)(rand() >> 7);
    for (auto &b : old) b = (uint8_t)(rand() >> 7);
    for (int i = 0x30000; i < 0x31000; i++) image[i] = 0xFF;
    if (argc == 3) { // the real files: what is in the chip, what goes in
        for (int i = 0; i < 2; i++) {
            FILE *f = fopen(argv[1 + i], "rb");
            if (!f || fread((i ? image : old).data(), 1, tsop::SIZE, f) != tsop::SIZE) { printf("cannot read %s\n", argv[1 + i]); return 1; }
            fclose(f);
        }
    }
    uint32_t crc = tsop::Crc32(image.data(), tsop::SIZE);
    REQUIRE(tsop::Crc32((const uint8_t *)"123456789", 9) == 0xCBF43926);
    auto run = [&](Chip &c) { return tsop::Flash(c, image.data(), crc); };
    auto fresh = [&](const char *n) { name = n; Chip c; c.cells = old; return c; };
    { auto c = fresh("normal"); REQUIRE(run(c) == tsop::OK && c.cells == image && c.erases == 1 && !c.id); printf("normal: %.1f s simulated\n", (double)c.now / 1e6); }
    { auto c = fresh("already right"); c.cells = image; REQUIRE(run(c) == tsop::OK && c.erases == 0 && c.programs == 0); }
    { auto c = fresh("empty chip"); c.cells.assign(tsop::SIZE, 0xFF); REQUIRE(run(c) == tsop::OK && c.cells == image); }
    { auto c = fresh("other chip"); c.device = 0x07; REQUIRE(run(c) == tsop::WRONG_CHIP && c.cells == old && c.erases == 0 && !c.id);
      uint32_t id = 0; REQUIRE(tsop::Check(c, &id) == tsop::WRONG_CHIP && id == 0x1F07); }
    { auto c = fresh("locked"); c.locked = true; REQUIRE(run(c) == tsop::LOCKED && c.cells == old && c.erases == 0 && !c.id); }
    { auto c = fresh("damaged image"); auto bad = image; bad[5] ^= 1; REQUIRE(tsop::Flash(c, bad.data(), crc) == tsop::BAD_IMAGE && c.erases == 0 && c.cells == old); }
    { auto c = fresh("two weak erases"); c.weakErases = 2; REQUIRE(run(c) == tsop::OK && c.cells == image && c.erases == 3); }
    { auto c = fresh("failing programs"); c.failingPrograms = 15; REQUIRE(run(c) == tsop::OK && c.cells == image && c.erases == 1); }
    { auto c = fresh("dead byte"); c.stuckLow = 0x2000; image[0x2000] |= 1; crc = tsop::Crc32(image.data(), tsop::SIZE); REQUIRE(run(c) != tsop::OK && c.erases == tsop::ROUNDS); }
    { auto c = fresh("power lost, then again"); c.cutAfter = 0x9000; bool lost = false; try { run(c); } catch (Chip::PowerLost) { lost = true; } REQUIRE(lost);
      REQUIRE(!memcmp(c.cells.data(), image.data(), 0x1000)); Chip d; d.cells = c.cells; REQUIRE(run(d) == tsop::OK && d.cells == image); }
    { auto c = fresh("check only"); REQUIRE(tsop::Check(c) == tsop::OK && c.cells == old && c.erases == 0 && c.programs == 0 && !c.id); }
    // 1 MB
    image[0x2000] |= 1;
    std::vector<uint8_t> four, oldBig(0x100000);
    for (int i = 0; i < 4; i++)
        four.insert(four.end(), image.begin(), image.end());
    for (auto &b : oldBig) b = (uint8_t)(rand() >> 7);
    auto big = [&](const char *n) { name = n; Chip c; c.cells = oldBig; c.maker = 0x20, c.device = 0xF1; return c; };
    { auto c = big("1 MB"); REQUIRE(run(c) == tsop::OK && c.cells == four && c.erases == 1 && !c.id); printf("1 MB: %.1f s simulated\n", (double)c.now / 1e6); }
    { auto c = big("1 MB, already right"); c.cells = four; REQUIRE(run(c) == tsop::OK && c.erases == 0 && c.programs == 0); }
    { auto c = big("1 MB, wrong only in the last quarter"); c.cells = four; c.cells[0xFFFFF] ^= 1; REQUIRE(run(c) == tsop::OK && c.erases == 1 && c.cells == four); }
    { auto c = big("1 MB, empty"); std::fill(c.cells.begin(), c.cells.end(), 0xFF); REQUIRE(run(c) == tsop::OK && c.cells == four); }
    for (int s : {0, 7, 15}) { auto c = big("1 MB, protected sector"); c.protectedSector = s; REQUIRE(run(c) == tsop::LOCKED && c.cells == oldBig && c.erases == 0 && !c.id); }
    { auto c = big("1 MB, unknown"); c.device = 0xF2; REQUIRE(run(c) == tsop::WRONG_CHIP && c.cells == oldBig && c.erases == 0 && !c.id); }
    { auto c = big("1 MB, gives up programming 30 times"); c.hangingPrograms = 30; REQUIRE(run(c) == tsop::OK && c.cells == four); }
    { auto c = big("1 MB, gives up erasing twice"); c.hangingErases = 2; REQUIRE(run(c) == tsop::OK && c.cells == four && c.erases == 3); }
    { auto c = big("1 MB, never erases"); c.hangingErases = 99; REQUIRE(run(c) == tsop::ERASE_FAILED && c.erases == tsop::ROUNDS && c.now < 60000000); }
    for (int how : {1, 2}) { auto c = big("1 MB, looks finished early"); c.looksFinished = how; REQUIRE(run(c) == tsop::OK && c.cells == four && c.erases == 1); }
    { auto c = big("1 MB, dead first byte"); c.stuckLow = 0; REQUIRE(run(c) != tsop::OK && c.erases == tsop::ROUNDS); }
    { auto c = big("1 MB, check only"); const tsop::Chip *chip = nullptr; uint32_t id = 0;
      REQUIRE(tsop::Check(c, &id, &chip) == tsop::OK && id == 0x20F1 && chip && chip->size == 0x100000 && c.cells == oldBig && c.erases == 0 && c.programs == 0 && !c.id); }
    printf("all passed\n");
}
