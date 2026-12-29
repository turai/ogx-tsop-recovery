// Plays whole rescues through progress::Decide on the PC: every one has to end, whatever fails.
#include "progress.h"
#include <cstdio>
#include <cstdlib>
using namespace progress;
#define REQUIRE(x) do { if (!(x)) { printf("progress: FAILED line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

struct Console { bool shortWorks, longWorks, longAllowed; int cuts; bool old = false, fastWorks = false, loopWorks = false; }; // cuts: so many times the power goes while writing
struct End { Next last; int starts, erases; };

static End Play(Console c, Record r = {}) {
    End e{};
    for (;; e.starts++) {
        REQUIRE(e.starts < 20);
        e.last = Decide(r, 7, c.longAllowed, c.old);
        if (e.last != Next::FAST_ROUTE && e.last != Next::SHORT_ROUTE && e.last != Next::LOOP_ROUTE && e.last != Next::LONG_ROUTE)
            return e;
        bool isLong = e.last == Next::LONG_ROUTE, isFast = e.last == Next::FAST_ROUTE, isLoop = e.last == Next::LOOP_ROUTE;
        REQUIRE(c.old ? !isLong && !isLoop : !isFast && (c.longAllowed || !isLong));
        if (r.magic != MAGIC || r.console != 7 || r.stage == NONE) r = Record{}, r.magic = MAGIC, r.console = 7;
        if (r.stage == WORKING || r.stage == WRITING) r.tries++;
        r.stage = isFast ? FAST_STARTED : isLoop ? LOOP_STARTED : isLong ? LONG_STARTED : SHORT_STARTED;
        if (!(isFast ? c.fastWorks : isLoop ? c.loopWorks : isLong ? c.longWorks : c.shortWorks))
            continue;
        e.erases++;
        r.stage = c.cuts-- > 0 ? WRITING : FINISHED;
    }
}

int main() {
    End e = Play({true, true, true, 0});
    REQUIRE(e.last == Next::SHOW_RESULT && e.erases == 1 && e.starts == 1);
    e = Play({false, true, true, 0});
    REQUIRE(e.last == Next::SHOW_RESULT && e.starts == 3);
    e = Play({false, true, true, 0, false, false, true});
    REQUIRE(e.last == Next::SHOW_RESULT && e.starts == 2);
    e = Play({false, false, true, 0});
    REQUIRE(e.last == Next::NO_WAY_IN && e.erases == 0 && e.starts == 3);
    e = Play({false, true, false, 0});
    REQUIRE(e.last == Next::NO_WAY_IN && e.erases == 0 && e.starts == 2);
    e = Play({true, true, true, 2});
    REQUIRE(e.last == Next::SHOW_RESULT && e.erases == 3);
    e = Play({false, true, true, 99});
    REQUIRE(e.last == Next::GIVE_UP && e.erases == TRIES + 1);
    e = Play({true, true, true, 0}, {MAGIC, FINISHED, 0, 0, 0, 0, 0, 0, 0, 7});
    REQUIRE(e.last == Next::SHOW_RESULT && e.erases == 0); // a result is shown, not repeated
    e = Play({true, true, true, 0}, {MAGIC, HANDED_OVER, 0, 0, 0, 0, 0, 0, 0, 7});
    REQUIRE(e.last == Next::SHOW_HANDED_OVER && e.erases == 0); // also when it resets again and again
    REQUIRE(Decide({MAGIC, FINISHED, 0, 0, 0, 0, 0, 0, 0, 8}, 7, true, false) == Next::SHORT_ROUTE); // another console's
    REQUIRE(Decide({MAGIC, FINISHED, 0, 0, 0, 0, 0, 0, 0, 8}, 7, true, true) == Next::FAST_ROUTE);
    Record blank; __builtin_memset(&blank, 0xFF, sizeof(blank));
    REQUIRE(Play({true, true, true, 0}, blank).last == Next::SHOW_RESULT);
    // 1.0
    e = Play({false, false, false, 0, true, true});
    REQUIRE(e.last == Next::SHOW_RESULT && e.erases == 1 && e.starts == 1);
    e = Play({true, false, false, 0, true, false});
    REQUIRE(e.last == Next::SHOW_RESULT && e.erases == 1 && e.starts == 2);
    e = Play({false, true, false, 0, true, false});
    REQUIRE(e.last == Next::NO_WAY_IN && e.erases == 0 && e.starts == 2);
    e = Play({false, false, false, 2, true, true});
    REQUIRE(e.last == Next::SHOW_RESULT && e.erases == 3);
    e = Play({false, false, false, 99, true, true});
    REQUIRE(e.last == Next::GIVE_UP && e.erases == TRIES + 1);
    printf("progress: all passed\n");
}
