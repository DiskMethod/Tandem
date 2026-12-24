#ifndef TANDEM_AC6_SURFACES_RETAIL_H
#define TANDEM_AC6_SURFACES_RETAIL_H
#include "ui/ac6/channel.h"
#include "ui/ac6/game.h"
#include <string.h>

/* The title list constructor and XML menu subclass share a row ABI.
   The mission list and briefing classes are NOT these two classes. */
enum {
    MENU_VIEW = 0x3905cf8,
    XML_VIEW = 0x39206a8,
    ITEM_TYPE = 0x38e4a80,
    TOAST_VIEW = 0x39c0af8,
    MENU_MANAGER = 0x4e15530,
    ITEM_SIZE = 0x308,
    LIST_DATA = 0xd90,
    LIST_FOCUS = 0x5c4,
    LIST_COUNT = 0x5c0,
    VIEW_NAME = 0xce0,
    LIST_CTRL = 0x4f0,
    TOAST_MODEL = 0x668,
    MENU_PAINT = 0xd3e330,
    XML_PAINT = 0xd9c670,
    MENU_CONFIRM = 0xd3dde0,
    MENU_CANCEL = 0xd3dd80,
    MENU_POP = 0xd3dee0,
    MENU_DISPOSE = 0xd3c550,
    XML_DISPOSE = 0xd9b670,
    TOAST_STEP = 0x101b8b0,
    ROW_INIT = 0xd3dcb0,
    ROW_END = 0xc82e00,
    ROW_PUSH = 0xc89710,
    LIST_SHOW = 0xd39bb0,
    LIST_HELP = 0xd42040,
    LIST_END = 0xc88ef0,
    TEXT_ASSIGN = 0x247320,
    LIST_RESERVE = 0xc88b00,
    MENU_ALLOW_BACK = 0xd3c5c0
};

typedef struct {
    uintptr_t allocator, begin, end, limit;
} AcVector;

typedef struct {
    _Alignas(8) uint8_t bytes[ITEM_SIZE];
} AcItem;

typedef struct {
    uintptr_t allocator;

    union {
        const uint16_t *data;
        uint16_t small[8];
    } contents;

    uint64_t length, capacity;
} AcWide;

typedef struct {
    const uint16_t *literal;
    AcWide wide;
    uint64_t mode, tag;
} AcText;

_Static_assert(sizeof(AcText) == 64 && sizeof(AcWide) == 40 && sizeof(AcItem) == 0x308
                   && sizeof(AcVector) == 32,
               "AC6 PC 1.9.0.0 only");

typedef struct {
    uintptr_t base;
    TandemRead read;
    AcItem *(*init)(AcItem *);
    void (*finish)(AcItem *);
    void (*push)(AcVector *, const AcItem *);
    void (*release)(AcVector *);
    void (*bind)(uintptr_t, AcVector *, unsigned);
    void (*help)(uintptr_t);
    void (*reserve)(AcVector *, uint64_t);
    AcWide *(*assign)(AcWide *, const AcWide *, uint64_t, uint64_t);
    bool (*writable)(uintptr_t, size_t);
    uint64_t (*clock)(void);
} AcRetail;

static AcRetail game;

static bool matches(uintptr_t at, size_t delta, uintptr_t want) {
    uintptr_t v;
    return field(game.read, at, delta, &v, sizeof v) && v == want;
}

static bool local_game(void) {
    TandemRead read = game.read;
    uintptr_t session, first, last;
    uint32_t active, phase;
    return read && GET(game.base, AC6_SESSION_RVA, session) && GET(session, 8, active) && !active
           && GET(session, 0x10, phase) && !phase && GET(session, 0x68, first)
           && GET(session, 0x70, last) && first == last
           && matches(game.base, AC6_SESSION_RVA, session);
}

static bool same_vec(const AcVector *a, const AcVector *b) {
    return a->begin == b->begin && a->end == b->end && a->limit == b->limit
           && a->allocator == b->allocator;
}

static unsigned rows(const AcVector *v) {
    if (!valid(v->allocator) || !valid(v->begin) || !valid(v->limit) || (v->begin & 7)
        || v->end <= v->begin || v->limit < v->end || (v->end - v->begin) % ITEM_SIZE
        || (v->limit - v->begin) % ITEM_SIZE || v->limit - v->begin > 64 * ITEM_SIZE)
        return 0;
    return (unsigned)((v->end - v->begin) / ITEM_SIZE);
}

static bool vector_at(uintptr_t view, AcVector *v, unsigned *selected) {
    TandemRead read = game.read;
    uint32_t count;
    return GET(view, LIST_DATA, *v) && GET(view, LIST_COUNT, count) && count && count <= 32
           && count == rows(v) && GET(view, LIST_FOCUS, *selected) && *selected < count
           && matches(view, LIST_DATA + 8, v->begin);
}

static bool enabled(uintptr_t view) {
    TandemRead read = game.read;
    uint8_t automatic, closing;
    uint64_t depth;
    float min, elapsed;
    return GET(view, 0x60, depth) && depth <= 1 && matches(view, 0x68, 0) && matches(view, 0x98, 0)
           && GET(view, 0x258, closing) && !closing && GET(view, 0xd80, min)
           && GET(view, 0x1b70, elapsed) && elapsed >= min && GET(view, 0x1870, automatic)
           && !automatic;
}

