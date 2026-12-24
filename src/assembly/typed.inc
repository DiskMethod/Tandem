/* This translation unit is private to assembly.c. The pinned target and
   offline test hosts are little endian, with IEEE-754 binary32. Never
   deserialize a profile, inventory index, address or game object. */
#define LENGTH(a) (sizeof(a) / sizeof((a)[0]))

enum {
    PARTS = 16,
    MOUNTS = 4,
    LEVELS = 20,
    PANELS = 14,
    GROUPS = 5,
    PLACEMENTS = 40,
    MARKS = 17,
    NAME_UNITS = 19,
    IMAGES = 100,
    ROOTS = 128,
    DEPTH = 32,
    IMAGE_NODES = 512,
    NODES = 16384,
    PILOT_IMAGE = 30000,
    USER_IMAGE = 20000
};

typedef struct {
    int32_t id;
    uint8_t group;
} Frame;

typedef struct {
    int32_t legs, booster;
} Tank;

typedef struct {
    int32_t mission, part[PARTS];
} Forced;

typedef struct {
    int32_t id, variation;
    uint8_t mounts;
} Weapon;

typedef struct {
    int32_t id, variation;
} Behavior;

typedef struct {
    int32_t id, label;
} Alias;

typedef struct {
    uint16_t first, last;
} Range;

#include "content/profile.h"
#if TD_GAMEPLAY == 1
#include "content/overhauls/armoury/assembly.inc"
#elif TD_GAMEPLAY == 2
#include "content/overhauls/inferno/assembly.inc"
#else
#include "content/tables/assembly/registry.inc"
#endif

/* Regulation-specific facts are joined at compile time. Slots and the
   step that checks live ownership remain part of the native adapter. */
typedef struct {
    int32_t part;
    uint8_t os;
    uint16_t capacity;
    int32_t on, off;
} TDCore;

typedef struct {
    uint8_t slot;
    int32_t part;
    uint16_t capacity;
} TDWall;

#if TD_GAMEPLAY == 1
#include "content/overhauls/armoury/equipment.inc"
#else
#include "content/equipment.inc"
#endif
_Static_assert(LENGTH(expansions) == LENGTH(td_cores) && TD_BAY_OS < LEVELS,
               "profile tech coverage");

static const TDCore *core_for(int32_t part) {
    for (unsigned i = 0; i < LENGTH(td_cores); i++)
        if (td_cores[i].part == part)
            return td_cores + i;
    return NULL;
}

static bool part_in(const int32_t *keys, unsigned n, int32_t part) {
    for (unsigned i = 0; i < n; i++)
        if (keys[i] == part)
            return true;
    return false;
}

_Static_assert(LENGTH(weapons) == TD_COUNT_WEAPONS && LENGTH(behaviors) == TD_COUNT_BEHAVIORS
                   && LENGTH(frame) == TD_COUNT_FRAME && LENGTH(aliases) == TD_COUNT_ALIASES,
               "profile part coverage");

typedef struct {
    uint8_t selector, pad1[3];
    uint16_t weather, pad2;
    uint32_t rgba[6];
    uint16_t material[6];
    uint8_t pattern, scale, pad3[2];
    uint32_t pattern_rgba[4];
    uint8_t mask, pad4[3];
} Palette;

typedef struct {
    uint32_t image;
    float transform[12];
    uint8_t channel[8], opacity, mirror, mask, enabled;
} Placement;

typedef struct {
    uint16_t piece;
    int16_t x, y, width, height;
    uint16_t angle;
    uint8_t red, green, blue, opacity;
    uint16_t mask, reserved;
} Piece;

typedef struct {
    Piece value;
    uint16_t children;
} Layer;

typedef struct {
    uint16_t id, first, roots, count;
} Picture;

typedef struct {
    int32_t part[PARTS];
    uint8_t os[LEVELS];
    uint16_t pilot[NAME_UNITS], ac[NAME_UNITS];
    Palette paint[PANELS];
    uint32_t emblem, mark[MARKS];
    uint8_t flag[MARKS], count[GROUPS];
    Placement placement[GROUPS][PLACEMENTS];
    uint16_t pictures, nodes;
    Picture picture[IMAGES];
    Layer layer[NODES];
} Build;

