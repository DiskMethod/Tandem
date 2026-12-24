/* Opening a container and owning its contents are separate observations. */
/* The local ticket and flag can change before the bag accepts an item. A flag alone proves neither
 * eligibility nor a successful award. */
static bool item_count(const Campaign *campaign, uint32_t key, unsigned *count) {
    TandemRead read = campaign->read;
    const GuestSeat *seat = campaign->pin;
    unsigned first, second;
    if (!active_pilots(campaign) || !valid(seat->primary) || seat->primary == seat->slot
        || !stock_same(read, campaign->image, AC6_PROFILES_RVA, seat->owner)
        || !stock_same(read, seat->owner, 8, seat->primary)
        || !stock_same(read, campaign->self->actor, 0x4700, seat->primary)
        || !stock_count(read, seat->primary + 0x600, key, &first)
        || !stock_count(read, seat->primary + 0x600, key, &second) || first != second
        || !stock_same(read, seat->owner, 8, seat->primary)
        || !stock_same(read, campaign->image, AC6_PROFILES_RVA, seat->owner))
        return false;
    *count = first;
    return true;
}

static void item_gap(const Campaign *campaign, Found *f, unsigned i, unsigned why) {
    if (!f->reported) {
        campaign->report("field.pickup-gap", i, campaign->mission, why);
        /* One bounded diagnostic for a missed delivery. Local slot
           only; never log the item, inventory contents or address. */
        campaign->report("field.proof", i, campaign->mission, f->proof);
    }
    f->reported = true;
}

/* Sharing the physical action and confirming a durable inventory
   increase are different things. The latter can trail the former by an
   entire mission. No inventory or flag write is done here. */
static void publish_open(const Campaign *campaign, Found *f, unsigned i) {
    if (f->spent || f->echo || f->offer || f->answered || f->accepted)
        return;
    uint64_t first = f->committed ? f->committed : f->awarded;
    if (!first || campaign->now < first)
        return;
    if (f->offers < 7 && timely(campaign->now, first, PICKUP_MS)
        && timely(campaign->now, f->near, 6000) && !timely(campaign->now, f->published, 740)) {
        f->published = campaign->now;
        if (queue(campaign, OPENED, i, 0, (unsigned)(PICKUP_MS - (campaign->now - first))))
            ++f->offers;
    } else if (f->published && !timely(campaign->now, f->published, PICKUP_MS))
        item_gap(campaign, f, i, 1);
}

static void item_receipt(const Campaign *campaign, Found *f, unsigned i, const Container *spec) {
    if (!f->spent && !f->earned) {
        f->earned = true;
        f->awarded = campaign->now;
        ++mission.total;
        campaign->report("field.pickup", i, f->echo, f->samples);
        if (f->echo && (spec->key >> 28) != 4 && !f->committed)
            campaign->notice("Wingmate recovered a hidden part.", 3000);
    }
    /* Repeat only the notice, never the native pickup. The partner
       may have been ineligible during delivery of the first notice. */
    if (f->reply && queue(campaign, RECEIVED, i, 0, 0))
        f->reply = false;
    publish_open(campaign, f, i);
}

/* Match the full active treasure handle. A similar item, an inactive copy or a duplicate ticket is
 * not equivalent. */
static bool item_bound(const Container *spec, const GeometryOwner *owner) {
    uint32_t key[3] = {spec->subject, 0, 0xffff};
    uintptr_t pair[2] = {0};
    return geometry_native.resolve(pair, key) == pair
           && ((pair[0] == owner->asset && !pair[1]) || (!pair[0] && pair[1] == owner->asset));
}

/* A first observation of an already set flag can never create this
   edge. Observe a clean, nearby, single local map ticket, then its
   actual retirement under the same system/profile and a positive flag.
   For archives also require the game to be showing its native log page.
   An echo can acknowledge consumption only, never become a new source. */
static bool retired_box(const Campaign *campaign, uintptr_t system, unsigned i, Found *f,
                        unsigned page) {
    if (f->committed)
        return true;
    if (f->spent || f->earned || !f->observed || !f->node || !f->handle
        || !timely(campaign->now, f->observed, 1600) || f->store != system
        || !owned(campaign, system) || f->profile != campaign->pin->primary || campaign->down
        || campaign->peer_down || (!f->echo && !timely(campaign->now, f->near, 1600))
        || (archive_slot(mission.area, i) && !(page & ARCHIVE_HERE))
        || retail.resolve(system, f->id) != 0)
        return false;
    f->committed = campaign->now;
    f->proof |= FP_GONE;
    campaign->report("field.taken", i, campaign->mission, f->echo);
    return true;
}

