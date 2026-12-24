#ifndef TANDEM_FIELD_LID_H
#define TANDEM_FIELD_LID_H

/* A chest has two independent outcomes: a local inventory transaction and a lid animation. Match
 * the original motion and update only the asset. Never repeat the pickup. */
static void lid_install(uintptr_t image, TandemRead read) {
    retail.available = NULL;
    retail.animate = NULL;

    static const struct {
        uint32_t rva;
        uint64_t prefix;
    } site[] = {{0xa4a413, 0xf3ce280f60738b44ULL}, {0xaacb29, 0xff8341fff9ba92e8ULL},
                {0xaa9ba0, 0x8b45ca8b48c08b49ULL}, {0xaa6550, 0x48d08b4528ec8348ULL},
                {0xaf7512, 0xe820244c8d48d78bULL}, {0xaeb2a0, 0x74c9854808498b48ULL},
                {0xbd1460, 0x5641575653c48b48ULL}, {0xbd1569, 0x84ff7d0940e8d68bULL},
                {0x3a1eb0, 0x8b4820ec83485340ULL}, {0xbd17d6, 0x8b48000005a4b789ULL}};

    for (unsigned j = 0; j < sizeof site / sizeof *site; j++)
        if (!stock_same(read, image, site[j].rva, site[j].prefix))
            return;
    retail.available = (uint8_t (*)(uintptr_t, int32_t))(image + 0x3a1eb0);
    retail.animate = (void (*)(const uintptr_t *, int32_t))(image + 0xaeb2a0);
}

static void lid_remember(const Container *spec, Found *f, const Entry *p,
                         const GeometryOwner *owner) {
    /* Only the placed-object branch. No creature drops, loose items,
       archive pages, peer-selected motion or scenario animation. */
    if (f->lid.settled || f->echo || f->spent)
        return;
    /* Never carry an earlier clip into a replacement/disabled ticket. */
    f->lid.pending = false;
    if ((p->id & 15) != 3 || (spec->key >> 28) == 4 || p->motion < 0)
        return;
    f->lid.owner = *owner;
    f->lid.motion = p->motion;
    f->lid.pending = true;
}

static bool lid_ready(const Campaign *campaign, const GeometryOwner *a, uintptr_t *bank,
                      int32_t *motion) {
    TandemRead read = campaign->read;
    uint8_t loaded, retiring, kind, busy, view;
    return stock_same(read, a->asset, 0, campaign->image + G_ACTIVE) && GET(a->desc, 0xd, kind)
           && kind != 1 && GET(a->area, 0x3b8, busy) && !busy && GET(a->asset, 0x3d0, loaded)
           && loaded == 4 && GET(a->asset, 0x3d3, view) && (view & 0x10)
           && GET(a->asset, 0x3d4, retiring) && !(retiring & 0x10) && GET(a->asset, 0x658, *bank)
           && valid(*bank) && GET(a->asset, 0x5a4, *motion)
           && stock_same(read, a->asset, 8, a->handle);
}

static bool owned(const Campaign *, uintptr_t);

static void lid_poll(const Campaign *campaign, uintptr_t system, unsigned i, Found *f,
                     const Container *spec) {
    if (!f->lid.pending || f->lid.settled || !f->observed || !retail.available || !retail.animate
        || f->store != system || !campaign->pin || f->profile != campaign->pin->primary)
        return;
    if (!timely(campaign->now, f->observed, 1750)) {
        f->lid.pending = false;
        return;
    }
    if ((!f->echo && !f->committed && !f->earned) || !owned(campaign, system)
        || tandem_flag(campaign->image, campaign->read, spec->flag) != 1
        || retail.resolve(system, f->id))
        return;
    GeometryOwner a, check;
    int32_t current, again, want = f->lid.motion;
    uintptr_t bank, confirmed, pair[2] = {0};
    uint32_t name[3] = {spec->subject, 0, UINT16_MAX};
    if (geometry_find(campaign, spec->cell, spec->subject, spec->model, &a) != G_READY
        || !geometry_same(&a, &f->lid.owner) || a.handle != f->handle
        || !lid_ready(campaign, &a, &bank, &current))
        return;
    if (current == want || !f->echo) {
        f->lid.pending = false;
        f->lid.settled = true;
        campaign->report("field.lid", i, campaign->mission, current == want ? 1 : 0);
        return;
    }
    if (geometry_native.resolve(pair, name) != pair || pair[0] || pair[1] != a.asset
        || !retail.available(bank, want) || !owned(campaign, system)
        || geometry_find(campaign, spec->cell, spec->subject, spec->model, &check) != G_READY
        || !geometry_same(&a, &check) || !lid_ready(campaign, &check, &confirmed, &again)
        || bank != confirmed || again != current)
        return;
    f->lid.pending = false;
    f->lid.settled = true; /* consume before entering the engine */
    retail.animate(pair, want);
    bool selected =
        geometry_find(campaign, spec->cell, spec->subject, spec->model, &check) == G_READY
        && geometry_same(&a, &check) && lid_ready(campaign, &check, &confirmed, &again)
        && confirmed == bank && again == want;
    campaign->report("field.lid", i, campaign->mission, selected ? 2 : 3);
}
#endif
