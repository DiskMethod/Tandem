/* Source: the AC currently associated with the local actor. Never a save,
   share code, archive template, equipment inventory or desktop identity. */
enum {
    EQUIP = 0x230,
    INDICES = 0x24c,
    PHYSICAL = 0x4f4,
    EQ_OWNER = 0xdf0,
    EQ_LOCAL = 0xdf8,
    PAINT = 0xf50,
    EMBLEM = 0x1358,
    DECALS = 0x1360,
    TUNING = 0x1368,
    AC_NAME = 0x13d0,
    CALLSIGN = 0x88,
    LOCAL = 0x1418,
    EQUIP_TYPE = 0x3745970,
    EMBLEM_TYPE = 0x373e088,
    DECAL_TYPE = 0x3742f60,
    BOOK_TYPE = 0x37434a8,
    PLACEMENT_TYPE = 0x39414d8,
    LAYER_TYPE = 0x39437e8,
    PIECE_TYPE = 0x3942368,
    GROUP_TYPE = 0x3946610
};

typedef struct {
    uintptr_t emblem, decals, os, book, head, group[GROUPS];
} ArtRefs;

static bool points_to(TandemRead read, uintptr_t p, unsigned off, uintptr_t expected) {
    uintptr_t value;
    return GET(p, off, value) && value == expected;
}

static bool pointer(TandemRead read, uintptr_t p, unsigned off, uintptr_t *out) {
    return GET(p, off, *out) && valid(*out) && !(*out & 7);
}

static bool local_profile(uintptr_t image, TandemRead read, uintptr_t *out) {
    uintptr_t owner, ac, session, first, last;
    uint8_t local, equip;
    uint32_t active, phase;
    if (!read || !pointer(read, image, AC6_SESSION_RVA, &session) || !GET(session, 8, active)
        || active || !GET(session, 0x10, phase) || phase || !GET(session, 0x68, first)
        || !GET(session, 0x70, last) || first != last
        || !pointer(read, image, AC6_PROFILES_RVA, &owner) || !pointer(read, owner, 8, &ac)
        || !points_to(read, ac, 0, image + GUEST_PROFILE)
        || !points_to(read, ac, EQUIP, image + EQUIP_TYPE) || !points_to(read, ac, EQ_OWNER, ac)
        || !GET(ac, LOCAL, local) || local != 1 || !GET(ac, EQ_LOCAL, equip) || equip != 1)
        return false;
    *out = ac;
    return true;
}

static bool profile_owner(const Campaign *campaign, bool menu, uintptr_t *out) {
    if (!campaign || !campaign->state || !campaign->read || campaign->state->gate != GATE_INACTIVE)
        return false;
    if (menu) {
        if (campaign->world || campaign->guest || campaign->state->positioned)
            return false;
    } else if (!campaign->engine || !campaign->world || !campaign->self
               || !campaign->state->positioned || campaign->mission != campaign->self->mission)
        return false;
    TandemRead read = campaign->read;
    uintptr_t ac;
    if (!local_profile(campaign->image, read, &ac))
        return false;
    if (!menu
        && (!points_to(read, campaign->image, AC6_WORLD_RVA, campaign->self->world)
            || !points_to(read, campaign->image, AC6_CHARS_RVA, campaign->self->manager)
            || !points_to(read, campaign->self->manager, 0xa5a0, campaign->self->actor)
            || !points_to(read, campaign->self->actor, 0x4700, ac)))
        return false;
    *out = ac;
    return true;
}

static bool primary(const Campaign *campaign, uintptr_t *out) {
    return profile_owner(campaign, false, out);
}

static bool references(const Campaign *campaign, uintptr_t ac, ArtRefs *r) {
    TandemRead read = campaign->read;
    if (!pointer(read, ac, EMBLEM, &r->emblem) || !pointer(read, ac, DECALS, &r->decals) ||
        /* The OS block is 0x54 bytes with four-byte alignment. */
        !GET(ac, TUNING, r->os) || !valid(r->os) || (r->os & 3)
        || !pointer(read, r->decals, 0x98, &r->book) || !pointer(read, r->book, 0x18, &r->head)
        || !points_to(read, r->emblem, 0, campaign->image + EMBLEM_TYPE)
        || !points_to(read, r->decals, 0, campaign->image + DECAL_TYPE)
        || !points_to(read, r->book, 0, campaign->image + BOOK_TYPE)
        || !points_to(read, r->decals, 0x90, r->emblem))
        return false;
    for (unsigned i = 0; i < GROUPS; ++i) {
        if (!pointer(read, r->decals, 0x10 + 8 * i, &r->group[i]))
            return false;
        for (unsigned j = 0; j < i; ++j)
            if (r->group[i] == r->group[j])
                return false;
    }
    return true;
}

static bool get_parts(TandemRead read, uintptr_t ac, int32_t out[PARTS]) {
    int32_t current[27];
    if (!GET(ac, PHYSICAL, current))
        return false;
    for (unsigned i = 0; i < PARTS; ++i) {
        int32_t id = current[slots[i]];
        /* The multiplayer reader always discards slot 10; a stale
           historical item there must never be installed on a guest. */
        if (slots[i] == 10)
            id = -1;
        out[i] = id;
    }
    return true;
}