static bool resource(const uint16_t *name, const char *s) {
    for (unsigned i = 0; i < 20; i++) {
        if (name[i] != (unsigned char)s[i])
            return false;
        if (!name[i])
            return true;
    }
    return false;
}

/* Recognize the list, not the presence of GameFlow, a screenshot or an
   English label. In particular, 01_MainMenu also hosts mission failure. */
static unsigned classify(uintptr_t view, const AcVector *v) {
    TandemRead read = game.read;
    uintptr_t name;
    uint16_t text[20];
    if (!GET(view, VIEW_NAME, name) || !GET(name, 0, text))
        return 0;
    unsigned type = resource(text, "01_070_CommandList") ? AC_TITLE
                    : resource(text, "01_GarageTopMenu") ? AC_GARAGE
                    : resource(text, "01_MainMenu")      ? AC_PAUSE
                                                         : 0;
    if (!type)
        return 0;
    unsigned n = rows(v), seen = 0;
    if (!n || n > 16)
        return 0;
    for (unsigned i = 0; i < n; i++) {
        uintptr_t row = v->begin + i * ITEM_SIZE;
        uint32_t id;
        if (!matches(row, 0, game.base + ITEM_TYPE) || !GET(row, 0x10, id))
            return 0;
        unsigned bit = 0;
        if (type == AC_TITLE) {
            if (id < 600010 || id > 600020)
                return 0;
            bit = id == 600012 ? 1 : id == 600013 ? 2 : id == 600014 ? 4 : 0;
        } else if (type == AC_GARAGE) {
            /* Member 22 reuses both captions in a restricted garage,
               but starts with 100002 and includes the forced 102003. */
            if ((!i && id != 102002) || id == 102003)
                return 0;
            bit = id == 102002 ? 1 : id == 100004 ? 2 : 0;
        } else
            bit = id == 120001 ? 1 : id == 120003 ? 2 : 0;
        if (seen & bit)
            return 0;
        seen |= bit;
    }
    return seen == (type == AC_TITLE ? 7u : 3u) && matches(view, VIEW_NAME, name) ? type : 0;
}

/* The real owner makes a deep copy. No frame, UTF-8 buffer, allocator,
   function or closure from the coordinator is retained by AC6. */
static size_t width(const uint16_t *s, size_t cap) {
    size_t n = 0;
    while (n < cap && s[n])
        n++;
    return n;
}

static void copy_text(AcText *text, const uint16_t *s, size_t len) {
    if (!len)
        return;
    AcWide source = {.allocator = text->wide.allocator,
                     .contents.data = s,
                     .length = len,
                     .capacity = len > 7 ? len : 8};
    text->literal = NULL;
    game.assign(&text->wide, &source, 0, len);
}

static bool append(AcVector *v, const AcCommand *item) {
    size_t a = width(item->label, AC_LABEL), b = width(item->help, AC_HELP);
    if (!a || a == AC_LABEL || b == AC_HELP)
        return false;
    unsigned n = rows(v);
    AcItem src = {0};
    game.init(&src);
    /* Initialize only the two strings and the native selection and expansion flags. The view owns
     * confirmation; the row does not supply a second action. */
    copy_text((AcText *)(void *)(src.bytes + 0x18), item->label, a);
    copy_text((AcText *)(void *)(src.bytes + 0x58), item->help, b);
    if (!item->key)
        src.bytes[0x300] &= ~2u;
    else if (item->expandable)
        src.bytes[0x300] |= 8u;
    game.push(v, &src);
    game.finish(&src);
    return rows(v) == n + 1 && matches(v->end - ITEM_SIZE, 0, game.base + ITEM_TYPE);
}

/* Do not move raw C++ rows: some std::function targets point inside
   the source object. AC6's push performs the same copy as a new list. */
static unsigned insert_position(TandemRead read, const AcVector *src, unsigned screen,
                                bool *spacer) {
    *spacer = false;
    uint32_t key = screen == AC_TITLE ? 600012u : screen == AC_GARAGE ? 100004u : 120001u;
    unsigned n = rows(src);
    for (unsigned i = 0; i < n; i++) {
        uint32_t id;
        if (!GET(src->begin + i * ITEM_SIZE, 0x10, id))
            return UINT32_MAX;
        if (id != key)
            continue;
        if (screen == AC_TITLE)
            return i + 1;
        if (screen == AC_GARAGE && i) {
            uintptr_t row = src->begin + (i - 1) * ITEM_SIZE;
            uint8_t flags;
            if (GET(row, 0x10, id) && !id && GET(row, 0x300, flags) && (flags & 0x10)
                && !(flags & 2) && matches(row, 0x130, 0)) {
                *spacer = true;
                return i - 1;
            }
        }
        return i;
    }
    return UINT32_MAX;
}

static bool bound(uintptr_t view, const AcVector *v) {
    AcVector check;
    return field(game.read, view, LIST_DATA, &check, sizeof check) && same_vec(&check, v);
}

static bool bind_list(uintptr_t view, const AcVector *v, unsigned index) {
    /* Refresh the native selection, visible widgets and help text together. */
    if (index >= rows(v) || !bound(view, v))
        return false;
    game.bind(view + LIST_CTRL, (AcVector *)(view + LIST_DATA), index);
    game.help(view);
    AcVector check;
    unsigned actual;
    return vector_at(view, &check, &actual) && same_vec(v, &check) && actual == index;
}
#endif