static void check_box(const Campaign *campaign, uintptr_t system, unsigned i, unsigned page) {
    const Container *spec = &boxes[mission.area->box + i];
    Found *f = &mission.found[i];
    TandemRead read = campaign->read;
    if (!f->reply && (f->spent || (f->earned && (f->answered || f->echo || f->offer))))
        return;
    if (!f->committed && !f->earned && f->waiting && !timely(campaign->now, f->waiting, 2000))
        item_gap(campaign, f, i, 2);
    if (f->offer && !f->committed && !f->earned && !f->spent && campaign->now >= f->offer)
        item_gap(campaign, f, i, 3);
    int flag = tandem_flag(campaign->image, read, spec->flag);
    if (flag == UNKNOWN)
        return;
    unsigned count;
    if (!f->sampled) {
        if (!item_count(campaign, spec->key, &count))
            return;
        f->sampled = true;
        f->spent = flag == 1 || count != 0;
    }
    if (flag == 1) {
        if (!f->reply && f->spent)
            return;
        if (!item_count(campaign, spec->key, &count))
            return; /* unreadable is not empty */
        if (!count) {
            if (!f->waiting)
                f->waiting = campaign->now;
            if (page & ARCHIVE_HERE)
                f->proof |= FP_READ;
            if (retired_box(campaign, system, i, f, page)) {
                if (f->reply && !f->provisional && queue(campaign, TAKEN, i, 0, 0))
                    f->provisional = true;
                publish_open(campaign, f, i);
            }
            return;
        }
        item_receipt(campaign, f, i, spec);
        return;
    }
    if (f->spent || f->earned || f->echo || f->committed || !valid(system))
        return;
    Entry p;
    if (!lookup(campaign, system, spec, &p, f))
        return;
    f->proof |= FP_TICKET;
    float display[4] = {0};
    uint32_t amount;
    if (!GET(p.node, 0x70, amount) || amount != 1 || !retail.display(display, p.where, &p.cell))
        return;
    bool here = near_point(campaign->state->xyz1000, display),
         partner = near_point(campaign->peer_xyz, display);
    f->proof |= FP_FRAME | (here ? FP_NEAR : 0) | (partner ? FP_OTHER : 0);
    if (!here && !partner && !timely(campaign->now, f->partner, 6000))
        return;
    GeometryOwner asset;
    if (geometry_find(campaign, spec->cell, spec->subject, spec->model, &asset) != G_READY
        || p.handle != asset.handle)
        return;
    if (f->node && (f->node != p.node || f->handle != p.handle || f->id != p.id)) {
        f->near = f->partner = f->observed = 0;
        f->lid.pending = false;
        if (f->offer) {
            f->spent = true;
            item_gap(campaign, f, i, 4);
            return;
        }
    }
    f->node = p.node;
    f->handle = p.handle;
    f->id = p.id;
    f->proof |= FP_OWNER;
    lid_remember(spec, f, &p, &asset);
    if (!f->samples)
        campaign->report("field.present", i, campaign->mission, p.id & 15);
    f->samples++;
    if (here)
        f->near = campaign->now;
    if (partner)
        f->partner = campaign->now;
    /* Bind a pre-pickup observation before the game can retire it.
       Merely hearing a peer or entering a reading UI never creates one. */
    if (here && !f->offer && owned(campaign, system) && item_bound(spec, &asset)) {
        f->store = system;
        f->profile = campaign->pin->primary;
        f->observed = campaign->now;
        f->proof |= FP_PRE;
    }
    if ((page & ARCHIVE_HERE) || campaign->now >= f->offer
        || !timely(campaign->now, f->partner, 6000) || campaign->peer_down || campaign->down
        || !owned(campaign, system) || !item_count(campaign, p.key, &count) || count)
        return;
    int32_t accepted = 0;
    uint32_t key = p.key;
    if (!item_bound(spec, &asset) || retail.capacity(&key, 1, &accepted) != 0 || accepted != 1
        || key != p.key) {
        item_gap(campaign, f, i, 5);
        return;
    }
    Entry current = {0};
    GeometryOwner check;
    if (!entry(read, p.node, &current) || !same(&current, spec) || memcmp(&p, &current, sizeof(p))
        || !GET(p.node, 0x70, amount) || amount != 1
        || geometry_find(campaign, spec->cell, spec->subject, spec->model, &check) != G_READY
        || !geometry_same(&asset, &check) || !item_count(campaign, p.key, &count) || count
        || tandem_flag(campaign->image, read, spec->flag) != 0
        || retail.resolve(system, p.id) != p.node || !owned(campaign, system))
        return;
    f->store = system;
    f->profile = campaign->pin->primary;
    f->observed = campaign->now;
    f->proof |= FP_PRE;
    f->echo = true;
    f->waiting = campaign->now;
    campaign->report("field.touch", i, campaign->mission, p.id & 15);
    retail.collect(system, p.id);
    lid_poll(campaign, system, i, f, spec);
}