static bool get_levels(TandemRead read, uintptr_t os, uint8_t out[LEVELS]) {
    uint32_t values[LEVELS];
    if (!GET(os, 0, values))
        return false;
    for (unsigned i = 0; i < LEVELS; ++i) {
        if (values[i] > os_limits[i])
            return false;
        out[i] = (uint8_t)values[i];
    }
    return true;
}

static void get_names(const Campaign *campaign, uintptr_t ac, Build *build) {
    TandemRead read = campaign->read;
    uintptr_t settings, options, reference, size, capacity, name;
    uint8_t hidden;
    /* Use the local pilot name only. Never substitute a platform alias. */
    if (pointer(read, campaign->image, 0x4e15530, &settings) && pointer(read, settings, 8, &options)
        && GET(options, 0x172, hidden) && !hidden && GET(ac, CALLSIGN, build->pilot))
        clean_name(build->pilot);
    else
        memset(build->pilot, 0, sizeof(build->pilot));
    if (!GET(ac, AC_NAME, reference) || reference || !GET(ac, AC_NAME + 0x20, size)
        || !GET(ac, AC_NAME + 0x28, capacity) || !size || size >= NAME_UNITS || size > capacity
        || capacity > 1024 || capacity < 7)
        return;
    name = ac + AC_NAME + 0x10;
    if (capacity > 7 && !pointer(read, ac, AC_NAME + 0x10, &name))
        return;
    if (field(read, name, 0, build->ac, (size + 1) * 2) && !build->ac[size])
        clean_name(build->ac);
    else
        memset(build->ac, 0, sizeof(build->ac));
}

static bool get_paint(TandemRead read, uintptr_t ac, Palette out[PANELS]) {
    if (!field(read, ac, PAINT, out, PANELS * sizeof(*out)))
        return false;
    for (unsigned i = 0; i < PANELS; ++i) {
        Palette *p = &out[i];
        /* In particular +6/+7 are uninitialized in many game designs. */
        memset(p->pad1, 0, sizeof(p->pad1));
        p->pad2 = 0;
        memset(p->pad3, 0, sizeof(p->pad3));
        memset(p->pad4, 0, sizeof(p->pad4));
        if (!p->pattern && p->scale > 2)
            p->scale = 1;
        if (!paint_valid(p))
            return false;
    }
    return true;
}

static bool vector(TandemRead read, uintptr_t obj, unsigned offset, uintptr_t *begin,
                   unsigned *size) {
    uintptr_t end;
    if (!pointer(read, obj, offset, begin) || !pointer(read, obj, offset + 8, &end) || end <= *begin
        || end - *begin > ROOTS * 8)
        return false;
    *size = (unsigned)((end - *begin) / 8);
    return true;
}

/* Only the root has a layer wrapper. Children are concrete pieces. */
static bool get_node(const Campaign *campaign, uintptr_t source, Build *build, unsigned depth,
                     unsigned limit) {
    TandemRead read = campaign->read;
    uintptr_t type;
    if (depth > DEPTH || build->nodes >= limit || !GET(source, 0, type))
        return false;
    Layer *layer = &build->layer[build->nodes++];
    layer->children = 0;
    if (!GET(source, 0x10, layer->value))
        return false;
    layer->value.reserved = 0;
    if (type == campaign->image + PIECE_TYPE)
        return layer_valid(layer);
    if (type != campaign->image + GROUP_TYPE || (layer->value.piece & 0x3fff) != 0x3f00)
        return false;
    uintptr_t children;
    unsigned count;
    if (!vector(read, source, 0x30, &children, &count) || count > limit - build->nodes)
        return false;
    layer->children = (uint16_t)count;
    if (!layer_valid(layer))
        return false;
    for (unsigned i = 0; i < count; ++i) {
        uintptr_t item;
        if (!pointer(read, children, 8 * i, &item)
            || !get_node(campaign, item, build, depth + 1, limit))
            return false;
    }
    return true;
}

static bool get_picture(const Campaign *campaign, uintptr_t image, uint32_t id, Build *build) {
    TandemRead read = campaign->read;
    uintptr_t roots;
    unsigned count, start = build->nodes, limit = start + IMAGE_NODES;
    if (limit > NODES)
        limit = NODES;
    if (build->pictures >= IMAGES || !vector(read, image, 0x70, &roots, &count))
        return false;
    for (unsigned i = 0; i < count; ++i) {
        uintptr_t layer, item;
        if (!pointer(read, roots, 8 * i, &layer)
            || !points_to(read, layer, 0, campaign->image + LAYER_TYPE)
            || !pointer(read, layer, 0x10, &item) || !get_node(campaign, item, build, 0, limit)) {
            build->nodes = (uint16_t)start;
            return false;
        }
    }
    build->picture[build->pictures++] =
        (Picture){(uint16_t)id, (uint16_t)start, (uint16_t)count, (uint16_t)(build->nodes - start)};
    return true;
}

