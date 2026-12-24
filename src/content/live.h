#ifndef TANDEM_GAMEPLAY_LIVE_H
#define TANDEM_GAMEPLAY_LIVE_H
#include "content/profile_choice.h"
#include "game/reader.h"

/* A valid download doesn't prove that the game loaded it. Before opening
   the library, independently check three active tables on the game side.
   All three distributions have distinct signatures here. No peer or save
   participates in this decision. The launcher checks all actual file bytes. */
static inline TDProfileStatus td_live_gameplay(TandemRead read, uintptr_t image) {
    static const struct {
        unsigned type, count, stride;
    } tables[] = {
        {0x19, TD_PILOT_BULLETS, 888}, {0x1c, TD_PILOT_ACTIONS, 208}, {0x24, TD_CHARACTERS, 404}};

    uintptr_t repo;
    if (!GET(image, 0x4e27300, repo) || !valid(repo))
        return TDP_WAIT;
    for (unsigned i = 0; i < sizeof tables / sizeof *tables; ++i) {
        uintptr_t dir = repo + 0x48 * tables[i].type, file, res, data, again;
        uint32_t files, bytes, count;
        uint16_t rows, format;
        uint64_t first, second;
        if (!GET(dir, 0x80, files) || !files || files > 8 || !GET(dir, 0x88, file)
            || !GET(file, 0x80, res) || !GET(res, 0x80, data) || !valid(data)
            || !GET(data - 16, 0, bytes) || !GET(data - 16, 4, count) || !count
            || !GET(data, 10, rows) || !GET(data, 0x2d, format) || !GET(data, 72, first)
            || !GET(data, 96, second) || !GET(res, 0x80, again) || again != data
            || !GET(dir, 0x88, again) || again != file || !GET(image, 0x4e27300, again)
            || again != repo)
            return TDP_WAIT;
        if (count != tables[i].count || rows != count || format != 0x785 || first != 64 + 24 * count
            || second != first + tables[i].stride || bytes < first + rows * tables[i].stride
            || bytes > 8388608)
            return TDP_CHANGED;
    }
    return TDP_COMPILED;
}
#endif