_Static_assert(sizeof(Palette) == 68 && offsetof(Palette, rgba) == 8
                   && offsetof(Palette, material) == 32 && offsetof(Palette, pattern_rgba) == 48
                   && offsetof(Palette, mask) == 64,
               "palette layout");
_Static_assert(sizeof(Placement) == 64 && offsetof(Placement, opacity) == 60 && sizeof(Piece) == 20
                   && offsetof(Piece, mask) == 16 && sizeof(Layer) == 22,
               "art layout");
_Static_assert(sizeof(slots) == PARTS && sizeof(os_limits) == LEVELS, "registry shape");

static bool contains(const Range *list, size_t n, unsigned id) {
    for (size_t i = 0; i < n; ++i) {
        if (id < list[i].first)
            return false;
        if (id <= list[i].last)
            return true;
    }
    return false;
}

static const Weapon *weapon(int32_t id) {
    size_t lo = 0, hi = LENGTH(weapons);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (weapons[mid].id < id)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < LENGTH(weapons) && weapons[lo].id == id ? weapons + lo : NULL;
}

/* Runtime aliases choose behavior rows and label lookup only. They do
   not make mission-specific physical IDs legal in ordinary designs. */
static int32_t part_reference(int32_t id) {
    for (unsigned i = 0; i < LENGTH(aliases); ++i)
        if (aliases[i].id == id)
            return aliases[i].label;
    return id;
}

static bool matches(int32_t id, int32_t behavior) {
    const Weapon *item = weapon(id);
    if (!item)
        return false;
    size_t lo = 0, hi = LENGTH(behaviors);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (behaviors[mid].id < behavior)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < LENGTH(behaviors) && behaviors[lo].id == behavior && item->variation > 0
           && behaviors[lo].variation == item->variation;
}

/* The same integer can be a generator, a booster and a firearm. The
   equipment category is part of the key, not a range inferred from digits. */
static bool frame_part(int32_t id, unsigned group) {
    size_t lo = 0, hi = LENGTH(frame);
    while (lo < hi) {
        size_t m = lo + (hi - lo) / 2;
        if (frame[m].id < id || (frame[m].id == id && frame[m].group < group))
            lo = m + 1;
        else
            hi = m;
    }
    return lo < LENGTH(frame) && frame[lo].id == id && frame[lo].group == group;
}

static bool ordinary(const int32_t part[PARTS]) {
    int32_t built_in = -1;
    for (size_t k = 0; k < LENGTH(tanks); ++k)
        if (tanks[k].legs == part[3])
            built_in = tanks[k].booster;
    for (int i = 0; i < 7; ++i) {
        if (i == 4 && built_in != -1) {
            if (part[4] != -1 && part[4] != built_in)
                return false;
            continue;
        }
        if (!frame_part(part[i], (unsigned)i))
            return false;
    }
    if (part[7] != -1 || part[14] != -1)
        return false;
    for (unsigned i = 0; i < MOUNTS; ++i) {
        if (part[8 + i] == -1)
            continue;
        const Weapon *w = weapon(part[8 + i]);
        /* Weapon Bay: left- and right-arm parts may also be on the
           corresponding shoulder. A shoulder-only part cannot be an arm. */
        if (!w || !(w->mounts & (1u << i)))
            return false;
    }
    for (int i = 12; i < 14; ++i) {
        int32_t p = part[i];
        if (p != -1 && !part_in(td_inside, LENGTH(td_inside), p))
            return false;
    }
    return part[15] == -1 || core_for(part[15]) != NULL;
}

static bool selection(int32_t mission, const int32_t part[PARTS]) {
    if (mission <= 0)
        return false;
    /* Read what the pilot actually deployed. Do not substitute a default
       for an empty mount. Special non-shop IDs require the entire matching
       stock fixed design for this mission, not just an in-range number. */
    if (ordinary(part))
        return true;
#if TD_GAMEPLAY == 1
    /* A story-only mirrored pair is assigned inline, without a design
       entry. Limit that exception to its two exact weapons and frame. */
    if (mission == 4200 && part[0] == 50900000 && part[1] == 51900000 && part[2] == 52900000
        && part[3] == 53900000 && part[8] == 60415500 && part[9] == 60415000 && part[10] == -1
        && part[11] == -1) {
        int32_t chassis[PARTS];
        memcpy(chassis, part, sizeof chassis);
        chassis[8] = chassis[9] = -1;
        return ordinary(chassis);
    }
#endif
    for (size_t i = 0; i < LENGTH(forced); ++i)
        if (forced[i].mission == mission && !memcmp(part, forced[i].part, sizeof(forced[i].part)))
            return true;
    return false;
}

