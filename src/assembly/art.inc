/* Rebuild the native object records *locally* from checked numbers. We
   never pass a network buffer to an AC6 parser. No ASMC/EMBC compression,
   account, creator, UGC, upload or image-library service is involved. */
enum { ART_LIMIT = 28 * NODES + 144 * IMAGES + 4 };

static struct {
    uint8_t bytes[ART_LIMIT];
    size_t size;
} art;

static bool append(const void *data, size_t size) {
    if (size > sizeof(art.bytes) - art.size)
        return false;
    memcpy(art.bytes + art.size, data, size);
    art.size += size;
    return true;
}

static bool add_word(uint32_t value) {
    return append(&value, sizeof(value));
}

static bool tag(const char *label, uint32_t size) {
    uint8_t field[32] = {0};
    size_t n = strlen(label);
    if (n >= 16)
        return false;
    memcpy(field, label, n);
    memcpy(field + 16, &size, sizeof(size));
    return append(field, sizeof(field));
}

static bool emit_layer(const Build *build, unsigned *cursor, unsigned end, unsigned depth) {
    if (*cursor >= end || depth > DEPTH)
        return false;
    const Layer *layer = &build->layer[(*cursor)++];
    if (!append(&layer->value, sizeof(layer->value)))
        return false;
    if (layer->children) {
        if (!add_word(layer->children))
            return false;
        for (unsigned i = 0; i < layer->children; ++i)
            if (!emit_layer(build, cursor, end, depth + 1))
                return false;
    }
    return true;
}

static bool emit_picture(const Build *build, const Picture *p) {
    static const uint8_t local_category = 3;
    unsigned cursor = p->first, end = cursor + p->count;
    if (end > build->nodes || !tag("---- begin ----", 0) || !tag("Category", 1)
        || !append(&local_category, 1) || !tag("Image", 0))
        return false;
    size_t base = art.size;
    if (!add_word((uint32_t)p->roots << 16))
        return false;
    for (unsigned i = 0; i < p->roots; ++i)
        if (!add_word(0x10003) || !emit_layer(build, &cursor, end, 0))
            return false;
    uint32_t length = (uint32_t)(art.size - base);
    memcpy(art.bytes + base - 16, &length, sizeof(length));
    return cursor == end && tag("----  end  ----", 0);
}

static bool emit_images(const Build *build) {
    art.size = 0;
    unsigned n = build->pictures - (build->emblem == PILOT_IMAGE);
    if (n > 99 || !add_word(n))
        return false;
    for (unsigned i = 0; i < build->pictures; ++i) {
        const Picture *p = &build->picture[i];
        if (p->id != PILOT_IMAGE && (!add_word(p->id) || !emit_picture(build, p)))
            return false;
    }
    return true;
}

static bool emit_emblem(const Build *build) {
    art.size = 0;
    if (!add_word(build->emblem))
        return false;
    if (build->emblem != PILOT_IMAGE)
        return true;
    const Picture *p = find_picture(build, PILOT_IMAGE);
    return p && emit_picture(build, p);
}

static bool emit_placements(const Build *build) {
    art.size = 0;
    for (unsigned i = 0; i < GROUPS; ++i) {
        if (!add_word(build->count[i]))
            return false;
        for (unsigned j = 0; j < build->count[i]; ++j)
            if (!append(&build->placement[i][j], sizeof(Placement)))
                return false;
    }
    return true;
}

typedef struct {
    uintptr_t source;
    uint32_t version, padding;
    uintptr_t type, length, base, position;
    uint8_t internal[32];
} Reader;

_Static_assert(offsetof(Reader, type) == 0x10 && offsetof(Reader, position) == 0x28, "reader ABI");

static bool restore(Work *w, Restore fn, uintptr_t dst, uint32_t version) {
    _Alignas(16) Reader reader = {0};
    uintptr_t bytes = (uintptr_t)art.bytes;
    if (!retained(w) || !art.size || art.size > ART_LIMIT)
        return false;
    bool ok = w->api.open(&reader, art.bytes, art.size, version) == &reader
              && reader.source == bytes && reader.version == version && reader.length == art.size
              && reader.type == w->c->image + 0x4044820 && reader.base == bytes && !reader.position;
    if (ok)
        ok = fn(dst, &reader) != 0 && reader.position == art.size;
    w->api.close(&reader);
    return ok && retained(w);
}

static bool compare_art(const Build *a, const Build *build) {
    if (a->emblem != build->emblem || a->pictures != build->pictures || a->nodes != build->nodes
        || memcmp(a->mark, build->mark, sizeof(build->mark))
        || memcmp(a->flag, build->flag, sizeof(build->flag))
        || memcmp(a->count, build->count, sizeof(build->count)))
        return false;
    for (unsigned i = 0; i < GROUPS; ++i)
        if (memcmp(a->placement[i], build->placement[i], a->count[i] * sizeof(Placement)))
            return false;
    for (unsigned i = 0; i < a->pictures; ++i) {
        const Picture *p = &a->picture[i], *q = find_picture(build, p->id);
        if (!q || p->roots != q->roots || p->count != q->count
            || memcmp(a->layer + p->first, build->layer + q->first, p->count * sizeof(Layer)))
            return false;
    }
    return true;
}

static bool apply_art(Work *w, const Build *build) {
    const ArtRefs *r = &w->other;
    uintptr_t decals = r->decals;
    if (!retained(w) || !emit_emblem(build) || !restore(w, w->api.emblem, r->emblem, 0)
        || !emit_images(build) || !restore(w, w->api.book, r->book, 0) || !emit_placements(build)
        || !restore(w, w->api.placements, (uintptr_t)&decals, 1) || decals != r->decals)
        return false;
    /* Version 2 Marking: two bounded scalar arrays, not the pointer at
       +90. Keep all reference ownership in the native callbacks above. */
    memcpy((void *)(decals + 0x38), build->flag, sizeof(build->flag));
    memcpy((void *)(decals + 0x4c), build->mark, sizeof(build->mark));
    memcpy((void *)(w->p->slot + PAINT), build->paint, sizeof(build->paint));
    static Build check;
    memset(&check, 0, sizeof(check));
    unsigned omitted = 0;
    bool ok = get_art(w->c, r, &check, &omitted) && !omitted && compare_art(&check, build)
              && get_paint(w->c->read, w->p->slot, check.paint)
              && !memcmp(check.paint, build->paint, sizeof(build->paint));
    memset(&check, 0, sizeof(check));
    return ok;
}