static bool get_image(const Campaign *campaign, const ArtRefs *r, uint32_t id, Build *build) {
    TandemRead read = campaign->read;
    if (image_present(build, id))
        return true;
    if (id < USER_IMAGE || id >= PILOT_IMAGE)
        return false;
    if (build->pictures >= 99u + (build->emblem == PILOT_IMAGE))
        return false;
    uintptr_t node;
    if (!pointer(read, r->head, 8, &node))
        return false;
    /* Only follow a search for a referenced key. Do not export the
       pilot's image library, even if this table holds unused entries. */
    for (unsigned depth = 0; depth < 16 && node != r->head; ++depth) {
        uint8_t sentinel;
        uint32_t key;
        if (!GET(node, 0x19, sentinel) || sentinel || !GET(node, 0x20, key))
            return false;
        if (key == id) {
            uintptr_t image;
            return pointer(read, node, 0x28, &image) && get_picture(campaign, image, id, build);
        }
        if (!pointer(read, node, key < id ? 0x10 : 0, &node))
            return false;
    }
    return false;
}

static bool get_art(const Campaign *campaign, const ArtRefs *r, Build *build, unsigned *omitted) {
    TandemRead read = campaign->read;
    if (!GET(r->emblem, 0x10, build->emblem) || !GET(r->decals, 0x38, build->flag)
        || !GET(r->decals, 0x4c, build->mark))
        return false;
    if (!preset(build->emblem)) {
        uintptr_t image;
        if (build->emblem != PILOT_IMAGE || !pointer(read, r->emblem, 0x18, &image)
            || !get_picture(campaign, image, build->emblem, build)) {
            ++*omitted;
            build->emblem = 0;
        }
    }
    for (unsigned i = 0; i < MARKS; ++i) {
        if (build->flag[i] > 1 || !get_image(campaign, r, build->mark[i], build)) {
            ++*omitted;
            build->flag[i] = 0;
            build->mark[i] = 0;
        }
    }
    for (unsigned k = 0; k < GROUPS; ++k) {
        uint64_t count;
        if (!GET(r->group[k], 0x150, count) || count > PLACEMENTS + 1)
            return false;
        for (unsigned i = 0; i < count; ++i) {
            uintptr_t item;
            Placement p;
            if (!pointer(read, r->group[k], 8 * i, &item)
                || !points_to(read, item, 0, campaign->image + PLACEMENT_TYPE)
                || !GET(item, 0x10, p))
                return false;
            if (i >= PLACEMENTS) {
                ++*omitted;
                continue;
            }
            /* Version-one profiles require both fields. */
            if (p.transform[4] != 0 || p.transform[5] != 0 || p.transform[6] != 0)
                p.enabled = 1;
            if (!(p.mask & 0x30))
                p.mask = 0x30;
            uint16_t before = build->pictures, nodes = build->nodes;
            if (!get_image(campaign, r, p.image, build) || !placement_valid(build, &p)) {
                build->pictures = before;
                build->nodes = nodes;
                ++*omitted;
                continue;
            }
            build->placement[k][build->count[k]++] = p;
        }
    }
    return art_valid(build);
}

enum {
    CAP_SOURCE = 1,
    CAP_REFS,
    CAP_PARTS,
    CAP_UNKNOWN,
    CAP_OS,
    CAP_COLOR,
    CAP_ART,
    CAP_CHANGED,
    CAP_WIRE
};

static unsigned capture_profile(const Campaign *campaign, Build *build, unsigned *omitted,
                                bool menu) {
    uintptr_t ac, again;
    ArtRefs refs, check;
    int32_t parts[PARTS];
    uint8_t os[LEVELS];
    if (!profile_owner(campaign, menu, &ac))
        return CAP_SOURCE;
    if (!references(campaign, ac, &refs))
        return CAP_REFS;
    memset(build, 0, sizeof(*build));
    if (!get_parts(campaign->read, ac, build->part))
        return CAP_PARTS;
    if (menu ? !ordinary(build->part) : !selection(campaign->mission, build->part))
        return CAP_UNKNOWN;
    if (!get_levels(campaign->read, refs.os, build->os))
        return CAP_OS;
    if (!get_paint(campaign->read, ac, build->paint))
        return CAP_COLOR;
    get_names(campaign, ac, build);
    if (!get_art(campaign, &refs, build, omitted))
        return CAP_ART;
    if (!profile_owner(campaign, menu, &again) || ac != again || !references(campaign, ac, &check)
        || memcmp(&refs, &check, sizeof(refs)) || !get_parts(campaign->read, ac, parts)
        || memcmp(parts, build->part, sizeof(parts)) || !get_levels(campaign->read, refs.os, os)
        || memcmp(os, build->os, sizeof(os)))
        return CAP_CHANGED;
    return 0;
}

static unsigned capture(const Campaign *campaign, Build *build, unsigned *omitted) {
    return capture_profile(campaign, build, omitted, false);
}