static bool paint_valid(const Palette *p) {
    /* Editor rows plus exact additional IDs in authored stock designs.
       Do not extrapolate a whole range from two non-menu examples. */
    if ((p->selector != 255 && p->selector >= PANELS) || p->scale > 2 || p->mask > 63
        || !contains(weathering, LENGTH(weathering), p->weather)
        || !contains(patterns, LENGTH(patterns), p->pattern))
        return false;
    for (int i = 0; i < 6; ++i)
        if (!contains(materials, LENGTH(materials), p->material[i]))
            return false;
    return true;
}

static bool layer_valid(const Layer *layer) {
    const Piece *p = &layer->value;
    uint16_t id = p->piece & 0x3fff, mask = p->mask & 0x3fff;
    if (p->reserved || p->angle > 360 || p->opacity > 100 || p->x == INT16_MIN || p->y == INT16_MIN
        || p->width == INT16_MIN || p->height == INT16_MIN
        || (mask && !contains(pieces, LENGTH(pieces), mask)))
        return false;
    if (id == 0x3f00)
        return layer->children > 0 && layer->children <= ROOTS;
    return !layer->children && contains(pieces, LENGTH(pieces), id);
}

static bool valid_tree(const Layer *layers, unsigned n, unsigned roots) {
    if (!roots || roots > ROOTS || n < roots || n > IMAGE_NODES)
        return false;
    /* Count pending siblings, not just a total. Never pass an incomplete
       group, excessive depth or trailing data to the native image reader. */
    unsigned pending[DEPTH + 1] = {roots}, depth = 0;
    for (unsigned i = 0; i < n; ++i) {
        while (depth && !pending[depth])
            --depth;
        if (!pending[depth] || !layer_valid(&layers[i]))
            return false;
        --pending[depth];
        if (layers[i].children) {
            if (depth == DEPTH)
                return false;
            pending[++depth] = layers[i].children;
        }
    }
    for (unsigned i = 0; i <= depth; ++i)
        if (pending[i])
            return false;
    return true;
}

static bool preset(uint32_t id) {
    return !id || contains(presets, LENGTH(presets), id);
}

static const Picture *find_picture(const Build *build, uint32_t id) {
    if (id < USER_IMAGE || id > PILOT_IMAGE)
        return NULL;
    for (unsigned i = 0; i < build->pictures; ++i)
        if (build->picture[i].id == id)
            return &build->picture[i];
    return NULL;
}

static bool image_present(const Build *build, uint32_t id) {
    if (preset(id))
        return true;
    return id == PILOT_IMAGE ? build->emblem != 0 : find_picture(build, id) != NULL;
}

static bool referenced(const Build *build, uint32_t id) {
    if (id == PILOT_IMAGE)
        return build->emblem == id;
    for (unsigned k = 0; k < MARKS; ++k)
        if (build->mark[k] == id)
            return true;
    for (unsigned i = 0; i < GROUPS; ++i)
        for (unsigned k = 0; k < build->count[i]; ++k)
            if (build->placement[i][k].image == id)
                return true;
    return false;
}

static bool placement_valid(const Build *build, const Placement *p) {
    if (!image_present(build, p->image) || p->mirror > 1 || p->enabled > 1)
        return false;
    for (unsigned i = 0; i < LENGTH(p->transform); ++i) {
        float t = p->transform[i];
        if (!(t >= -64.f && t <= 64.f))
            return false; /* also NaN and infinity */
    }
    return p->transform[0] > 0 && p->transform[1] > 0;
}

