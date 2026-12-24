/* Resolve local map geometry and the current interaction owner. */
/* Consume only an existing local pickup. AC6 chooses the reward and quantity from its own ticket. A
 * peer cannot create a drop or grant an item. */
static bool entry(TandemRead read, uintptr_t p, Entry *e) {
    e->node = p;
    return GET(p, 0x20, e->id) && GET(p, 0x30, e->flag) && GET(p, 0x38, e->handle)
           && GET(p, 0x40, e->cell) &&
           /* The map treasure constructor copies the action param to
              payload +3C. +44 is a visual attachment (usually 90).
              The live list node wraps the payload with a 32-byte header. */
           GET(p, 0x44, e->where) && GET(p, 0x58, e->flags) && GET(p, 0x5c, e->button)
           && GET(p, 0x60, e->motion) && GET(p, 0x68, e->count) && GET(p, 0x6c, e->key);
}

static bool same(const Entry *e, const Container *p) {
    return e->node && e->flag == p->flag && e->key == p->key && e->count == 1
           && (e->flags & 0x2c0) == 0x40 && e->button == p->button && e->cell != UINT32_MAX;
}

enum {
    FP_ROW = 1,
    FP_ACTION = 2,
    FP_ACTIVE = 4,
    FP_TICKET = 8,
    FP_FRAME = 16,
    FP_NEAR = 32,
    FP_OTHER = 64,
    FP_OWNER = 128,
    FP_PRE = 256,
    FP_READ = 512,
    FP_GONE = 1024
};

static bool lookup(const Campaign *campaign, uintptr_t system, const Container *spec, Entry *out,
                   Found *f) {
    TandemRead read = campaign->read;
    /* Ordinary local treasure, object, and break drops only. The
       creature-drop list at +20 is not a substitute for a container. */
    static const unsigned lists[] = {0x40, 0x30, 0x50};
    *out = (Entry){0};
    for (unsigned j = 0; j < 3; j++) {
        uintptr_t p;
        if (!GET(system, lists[j], p))
            return false;
        for (unsigned n = 0; p; n++) {
            Entry e = {0};
            uintptr_t next;
            if (n >= 512 || !valid(p) || (p & 7) || !GET(p, 0, next) || next == p
                || !entry(read, p, &e))
                return false;
            if (e.flag == spec->flag && e.key == spec->key) {
                f->proof |= FP_ROW;
                if (e.button == spec->button)
                    f->proof |= FP_ACTION;
                if ((e.flags & 0x2c0) == 0x40)
                    f->proof |= FP_ACTIVE;
            }
            if (same(&e, spec)) {
                if (out->node || (e.id & 15) != j + 2)
                    return false;
                *out = e;
            }
            p = next;
        }
    }
    return out->node && retail.resolve(system, out->id) == out->node;
}

static bool near_point(const int32_t pos[3], const float pt[4]) {
    double d = 0;
    for (unsigned i = 0; i < 3; i++) {
        double v = pt[i] - pos[i] * .001;
        d += v * v;
    }
    return d <= 130. * 130.;
}

static bool active_pilots(const Campaign *campaign) {
    TandemRead read = campaign->read;
    uint32_t active, phase;
    uintptr_t first, end;
    return campaign->engine && !campaign->down && campaign->self && campaign->guest && campaign->pin
           && stock_same(read, campaign->image, AC6_SESSION_RVA, campaign->pin->session)
           && GET(campaign->pin->session, 8, active) && !active
           && GET(campaign->pin->session, 0x10, phase) && !phase
           && GET(campaign->pin->session, 0x68, first) && GET(campaign->pin->session, 0x70, end)
           && first == end
           && stock_same(read, campaign->image, AC6_CHARS_RVA, campaign->self->manager)
           && stock_same(read, campaign->image, AC6_WORLD_RVA, campaign->self->world)
           && stock_same(read, campaign->self->manager, 0xa5a0, campaign->self->actor)
           && stock_same(read, campaign->self->actor, 8, campaign->pin->local_handle)
           && stock_same(read, campaign->guest->actor, 8, campaign->guest->handle);
}

static bool owned(const Campaign *campaign, uintptr_t system) {
    return stock_same(campaign->read, campaign->image, TC_ITEMS, system) && active_pilots(campaign);
}
