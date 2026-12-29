// How far a rescue has come: 16 bytes that the Modxo keeps in its flash (modxo/modxo/lpc/progress.c), so that they survive resets and power cuts. The
// program on the TV (app/) and the flasher (tsop_flasher.cpp) write them through I/O ports; what follows from them is decided here. Test: progress_test.cpp.
#pragma once

namespace progress {
// PORT_INDEX: which byte is next. PORT_DATA: that byte, then the next one. PORT_COMMIT: write 1 to save; reads 1 until it is saved, FF if that failed.
// No memory reads from the Modxo while it saves (up to 0.4 s when it has to erase).
constexpr unsigned short PORT_INDEX = 0xDEB8, PORT_DATA = 0xDEB9, PORT_COMMIT = 0xDEBA;

enum Stage : unsigned char {
    NONE,          // nothing going on: the next start begins from the beginning
    SHORT_STARTED, // the console was reset into the short route
    LONG_STARTED,  // the same, long route
    WORKING,       // the flasher runs, nothing erased yet
    WRITING,       // the flasher may have erased the chip
    FINISHED,      // result is valid
    HANDED_OVER,   // written and right; the console was reset into its own BIOS
    FAST_STARTED,  // as SHORT_STARTED, fast route
    LOOP_STARTED,  // the same, loop route
};
enum Flag : unsigned char { WRITE = 1, LONG_ROUTE = 2, ALREADY_RIGHT = 4 };
constexpr unsigned char MAGIC = 0x52;
constexpr int TRIES = 3; // so often an interrupted rescue goes on by itself

struct Record {
    unsigned char magic, stage, result, flags; // result: tsop::Result
    unsigned char maker, device, tries, size;  // size: the chip's, in 256 KB; 0: not known
    unsigned int different;                    // bytes that are not as in the image
    unsigned int console;                      // which console this is about: a CRC over its EEPROM's factory data
};
static_assert(sizeof(Record) == 16);

enum class Next { FAST_ROUTE, SHORT_ROUTE, LOOP_ROUTE, LONG_ROUTE, SHOW_RESULT, NO_WAY_IN, GIVE_UP, SHOW_HANDED_OVER };

// old: a console 1.0. Fast route, which works there whatever is in the chip, then the short one. Later consoles: short, loop, long.
inline Next Decide(const Record &r, unsigned int console, bool longAllowed, bool old) {
    const Next first = old ? Next::FAST_ROUTE : Next::SHORT_ROUTE;
    if (r.magic != MAGIC || r.console != console)
        return first;
    switch (r.stage) {
    case FAST_STARTED: return Next::SHORT_ROUTE;
    case SHORT_STARTED: return old ? Next::NO_WAY_IN : Next::LOOP_ROUTE;
    case LOOP_STARTED: return longAllowed ? Next::LONG_ROUTE : Next::NO_WAY_IN;
    case LONG_STARTED: return Next::NO_WAY_IN;
    case WORKING:
    case WRITING: return r.tries < TRIES ? first : Next::GIVE_UP;
    case FINISHED: return Next::SHOW_RESULT;
    case HANDED_OVER: return Next::SHOW_HANDED_OVER;
    default: return first;
    }
}
} // namespace progress