static bool art_valid(const Build *build) {
    if (build->pictures > IMAGES || build->nodes > NODES)
        return false;
    for (unsigned k = 0; k < GROUPS; ++k)
        if (build->count[k] > PLACEMENTS)
            return false;
    unsigned total = 0, custom = 0;
    for (unsigned i = 0; i < build->pictures; ++i) {
        const Picture *p = &build->picture[i];
        if (p->first != total || p->count > build->nodes - total || !referenced(build, p->id)
            || find_picture(build, p->id) != p
            || !valid_tree(&build->layer[total], p->count, p->roots))
            return false;
        total += p->count;
        if (p->id != PILOT_IMAGE)
            ++custom;
    }
    if (total != build->nodes || custom > 99
        || (!preset(build->emblem)
            && !(build->emblem == PILOT_IMAGE && find_picture(build, build->emblem))))
        return false;
    for (unsigned i = 0; i < MARKS; ++i)
        if (build->flag[i] > 1 || !image_present(build, build->mark[i]))
            return false;
    for (unsigned k = 0; k < GROUPS; ++k)
        for (unsigned i = 0; i < build->count[k]; ++i)
            if (!placement_valid(build, &build->placement[k][i]))
                return false;
    return true;
}

/* Names are local profile text, not account/creator IDs. Filter terminal
   controls, markup and bidi overrides, preserve well-formed surrogate pairs. */
static bool display_unit(uint16_t ch) {
    return ch >= 32 && !(ch >= 127 && ch <= 159) && !(ch >= 0x2028 && ch <= 0x202e)
           && !(ch >= 0x2066 && ch <= 0x2069) && ch != 0xfffe && ch != 0xffff && ch != '<'
           && ch != '>' && ch != '%';
}

static bool high_unit(uint16_t ch) {
    return ch >= 0xd800 && ch <= 0xdbff;
}

static bool low_unit(uint16_t ch) {
    return ch >= 0xdc00 && ch <= 0xdfff;
}

static void clean_name(uint16_t *name) {
    size_t i = 0;
    for (; i < NAME_UNITS - 1 && name[i]; ++i) {
        uint16_t ch = name[i];
        if (high_unit(ch) && i + 1 < NAME_UNITS - 1 && low_unit(name[i + 1]))
            ++i;
        else if (high_unit(ch) || low_unit(ch) || !display_unit(ch))
            name[i] = '?';
    }
    memset(name + i, 0, (NAME_UNITS - i) * sizeof(*name));
}

static bool name_valid(const uint16_t *name) {
    uint16_t check[NAME_UNITS];
    memcpy(check, name, sizeof(check));
    clean_name(check);
    return !memcmp(check, name, sizeof(check));
}

static bool utf8_units(const uint16_t *name, size_t limit, char *dest, size_t size) {
    if (!dest || !size)
        return false;
    dest[0] = 0;
    if (!name || !*name)
        return false;
    size_t at = 0;
    for (unsigned i = 0; i < limit && name[i]; ++i) {
        uint32_t ch = name[i];
        if (high_unit((uint16_t)ch) && i + 1 < limit && low_unit(name[i + 1]))
            ch = 0x10000 + ((ch - 0xd800) << 10) + (name[++i] - 0xdc00);
        else if (high_unit((uint16_t)ch) || low_unit((uint16_t)ch) || !display_unit((uint16_t)ch))
            ch = '?';
        unsigned n = ch < 0x80 ? 1u : ch < 0x800 ? 2u : ch < 0x10000 ? 3u : 4u;
        if (n >= size - at)
            break;
        if (n == 1)
            dest[at++] = (char)ch;
        else {
            dest[at++] = (char)((n == 2 ? 0xc0 : n == 3 ? 0xe0 : 0xf0) | (ch >> (6 * (n - 1))));
            while (--n)
                dest[at++] = (char)(0x80 | ((ch >> (6 * (n - 1))) & 63));
        }
    }
    dest[at] = 0;
    return at != 0;
}

static bool utf8(const uint16_t *name, char *dest, size_t size) {
    return utf8_units(name && name_valid(name) ? name : NULL, NAME_UNITS, dest, size);
}

static bool build_valid(const Build *build, int32_t mission) {
    if (!selection(mission, build->part) || !name_valid(build->pilot) || !name_valid(build->ac))
        return false;
    for (unsigned i = 0; i < LEVELS; ++i)
        if (build->os[i] > os_limits[i])
            return false;
    for (unsigned i = 0; i < PANELS; ++i)
        if (!paint_valid(&build->paint[i]))
            return false;
    return art_valid(build);
}
