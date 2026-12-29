// The rescue without a PC (docs/use.md): what the TV shows. The console boots this from the Modxo, whatever is in its TSOP. It says
// what will happen, has the console reset into the fast, the short or the long route (README), and is started again by the flasher to show the result.
// Between two starts only the Modxo remembers (flasher/progress.h). The BIOS image, the flasher and the settings come from the rescue area (flasher/rescue.py).
//
// DEMO=1..: no Modxo needed (xemu); each number shows one screen.
#include <xodk.hpp>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <thread>
#include <xodk/console/kernel.h>
#include "../flasher/progress.h"

#define QUOTED_(text) #text
#define QUOTED(macro) QUOTED_(macro) // RESCUE_VERSION: from the Makefile

using namespace xodk;
using progress::Next;
using progress::Record;

namespace {

// Modxo's registers (modxo/modxo/include/modxo/lpc_bus_control.h).
constexpr uint16_t MODXO_ID = 0xDEB0, MODXO_MODE = 0xDEB1, PULL_DELAY = 0xDEB4, PULL_LENGTH = 0xDEB6, MODXO_SMC = 0xDEB7,
                   MODXO_D0 = 0xDEBD, EARLY_PULL = 0xDEBE, RESET = 0xCF9;
constexpr uint8_t MODXO_ID_VALUE = 0x54, D0_RELEASED = 0x02;
constexpr uint8_t ANSWER_SMC = 1, RECOVER_20_MIN = 8, RECOVER_15_S = 9, TSOP_ON = 10, WATCH_OWN_BIOS = 11, HIDE_TSOP = 15, CATCH = 18, PULL_D1 = 19, FIND_CE = 21, CE_FOUND = 0x10, IMAGES[] = {16, 17, 20};

constexpr uint32_t AREA = 0x90000000, IMAGE_SIZE = 0x40000, HEADER = AREA + 0x40800, RAM_LIST = AREA + 0x42000;
constexpr uint32_t OPTION_NO_LONG = 2, OPTION_NOT_KNOWN = 4, OPTION_NO_FOCUS = 8, OPTION_LOOP = 16, OPTION_LONG = 32, ALL_CONSOLES = 0xFF, CONFIRM = 0x45534152;
constexpr uint32_t SMC = 0x20, EEPROM = 0xA8, FOCUS = 0xD4; // SMBus. FOCUS: the video encoder of the 1.4
constexpr uint16_t FOCUS_PIN = 0x80CE; // bit 5: here a stock BIOS from 5101 on asks whether the encoder is the Focus
constexpr int COUNTDOWN = 30;

struct Header { // rescue.py. One for each BIOS image in the dongle, up to three
    char magic[4];
    uint32_t program, confirm, crc, forFlasher[2];
    uint32_t options;
    uint16_t pullDelay, pullLength; // 0.1 ms; length 0: PULLS' for this console
    uint32_t mcpx;                  // 0x10, 0x11, ALL_CONSOLES: which consoles the image is for
    char name[32];
    uint8_t earlyPull[4];           // for EARLY_PULL
};

// Short route: D0 is held low while the boot ROM reads what it checks of the TSOP's next stage. MCPX 1.0: one word, 66-67 ms after the reset (measured with 4034;
// 3944 has the same X-codes). 1.1: 5.4 ms long, at a time that depends on the console and its BIOS, so the Modxo looks for it (find_check.h).
// Loop route: any time while the TSOP's X-codes wait for the SMBus, from about 12 ms on. The pull ends when the console has left the flash.
struct Pull {
    uint16_t delay, length; // 0.1 ms
};
constexpr Pull PULL_1_0 = {620, 90}, PULL_1_1 = {0xFFFF, 30}, PULL_LOOP = {160, 30};

enum class Route { FAST, SHORT, LOOP, LONG };

Header Area;

enum Results { OK, WRONG_CHIP, LOCKED, BAD_IMAGE, ERASE_FAILED, PROGRAM_FAILED, WRONG_CONSOLE }; // tsop::Result (tsop_flash.h)

// --- Hardware

#ifndef DEMO
uint8_t In8(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

void Out8(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0, %1" ::"a"(value), "Nd"(port));
}

bool ReadPhysical(uint32_t address, void *to, uint32_t length) // multiples of 4
{
    auto from = static_cast<volatile uint32_t *>(MmMapIoSpace(address, length, PAGE_READWRITE | PAGE_NOCACHE));
    if (!from)
        return false;
    for (uint32_t i = 0; i < length / 4; i++)
        static_cast<uint32_t *>(to)[i] = from[i];
    MmUnmapIoSpace(const_cast<uint32_t *>(from), length);
    return true;
}

bool ReadSmBus(uint32_t device, uint32_t reg, uint8_t *value)
{
    ULONG got = 0;
    if (HalReadSMBusValue(static_cast<UCHAR>(device), static_cast<UCHAR>(reg), FALSE, &got) < 0)
        return false;
    *value = static_cast<uint8_t>(got);
    return true;
}

bool HasFocus() // asks three times: one failed read must not let a BIOS through that gives no picture
{
    uint8_t ignored;
    return ReadSmBus(FOCUS, 0, &ignored) || ReadSmBus(FOCUS, 0, &ignored) || ReadSmBus(FOCUS, 0, &ignored);
}

__attribute__((format(printf, 1, 2))) void Log(const char *format, ...) // on the Modxo's USB
{
    char text[200];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    for (const char *c = text; *c; c++)
        Out8(0x3F8, static_cast<uint8_t>(*c));
}

uint8_t McpxRevision() // of its ISA bridge
{
    ULONG value = 0;
    HalReadWritePCISpace(0, 1, 8, &value, sizeof(value), FALSE);
    return static_cast<uint8_t>(value);
}

Record Load()
{
    Record r;
    Out8(progress::PORT_INDEX, 0);
    for (uint32_t i = 0; i < sizeof(r); i++)
        reinterpret_cast<uint8_t *>(&r)[i] = In8(progress::PORT_DATA);
    return r;
}

bool Save(const Record &r)
{
    Out8(progress::PORT_INDEX, 0);
    for (uint32_t i = 0; i < sizeof(r); i++)
        Out8(progress::PORT_DATA, reinterpret_cast<const uint8_t *>(&r)[i]);
    Out8(progress::PORT_COMMIT, 1);
    for (int i = 0; i < 300 && In8(progress::PORT_COMMIT) == 1; i++)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return In8(progress::PORT_COMMIT) == 0;
}

// Straight into the RAM, past the cache: the reset comes next.
bool Plant(uint32_t address, const uint8_t *bytes, uint32_t length)
{
    auto to = static_cast<volatile uint8_t *>(MmMapIoSpace(address, length, PAGE_READWRITE | PAGE_NOCACHE));
    if (!to)
        return false;
    bool good = true;
    for (uint32_t i = 0; i < length; i++)
        to[i] = bytes[i];
    for (uint32_t i = 0; i < length; i++)
        good = good && to[i] == bytes[i];
    MmUnmapIoSpace(const_cast<uint8_t *>(to), length);
    return good;
}

// What the boot ROM finds in RAM at 0. Short route: the jump to the loader (mov eax, 90040000; jmp eax). Long route: there the X-codes put it, until then an
// endless loop.
bool PlantJump(bool longRoute)
{
    static const uint8_t jump[] = {0xB8, 0x00, 0x00, 0x04, 0x90, 0xFF, 0xE0, 0x90}, loop[] = {0xEB, 0xFE};
    return longRoute ? Plant(0, loop, sizeof(loop)) : Plant(0, jump, sizeof(jump));
}

bool SetPull(uint32_t delay, uint32_t length)
{
    Out8(PULL_DELAY, static_cast<uint8_t>(delay));
    Out8(PULL_DELAY + 1, static_cast<uint8_t>(delay >> 8));
    Out8(PULL_LENGTH, static_cast<uint8_t>(length));
    return In8(PULL_DELAY) == (delay & 0xFF) && In8(PULL_DELAY + 1) == delay >> 8 && In8(PULL_LENGTH) == length;
}

// For the next reset into the TSOP: D0 low while the chipset reads its settings from the chip. In an empty one they are all FF, and that hangs the console; so the
// Modxo gives them. After every write to MODXO_SMC that is not a RECOVER_: those clear it.
bool SetEarlyPull()
{
    for (uint8_t byte : Area.earlyPull)
        Out8(EARLY_PULL, byte);
    return In8(EARLY_PULL) == Area.earlyPull[3];
}

// D0 is let go, so the MCPX picks the TSOP. Does not return if it works.
void ResetToTsop()
{
    Out8(MODXO_MODE, D0_RELEASED);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    HalWriteSMBusValue(SMC, 0x02, FALSE, 0x01);
    std::this_thread::sleep_for(std::chrono::seconds(3));
    Out8(MODXO_MODE, 0); // still here
}

// Fast route, 1.0 only (docs/how-it-works.md, "Fast route"): after a reset through port CF9 that console has no boot ROM. The CPU starts in the TSOP, and whatever is there
// leads to one of the pieces of rescue.py's list, which have to be in RAM. One of them lies in the kernel, so from the first byte on nothing else may run. The SMC
// does not notice this reset. Returns if it did not work: false if the RAM did not take the pieces.
bool ResetFast()
{
    struct Piece {
        volatile uint8_t *to;
        const uint8_t *from;
        uint32_t length;
        uint8_t before[0x400];
    };
    static Piece pieces[8];
    alignas(4) static uint8_t list[0x330], vectors[0x400];
    int count = 0;
    auto add = [&](uint32_t address, const uint8_t *from, uint32_t length) {
        if (count == 8 || length > sizeof(Piece::before))
            return false;
        auto to = static_cast<volatile uint8_t *>(MmMapIoSpace(address, length, PAGE_READWRITE | PAGE_NOCACHE));
        pieces[count].to = to, pieces[count].from = from, pieces[count].length = length;
        count++;
        return to != nullptr;
    };
    for (uint32_t i = 0; i < sizeof(vectors); i++) // every vector: 0000:0400
        vectors[i] = i % 4 == 1 ? 4 : 0;
    if (!ReadPhysical(RAM_LIST, list, sizeof(list)) || !add(0, vectors, sizeof(vectors)))
        return false;
    for (uint32_t at = 0;;) {
        uint32_t head[2]; // address, length
        if (at + sizeof(head) > sizeof(list))
            return false;
        memcpy(head, list + at, sizeof(head));
        at += sizeof(head);
        if (head[0] == 0xFFFFFFFF)
            break;
        if (head[1] > sizeof(list) - at || !add(head[0], list + at, head[1]))
            return false;
        at += (head[1] + 3) & ~3u;
    }
    if (count < 2)
        return false;
    if (!SetEarlyPull())
        return false;
    Out8(MODXO_MODE, D0_RELEASED);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    uint32_t flags;
    __asm__ volatile("pushfl\n popl %0\n cli\n wbinvd" : "=r"(flags)::"memory");
    bool good = true;
    for (int p = 0; p < count; p++)
        for (uint32_t i = 0; i < pieces[p].length; i++)
            pieces[p].before[i] = pieces[p].to[i];
    for (int p = 0; p < count; p++)
        for (uint32_t i = 0; i < pieces[p].length; i++)
            pieces[p].to[i] = pieces[p].from[i];
    for (int p = 0; p < count; p++)
        for (uint32_t i = 0; i < pieces[p].length; i++)
            good = good && pieces[p].to[i] == pieces[p].from[i];
    if (good) {
        Out8(RESET, 2);
        for (int i = 0; i < 100; i++)
            In8(MODXO_ID); // some 100 us
        Out8(RESET, 6);
        for (uint32_t i = 0; i < 1000000; i++) // seconds
            In8(MODXO_ID);
    }
    for (int p = count; p-- > 0;)
        for (uint32_t i = 0; i < pieces[p].length; i++)
            pieces[p].to[i] = pieces[p].before[i];
    __asm__ volatile("wbinvd\n pushl %0\n popfl" ::"r"(flags) : "memory", "cc");
    Out8(MODXO_MODE, 0);
    return good;
}

bool HasModxo() { return In8(MODXO_ID) == MODXO_ID_VALUE; }
#else
// A console 1.4 with a Modxo that shows screen DEMO.
uint8_t In8(uint16_t port) { return port == FOCUS_PIN ? 0x20 : port == MODXO_D0 && DEMO == 9 ? CE_FOUND : 0; }
void Out8(uint16_t, uint8_t) {}
Record Demo{progress::MAGIC, progress::NONE, OK, progress::WRITE, 0x1F, 0x08, 0, 0, 0, 0};
bool ReadPhysical(uint32_t address, void *to, uint32_t length)
{
    memset(to, 0, length);
    if (address == HEADER) {
        Header h{{'R', 'E', 'S', 'C'}, 2500, DEMO == 2 ? 0 : CONFIRM, 0x6AEF1234, {}, DEMO == 14 ? OPTION_NO_FOCUS : 0, 515, 30, DEMO == 8 || DEMO == 12 || DEMO == 13 ? 0x10u : 0x11u, "Microsoft 5713", {}};
        if (DEMO == 12) {
            strcpy(h.name, "MyBios");
            h.options |= OPTION_NOT_KNOWN;
        }
        if (DEMO == 14)
            strcpy(h.name, "Microsoft 4817");
        memcpy(to, &h, sizeof(h));
    }
    return true;
}
bool ReadSmBus(uint32_t device, uint32_t, uint8_t *value)
{
    static int next;
    if (device != SMC)
        return false;
    *value = (DEMO == 12 || DEMO == 13 ? "P01" : "P11")[next++ % 3];
    return true;
}
bool Save(const Record &) { return true; }
bool PlantJump(bool) { return true; }
bool SetPull(uint32_t, uint32_t) { return true; }
void ResetToTsop() { std::this_thread::sleep_for(std::chrono::hours(1)); }
bool ResetFast() { std::this_thread::sleep_for(std::chrono::hours(1)); return true; }
bool SetEarlyPull() { return true; }
void Log(const char *, ...) {}
bool HasModxo() { return DEMO != 10; }
uint8_t McpxRevision() { return DEMO == 12 || DEMO == 13 ? 0xB2 : 0xD4; }
bool HasFocus() { return true; }
#endif

uint32_t Crc32(uint32_t crc, const uint8_t *data, uint32_t length) // start with 0, go on with the last result
{
    crc = ~crc;
    while (length--) {
        crc ^= *data++;
        for (int i = 0; i < 8; i++)
            crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320 : 0);
    }
    return ~crc;
}

// What decides how the console is treated is the MCPX itself: it has the boot ROM. The SMC's version, three letters, tells the board, for the TV.
struct Board {
    const char *name;
    uint32_t mcpx; // 0x10, 0x11: which boot ROM; 0x16: a 1.6
};

Board FindBoard()
{
    // Revision B2 on a 1.0, D4 on 1.4s; up to B3 it is a 1.0 (OXOS).
    const uint32_t mcpx = McpxRevision() <= 0xB3 ? 0x10 : 0x11;
    const Board unknown = {mcpx == 0x10 ? "1.0" : "1.1 to 1.4", mcpx};
    char v[4] = {};
    HalWriteSMBusValue(SMC, 0x01, FALSE, 0); // starts from the first letter
    for (int i = 0; i < 3; i++)
        if (!ReadSmBus(SMC, 0x01, reinterpret_cast<uint8_t *>(&v[i])))
            break;
    auto is = [&](const char *version) { // whichever letter came first
        for (int i = 0; i < 3; i++)
            if (v[0] == version[i] && v[1] == version[(i + 1) % 3] && v[2] == version[(i + 2) % 3])
                return true;
        return false;
    };
    if (is("P01"))
        return {"1.0", mcpx};
    if (is("P05"))
        return {"1.1", mcpx};
    if (is("P11"))
        return {HasFocus() ? "1.4" : "1.2 or 1.3", mcpx};
    if (is("P2L"))
        return {"1.6", 0x16};
    return unknown;
}

// Serial number, MAC and so on: tells this console from another one.
uint32_t FindConsole()
{
    uint8_t data[0x30] = {};
    for (uint32_t i = 0; i < sizeof(data); i++)
        ReadSmBus(EEPROM, 0x30 + i, &data[i]);
    return Crc32(0, data, sizeof(data));
}

// --- The screen: 25 lines of 64 characters; the title takes 6 lines

constexpr uint32_t WHITE = 0xFFFFFF, GREY = 0xA0A0A0, GREEN = 0x60E060, YELLOW = 0xFFD040, RED = 0xFF6050;

void Title(uint32_t color, const char *text)
{
    debug::screen::Clear();
    debug::screen::SetTextScale(1);
    debug::screen::SetTextColor(GREY);
    debug::screen::Print("TSOP rescue " QUOTED(RESCUE_VERSION) "\n\n");
    debug::screen::SetTextScale(2);
    debug::screen::SetTextColor(color);
    debug::screen::Print("%s\n", text);
    debug::screen::SetTextScale(1);
    debug::screen::SetTextColor(WHITE);
    debug::screen::Print("\n");
}

using debug::screen::Print;

void Color(uint32_t color) { debug::screen::SetTextColor(color); }

// Print, with the lines broken between words.
__attribute__((format(printf, 1, 2))) void Say(const char *format, ...)
{
    constexpr int WIDTH = 62;
    static char text[800];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    int column = 0;
    char *space = nullptr;
    for (char *c = text; *c; c++) {
        column++;
        if (*c == '\n')
            column = 0, space = nullptr;
        else if (*c == ' ')
            space = c;
        if (column > WIDTH && space) {
            *space = '\n';
            column = static_cast<int>(c - space);
            space = nullptr;
        }
    }
    for (char *line = text; line && *line;) { // Print cuts at 511 characters
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        Print(end ? "%s\n" : "%s", line);
        line = end ? end + 1 : nullptr;
    }
}

[[noreturn]] void Stay()
{
    for (;;)
        std::this_thread::sleep_for(std::chrono::seconds(60));
}

void Count(int seconds, const char *what)
{
    Color(YELLOW);
    for (; seconds > 0; seconds--) {
        Print("\r%s in %d seconds. ", what, seconds);
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    Print("\r%s now.            \n", what);
    Color(WHITE);
}

[[noreturn]] void Stop(const char *title, const char *text)
{
    Title(RED, title);
    Say("%s", text);
    Color(GREY);
    Say("\n\nNothing was erased or written. You can switch the console off.\n");
    Stay();
}

// --- The rescue

Record Progress;
bool Writes, LongAllowed, Old; // Old: a 1.0
const char *Unfit; // why this stock BIOS would not work on this console
bool CeWire; // the dongle can switch the console's chip off
bool Several; // the dongle holds more than one BIOS, and Area is the one for this console

void NewRecord(uint32_t console)
{
    Progress = {};
    Progress.magic = progress::MAGIC;
    Progress.console = console;
}

// The next power-on begins from the beginning.
void Forget()
{
    Progress.stage = progress::NONE;
    Progress.tries = 0;
    Save(Progress);
}

[[noreturn]] void StartRoute(Route route)
{
    bool longRoute = route == Route::LONG;
    if (Progress.stage == progress::WORKING || Progress.stage == progress::WRITING)
        Progress.tries++;
    Progress.stage = route == Route::FAST ? progress::FAST_STARTED : route == Route::LOOP ? progress::LOOP_STARTED : longRoute ? progress::LONG_STARTED : progress::SHORT_STARTED;
    Progress.flags = longRoute ? progress::LONG_ROUTE : 0;
    // Saved first: if the console never comes back from the reset, the next start knows where it was.
    if (!Save(Progress))
        Stop("The dongle has a fault", "It cannot remember how far the rescue is (its flash was not written).\nTry again; if this comes back, use another dongle.");
    bool fits;
    if (route == Route::FAST) {
        fits = SetPull(5, 0);
        if (fits) {
            Out8(MODXO_SMC, RECOVER_15_S); // switches the console off and on if our loader is not reached by then
            fits = ResetFast();
            Out8(MODXO_MODE, 0);
        }
    } else {
        Pull pull = route == Route::LOOP ? PULL_LOOP : Area.pullLength ? Pull{Area.pullDelay, Area.pullLength} : Old ? PULL_1_0 : PULL_1_1;
        fits = PlantJump(longRoute) && (longRoute ? SetPull(5, 0) : SetPull(pull.delay, pull.length));
        if (fits) {
            Out8(MODXO_SMC, longRoute ? TSOP_ON : route == Route::LOOP ? CATCH : ANSWER_SMC);
            if (longRoute && CeWire)
                Out8(MODXO_SMC, HIDE_TSOP); // from before the reset ends until our loader runs
            Out8(MODXO_SMC, longRoute ? RECOVER_20_MIN : RECOVER_15_S);
            if (longRoute)
                Out8(MODXO_SMC, PULL_D1);
            fits = !longRoute || SetEarlyPull();
            if (fits)
                ResetToTsop();
        }
    }
    Forget();
    if (!fits)
        Stop("The dongle has a fault", "The program and the dongle's firmware do not fit together.\nLoad the dongle's file onto it again.");
    Stop("The console did not reset", "The reset was asked for, but the console kept running.\nSwitch it off and on to try again.");
}

[[noreturn]] void Begin(const Board &board)
{
    Title(WHITE, Writes ? "Repairing this console" : "Checking this console");
    Say("Console: %s\nBIOS:    %.31s%s\n\n", board.name, Area.name, Area.options & OPTION_NOT_KNOWN ? " (not a stock BIOS we know)" : Several ? " (the one for this console)" : "");
    Color(Writes ? YELLOW : GREEN);
    Say(Writes ? "This ERASES the console's own BIOS chip and writes the BIOS above into it. If you do not want that, switch the console off now.\n\n"
               : "This only looks at the console's own BIOS chip. Nothing is erased or written.\n\n");
    Color(WHITE);
    Say("The screen goes black for one to three minutes, then this program comes back and shows the result.\n\n");
    if (Old)
        Say("If it is still black after five minutes, switch the console off and on: it goes on from there.\n\n");
    else
        Say("If that does not work, other ways are tried by themselves.%s\n\n", LongAllowed ? " The last one takes 10 to 15 minutes; you will be told before." : "");
    Say("Do not switch the console off and do not lift the dongle until you are told to.\n\n");
    Count(COUNTDOWN, "Starting");
    StartRoute(Old ? Route::FAST : Route::SHORT);
}

[[noreturn]] void SecondWay(Route route)
{
    Title(YELLOW, "Trying another way");
    Say("The first way did not get at the console's BIOS chip. Nothing was erased or written by trying it.\n\n");
    Say("There is a second one. The screen goes black again for one to three minutes.\n\n");
    Say("Do not switch the console off and do not lift the dongle.\n\n");
    Count(COUNTDOWN, "Starting");
    StartRoute(route);
}

[[noreturn]] void Longer()
{
    Title(YELLOW, "The quick ways did not work");
    Say("That is normal for a chip that is empty or badly damaged. Nothing was %s\n\n", Progress.tries ? "lost by trying it." : "erased or written.");
    Say("Now the long way, which works for %s.\n\n", CeWire ? "empty and damaged chips" : "empty chips");
    Color(YELLOW);
    Say("The screen will be BLACK for 10 to 15 minutes.\n");
    Color(WHITE);
    Say("That is how it has to be. The dongle's light blinks slowly as long as it is working. This program then comes back by itself.\n\n");
    Say("Do not switch the console off and do not lift the dongle.\n\n");
    Count(COUNTDOWN, "Starting");
    StartRoute(Route::LONG);
}

[[noreturn]] void NoWayIn(const Board &board)
{
    Forget();
    Title(RED, "It did not work");
    Say("The dongle could not get at the console's BIOS chip. Nothing was erased or written in this try.\n\nWhat to check:\n");
    Say(" - Does the dongle sit straight on all the pins?\n");
    Say(" - Is D0 connected?\n - Are SDA and SCL (LPC header pins 14 and 13) connected?\n");
    if (Old)
        ;
    else if (!LongAllowed)
        Say(" - The long way is switched off in this dongle. An empty chip needs it.\n");
    else {
        // 1.0 and 1.1 are one board design, 1.2 to 1.4 the other
        Say(" - Does %s get 3.3 V, and is D1 connected? The long way needs both.\n", strcmp(board.name, "1.1") == 0 ? "R7E10" : "R7E3");
        if (!CeWire)
            Say(" - A chip that is damaged but not empty also needs the wire to its CE pin.\n");
    }
    Say("\nThen switch the console off and on to try again.\n");
    Stay();
}

[[noreturn]] void GiveUp()
{
    Forget();
    Title(RED, "Interrupted too often");
    Say("Writing the chip was started %d times and never finished. The chip may be empty now. That can still be repaired.\n\n", progress::TRIES + 1);
    Say("Check that the power cable and the dongle sit well, then switch the console off and on to try again.\n");
    Stay();
}

[[noreturn]] void StartOwnBios()
{
    Progress.stage = progress::HANDED_OVER;
    Save(Progress);
    SetPull(0, 0);
    Out8(MODXO_SMC, WATCH_OWN_BIOS);
    ResetToTsop();
    Stop("The console did not reset", "The BIOS is written and right, but the console kept running.\nSwitch it off, lift the dongle and switch it on.");
}

unsigned long ChipBytes() { return std::max<unsigned long>(Progress.size, 1) * 262144; }

void ChipLine() { Say("BIOS chip:  maker %02X, type %02X\n", Progress.maker, Progress.device); }

[[noreturn]] void ShowResult()
{
    bool wrote = Progress.flags & progress::WRITE, same = Progress.flags & progress::ALREADY_RIGHT;
    if (Progress.result == OK && wrote) {
        Title(GREEN, same ? "The BIOS is already right" : "Repaired");
        ChipLine();
        Say("BIOS:       %.31s\n\n", Area.name);
        Say(same ? "Every byte was as it should be, so nothing was erased or written.\n\n" : "The chip was written, and every byte was read back and is right.\n\n");
        Say("The console now starts from its own BIOS, as the final test. You should see its normal start. Without a working hard disk it stops at the logo or with an error number; that is fine.\n\n");
        Say("When you see that, switch the console off and lift the dongle.\n\n");
        Count(COUNTDOWN, "Starting the console's own BIOS");
        StartOwnBios();
    }
    Forget();
    if (Progress.result == OK) {
        Title(GREEN, same ? "The BIOS is already right" : "The chip can be repaired");
        ChipLine();
        Say("Compared with %.31s: %lu of %lu bytes are different.\n\n", Area.name, static_cast<unsigned long>(Progress.different), ChipBytes());
        Say("The dongle can reach this chip, and knows how to write it.\n");
        if (!same && Unfit) {
            Color(YELLOW);
            Say("\nBut not with this BIOS. %s\n", Unfit);
        }
    } else if (Progress.result == WRONG_CHIP) {
        Title(YELLOW, "Unknown BIOS chip");
        ChipLine();
        Say("Compared with %.31s: %lu of %lu bytes are different.\n", Area.name, static_cast<unsigned long>(Progress.different), ChipBytes());
        Say("\nThis dongle does not know the chip, so it left it alone. Please note the two numbers above, and what is printed on the chip: with them it can be added.\n\n");
        Say("The numbers can also be wrong because the console's write-enable points are not bridged: the chip does not answer then.\n");
    } else if (Progress.result == LOCKED) {
        Title(RED, "The chip is locked");
        ChipLine();
        Say("\nAt least a part of it is protected against writing. This dongle cannot change that.\n");
    } else if (Progress.result == WRONG_CONSOLE) {
        Title(RED, "Wrong BIOS for this console");
        Say("BIOS:       %.31s\n\nThe console would not start with it, so it was not written.\n", Area.name);
    } else if (Progress.result == BAD_IMAGE) {
        Title(RED, "The dongle has a fault");
        Say("The BIOS arrived damaged in the console's memory.\nTry again; if this comes back, load the dongle's file onto it again.\n");
    } else {
        Title(RED, "The chip could not be written");
        ChipLine();
        Say("\n%s %lu of %lu bytes are wrong. The console does not start by itself now.\n\n",
              Progress.result == ERASE_FAILED ? "It does not erase completely." : "It does not take all bytes.", static_cast<unsigned long>(Progress.different), ChipBytes());
        Say("Switch the console off and on to try again. If it fails again, the chip is probably worn out and has to be replaced.\n");
        Stay();
    }
    Color(GREY);
    Say("\nNothing was erased or written. You can switch the console off.\n");
    Stay();
}

[[noreturn]] void HandedOver()
{
    Forget();
    Title(GREEN, "The BIOS chip is repaired");
    Say("The BIOS was written and every byte is right.\n\n");
    Say("If the console came back here by itself, it did not start with that BIOS. Otherwise: switch it off, lift the dongle and switch it on: it should start by itself.\n\n");
    Say("If it does not:\n - Was the BIOS the right one for this console?\n - Something other than the BIOS chip may be broken as well.\n\n");
    Color(GREY);
    Say("To run the rescue again, switch the console off and on with the dongle on it.\n");
    Stay();
}

bool ReadHeader(uint8_t image, Header *header)
{
    Out8(MODXO_SMC, image);
    return ReadPhysical(HEADER, header, sizeof(*header)) && memcmp(header->magic, "RESC", 4) == 0;
}

// Why this stock BIOS would not work on this console. Null: nothing known against it. focus: the console has the 1.4's video chip; asked: a BIOS from 5101 on believes so.
const char *Misfit(const Header &h, bool focus, bool asked)
{
    if (Old || h.options & OPTION_NOT_KNOWN)
        return nullptr;
    if (h.options & OPTION_NO_FOCUS)
        return focus ? "It does not know this console's video chip: there would be no picture. Microsoft 5101, 5530 and 5713 know it." : nullptr;
    return focus != asked ? "It takes this console's video chip for another one and would not start. Microsoft 4817 does." : nullptr;
}

// Area: the best BIOS for this console, which from now on is the one the Modxo shows, also to the flasher: a stock BIOS that fits, else another one for this kind of
// console, else the first (as rescue.py, winners()). False: there is no BIOS at all.
bool FindImage(const Board &board, bool focus, bool asked)
{
    int best = -1, count = 0;
    uint8_t found = 0;
    for (uint8_t image : IMAGES) {
        Header h;
        if (!ReadHeader(image, &h))
            continue;
        count++;
        int fits = h.mcpx != ALL_CONSOLES && h.mcpx != board.mcpx ? 0 : Misfit(h, focus, asked) ? 1 : h.options & OPTION_NOT_KNOWN ? 2 : 3;
        if (fits > best)
            best = fits, found = image;
    }
    Several = count > 1;
    return count && ReadHeader(found, &Area);
}

} // namespace

int main()
{
    (void)graphics::video::SetMode(640, 480, 32, graphics::video::DEFAULT_REFRESH_HZ);
    Title(WHITE, "Just a moment");
    if (!HasModxo())
        Stop("No rescue dongle found", "This program needs the dongle it came with.");
    // A chip that starts with a 0 (an erase that was cut off) sends the console here at once, though D0 was let go. The dongle would then switch it off and on.
    Out8(MODXO_MODE, 0);

    const Board board = FindBoard();
    static uint8_t image[0x1000];
    Old = board.mcpx == 0x10;
    const bool focus = !Old && HasFocus(), asked = In8(FOCUS_PIN) & 0x20;
    Out8(MODXO_SMC, FIND_CE);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CeWire = In8(MODXO_D0) & CE_FOUND;
    Log("APP mcpx %x, console %s, encoder %s, port 80CE bit 5: %d, wire to CE: %s\n", static_cast<unsigned>(board.mcpx), board.name, focus ? "Focus" : "not Focus", asked, CeWire ? "yes" : "no");
    if (!FindImage(board, focus, asked))
        Stop("No BIOS in the dongle", "The dongle has its program, but no BIOS to write.\nLoad a complete file onto it: one that was made with a BIOS.");
    Say("Checking the BIOS in the dongle...\n");
    uint32_t crc = 0;
    for (uint32_t at = 0; at < IMAGE_SIZE; at += sizeof(image)) {
        if (!ReadPhysical(AREA + at, image, sizeof(image)))
            break;
        crc = Crc32(crc, image, sizeof(image));
    }
#ifdef DEMO
    Area.crc = crc;
#endif
    if (crc != Area.crc)
        Stop("The BIOS in the dongle is damaged", "Load the dongle's file onto it again.");

    Writes = Area.confirm == CONFIRM;
    LongAllowed = !Old && !(Area.options & OPTION_NO_LONG); // on a 1.0 it ends in RAM that has faded by then
    if (board.mcpx == 0x16)
        Stop("This is a 1.6 or 1.6b", "It has no BIOS chip that can be written.");
    if (Writes && Area.mcpx != ALL_CONSOLES && board.mcpx != Area.mcpx) {
        static char text[300];
        snprintf(text, sizeof(text), "Console:  %s\nBIOS:     %.31s\n          for consoles %s\n\nThe console would not start with it.\n", board.name, Area.name,
                 Area.mcpx == 0x10 ? "1.0" : "1.1 to 1.4");
        Stop("Wrong BIOS for this console", text);
    }
    Unfit = Misfit(Area, focus, asked);
    if (Writes && Unfit) {
        static char text[400];
        snprintf(text, sizeof(text), "Console:  %s\nBIOS:     %.31s\n\n%s\n", board.name, Area.name, Unfit);
        Stop("Wrong BIOS for this console", text);
    }

    uint32_t console = FindConsole();
#ifndef DEMO
    Progress = Load();
#else
    Progress = Demo;
    Progress.console = console;
    static const uint8_t stages[] = {0, progress::NONE, progress::NONE, progress::SHORT_STARTED, progress::LONG_STARTED, progress::FINISHED, progress::FINISHED,
                                     progress::FINISHED, 0, progress::HANDED_OVER, 0, progress::FINISHED, 0, progress::FAST_STARTED, 0};
    Progress.stage = stages[DEMO];
    if (DEMO == 6)
        Progress.result = WRONG_CHIP, Progress.maker = 0xAD, Progress.device = 0xD5;
    if (DEMO == 7)
        Progress.result = PROGRAM_FAILED, Progress.different = 3;
    if (DEMO == 11)
        Progress.flags = 0, Progress.different = 41;
#endif
    Next next = progress::Decide(Progress, console, LongAllowed, Old);
    if (next == Next::SHORT_ROUTE && !Old && Area.options & OPTION_LOOP)
        next = Next::LOOP_ROUTE;
    if (next == Next::SHORT_ROUTE && LongAllowed && Area.options & OPTION_LONG)
        next = Next::LONG_ROUTE;
    if (Progress.magic != progress::MAGIC || Progress.console != console || Progress.stage == progress::NONE)
        NewRecord(console);
    switch (next) {
    case Next::FAST_ROUTE: Begin(board);
    case Next::SHORT_ROUTE:
        if (Old)
            SecondWay(Route::SHORT);
        Begin(board);
    case Next::LOOP_ROUTE: SecondWay(Route::LOOP);
    case Next::LONG_ROUTE: Longer();
    case Next::SHOW_RESULT: ShowResult();
    case Next::NO_WAY_IN: NoWayIn(board);
    case Next::GIVE_UP: GiveUp();
    case Next::SHOW_HANDED_OVER: HandedOver();
    }
}
