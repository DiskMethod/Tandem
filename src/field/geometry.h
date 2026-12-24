#ifndef TANDEM_FIELD_GEOMETRY_H
#define TANDEM_FIELD_GEOMETRY_H
#include "field/geometry_reader.h"

/* Geometry receipts never complete a condition or name a target. They
   describe the local observation of a dispatch and of its physical effect,
   by area-local ordinal. An observation-only row never has a "called" bit. */
typedef struct {
    uint64_t to, ticket, echo;
    uint32_t book, seq, ack, seen, called, broken, verified, low, high, pad;
} GeometryReceipt;

_Static_assert(sizeof(GeometryReceipt) == 64, "fixed geometry receipt");

typedef struct {
    uint64_t at;
    uint32_t seq, waiting;
} GeometrySent;

typedef struct {
    GeometryOwner owner;
    uint64_t sampled, order, stable, issued, first_peer, split;
    uint32_t seq, ack;
    uint8_t state, stage, reason;
    bool baseline, retired, pending, terminal, confirmed, gap;
} GeometryPart;

static struct {
    const GeometryArea *area;
    uint64_t epoch, peer, room, ticket, other, permit, sample, sent, received, began;
    uintptr_t session, local_actor, guest_actor;
    uint64_t local_handle, guest_handle;
    uint32_t scene, seq, last;
    unsigned cursor;
    GeometryReceipt remote;
    GeometrySent history[12];
    GeometryPart row[G_PARTS];
    bool active, traced;
} surface;

static struct {
    uintptr_t *(*resolve)(uintptr_t *, const uint32_t *);
    void (*deferred)(const uintptr_t *, uint64_t, uint8_t, uint8_t, uint8_t);
    void (*immediate)(const uintptr_t *, int32_t);
} geometry_native;

static void geometry_install(uintptr_t image) {
    geometry_native.resolve = (uintptr_t *(*)(uintptr_t *, const uint32_t *))(image + 0xaea480);
    geometry_native.deferred =
        (void (*)(const uintptr_t *, uint64_t, uint8_t, uint8_t, uint8_t))(image + 0xaeb0e0);
    geometry_native.immediate = (void (*)(const uintptr_t *, int32_t))(image + 0xaeb040);
}

static bool geometry_scope(const Campaign *campaign) {
    return surface.area && surface.area->mission == campaign->mission
           && surface.room == campaign->room && surface.epoch == campaign->epoch
           && surface.peer == campaign->peer_epoch;
}

static void geometry_quiet(void) {
    atomic_store(&parts.live, 0);
    if (!surface.active)
        return;
    surface.active = false;
    surface.received = 0;
    memset(&surface.remote, 0, sizeof surface.remote);
    memset(surface.history, 0, sizeof surface.history);
    for (unsigned i = 0; i < surface.area->count; i++) {
        GeometryPart *t = surface.row + i;
        if (t->order || atomic_load(&parts.row[i].first) == surface.permit)
            t->retired = true;
        t->sampled = t->stable = t->first_peer = t->split = 0;
    }
}

/* A separate sequence for geometry; the existing action and treasure
   protocol remains a different fixed-length reliable TC_FIELD message.
   Never resolve an object or call any native operation during receipt. */
static bool geometry_receive(const Campaign *campaign, const TcHead *header, const void *data) {
    if (!input.enabled || !surface.active || !geometry_scope(campaign) || !allowed(campaign)
        || campaign->peer_epoch != header->epoch || campaign->mission != header->mission
        || campaign->scene != surface.scene || campaign->scene != header->scene)
        return true;
    GeometryReceipt w;
    memcpy(&w, data, sizeof w);
    if (w.book != GEOMETRY_BOOK || w.to != campaign->epoch || !(w.ticket >> 8) || !w.seq || w.pad
        || (w.ticket & 255) != (surface.ticket & 255) || (w.echo && w.echo != surface.ticket)
        || !!w.echo != !!w.ack || w.ack > surface.seq || (w.seen >> surface.area->count)
        || (w.called >> surface.area->actions) || (w.broken & ~w.seen)
        || (w.verified & ~(w.broken & w.called)) || ((w.low | w.high) & ~w.verified)
        || (w.low & w.high))
        return false;
    if ((surface.other && surface.other != w.ticket) || w.seq <= surface.last
        || w.ack < surface.remote.ack)
        return true;
    surface.other = w.ticket;
    surface.last = w.seq;
    surface.remote = w;
    surface.received = campaign->now;
    return true;
}

static void geometry_publish(const Campaign *campaign) {
    if (surface.seq == UINT32_MAX || timely(campaign->now, surface.sent, 170))
        return;
    GeometryReceipt w = {.to = campaign->peer_epoch,
                         .ticket = surface.ticket,
                         .book = GEOMETRY_BOOK,
                         .seq = surface.seq + 1,
                         .echo = surface.other,
                         .ack = surface.last};
    uint32_t waiting = 0;
    for (unsigned i = 0; i < surface.area->count; i++) {
        GeometryPart *t = surface.row + i;
        uint32_t bit = geometry_bit(i);
        if (!t->retired && timely(campaign->now, t->order, G_PENDING)
            && (atomic_load(&parts.row[i].refused) >> 8) != surface.permit)
            w.called |= bit;
        if (t->state < G_LOADING || !timely(campaign->now, t->sampled, G_LOOKBACK))
            continue;
        w.seen |= bit;
        if (t->confirmed) {
            w.broken |= bit;
            if ((w.called & bit) && t->baseline && !t->issued) {
                w.verified |= bit;
                if (t->stage & 1)
                    w.low |= bit;
                if (t->stage & 2)
                    w.high |= bit;
            }
        } else if ((w.called & bit) && t->state == G_READY && !t->pending && !t->issued)
            waiting |= bit;
    }
    /* Idle probes cost no traffic. During a divergence keep sending
       enough observations for each pilot to see the other's readback. */
    bool recent_peer = timely(campaign->now, surface.received, 1500);
    if (!w.called && !(recent_peer && surface.remote.called)
        && ((!w.broken && !(recent_peer && surface.remote.broken))
            || timely(campaign->now, surface.sent, 970)))
        return;
    surface.sent = campaign->now;
    if (!campaign->send(TC_FIELD, &w, sizeof w, true))
        return;
    surface.seq = w.seq;
    surface.history[w.seq % 12] = (GeometrySent){campaign->now, w.seq, waiting};
}

static bool geometry_peer(const Campaign *campaign, GeometryPart *t, uint32_t bit) {
    const GeometryReceipt *w = &surface.remote;
    const GeometrySent *sent = surface.history + w->ack % 12;
    unsigned stage = (!!(w->low & bit)) + (!!(w->high & bit)) * 2;
    if (!timely(campaign->now, surface.received, 550) || !(w->verified & bit)
        || w->echo != surface.ticket || sent->seq != w->ack || !(sent->waiting & bit)
        || !timely(campaign->now, sent->at, 850) || stage != t->stage) {
        t->first_peer = 0;
        return false;
    }
    if (!t->first_peer) {
        t->first_peer = campaign->now;
        t->seq = w->seq;
        t->ack = w->ack;
        return false;
    }
    return w->seq > t->seq && w->ack > t->ack && !timely(campaign->now, t->first_peer, 120);
}

static bool geometry_same(const GeometryOwner *a, const GeometryOwner *b) {
    return a->asset == b->asset && a->handle == b->handle && a->slot == b->slot
           && a->desc == b->desc && a->manager == b->manager && a->area == b->area
           && a->table == b->table && a->source == b->source && a->generation == b->generation;
}

static bool geometry_seats(const Campaign *campaign) {
    return campaign->pin->session == surface.session && campaign->self->actor == surface.local_actor
           && campaign->pin->local_handle == surface.local_handle
           && campaign->guest->actor == surface.guest_actor
           && campaign->guest->handle == surface.guest_handle;
}

static bool geometry_permission(const Campaign *campaign, unsigned i) {
    const GeometryTrace *t = parts.row + i;
    return campaign->engine && !campaign->duel && !campaign->down && !campaign->peer_down
           && geometry_scope(campaign) && allowed(campaign) && active_pilots(campaign)
           && geometry_seats(campaign) && !atomic_load(&parts.writers)
           && surface.permit == atomic_load(&parts.live)
           && campaign_millis() < atomic_load(&parts.expires)
           && surface.permit == atomic_load(&t->order)
           && (atomic_load(&t->refused) >> 8) != surface.permit;
}

/* Only exact single-asset actions qualify. A queued request is not a completed break. Never copy
 * AP, stage or flags. */
static bool geometry_retry(const Campaign *campaign, unsigned i, const GeometryRule *r,
                           GeometryPart *t) {
    TandemRead read = campaign->read;
    GeometrySample s;
    uint8_t enabled;
    if (!r->event || (r->verb != 1 && !(r->verb == 8 && r->mode == 1)) || t->issued || t->retired
        || t->pending || t->terminal || !geometry_permission(campaign, i)
        || !GET(campaign->image, G_SWITCH, enabled) || !enabled
        || geometry_read(campaign, r, &s) != G_READY || !geometry_same(&t->owner, &s.owner)
        || t->stage != s.stage)
        return false;
    uint32_t key[3] = {r->subject, 0, 0xffff};
    uintptr_t pair[2] = {0};
    if (geometry_native.resolve(pair, key) != pair || pair[0] || pair[1] != s.owner.asset
        || geometry_read(campaign, r, &s) != G_READY || !geometry_same(&t->owner, &s.owner)
        || t->stage != s.stage || !geometry_permission(campaign, i))
        return false;
    t->issued = campaign->now; /* spent BEFORE native entry; only a future read confirms it */
    if (r->verb == 1)
        geometry_native.deferred(pair, UINT64_MAX, 1, 1, 0);
    else
        geometry_native.immediate(pair, 1);
    campaign->report("field.break-retry", r->subject, r->verb, campaign->now - t->order);
    return true;
}

enum GeometryGap {
    G_DUP = 20,
    G_REWIND,
    G_MASK,
    G_OPERAND,
    G_REPLACED,
    G_RESTORED,
    G_CHANGED,
    G_ALREADY
};

static void geometry_stop(const Campaign *campaign, const GeometryRule *r, GeometryPart *t,
                          unsigned why) {
    if (!t->retired)
        campaign->report("field.break-veto", r->subject, why, t->state);
    t->retired = true;
    t->first_peer = 0;
    t->reason = (uint8_t)why;
}

static void geometry_probe(const Campaign *campaign, unsigned i, const GeometryRule *r,
                           GeometryPart *t) {
    const GeometryTrace *q = parts.row + i;
    uint64_t refused = atomic_load(&q->refused), now = campaign->now;
    if ((refused >> 8) == surface.permit)
        geometry_stop(campaign, r, t, G_DUP + (unsigned)(refused & 255) - 1);
    if (!t->retired && !t->order && atomic_load(&q->order) == surface.permit) {
        uint64_t when = atomic_load(&q->stamp);
        if (when > now)
            return;
        t->order = when;
        /* A legitimate order can clear invulnerability earlier in the
           same step. A previously queued operation is not a clean miss. */
        t->pending = t->state == G_QUEUED;
        t->baseline = t->owner.asset && !t->terminal && t->stage <= 2
                      && (t->state == G_READY || t->state == G_LOCKED)
                      && timely(t->order, t->sampled, G_LOOKBACK);
        t->stable = 0;
        campaign->report("field.break-order", r->subject, r->verb, t->state);
        if (t->terminal)
            geometry_stop(campaign, r, t, G_ALREADY);
        else if (t->state == G_ROLE || t->state == G_CONTENT || t->state == G_TORN)
            geometry_stop(campaign, r, t, t->state);
    }
    GeometrySample s = {0};
    unsigned status = geometry_read(campaign, r, &s);
    bool known = s.owner.asset != 0, same = known && geometry_same(&t->owner, &s.owner);
    bool broken = status == G_BROKEN;
    if (t->order && !t->retired) {
        if (t->owner.asset && !same)
            geometry_stop(campaign, r, t, G_REPLACED);
        else if (t->terminal && !broken)
            geometry_stop(campaign, r, t, G_RESTORED);
        else if (s.queue & 0x1e)
            geometry_stop(campaign, r, t, G_BUSY);
        else if (same && s.stage != (unsigned)t->stage + broken)
            geometry_stop(campaign, r, t, G_CHANGED);
        else if (status == G_DISABLED || status == G_LOCKED || status == G_ROLE
                 || status == G_CONTENT || status == G_TORN)
            geometry_stop(campaign, r, t, status);
        if (status == G_QUEUED)
            t->pending = true;
    }
    if (!t->order || !t->owner.asset) {
        if (!same)
            t->stable = 0;
        t->owner = s.owner;
        t->stage = s.stage;
    }
    if (t->state != status || !t->stable || !same || !timely(now, t->sampled, G_LOOKBACK)) {
        t->stable = now;
        t->first_peer = 0;
    }
    t->sampled = now;
    t->state = (uint8_t)status;
    t->terminal = broken;
    bool confirmed = broken && t->stable < now;
    if (confirmed && !t->confirmed)
        campaign->report(t->issued ? "field.break-fixed" : "field.break-seen", r->subject, r->verb,
                         t->order ? now - t->order : 0);
    t->confirmed = confirmed;
    uint32_t bit = geometry_bit(i);
    if (timely(now, surface.received, 1500) && (surface.remote.seen & bit)
        && ((confirmed && !(surface.remote.broken & bit))
            || (status == G_READY && (surface.remote.broken & bit)))) {
        if (!t->split)
            t->split = now;
        if (!t->gap && !timely(now, t->split, 1800)) {
            campaign->report("field.break-split", r->subject, status,
                             !!(surface.remote.called & bit));
            t->gap = true;
        }
    } else
        t->split = 0;
    if (!t->retired && t->order && !timely(now, t->order, G_PENDING)) {
        if (!confirmed)
            campaign->report("field.break-gap", r->subject, status,
                             (t->issued ? 1 : 0) | (t->pending ? 2 : 0)
                                 | (surface.remote.verified & bit ? 4 : 0));
        t->retired = true;
    }
}

static void geometry_tick(const Campaign *campaign) {
    static uint64_t serial;
    if (!campaign->epoch || !campaign->peer_epoch || !campaign->scene || !campaign->self
        || campaign->duel) {
        geometry_quiet();
        return;
    }
    if (!geometry_scope(campaign)) {
        geometry_quiet();
        const GeometryArea *a = geometry_area(campaign->mission);
        if (!a || serial >= UINT64_C(0xffffffffffff))
            return;
        memset(&surface, 0, sizeof surface);
        surface.area = a;
        surface.room = campaign->room;
        surface.epoch = campaign->epoch;
        surface.peer = campaign->peer_epoch;
        surface.ticket = (++serial << 8) | (unsigned)(a - geometry_areas);
        surface.began = campaign->now;
    }
    if (surface.active
        && (surface.scene != campaign->scene || !geometry_seats(campaign)
            || campaign->now >= atomic_load(&parts.expires)))
        geometry_quiet();
    if (!surface.active) {
        /* Keep the network nonce for this attempt. A callback that began
           before a pause or seat change cannot publish into its next lease. */
        if (serial >= UINT64_C(0xffffffffffff))
            return;
        surface.permit = (++serial << 8) | (surface.ticket & 255);
        surface.session = campaign->pin->session;
        surface.local_actor = campaign->self->actor;
        surface.local_handle = campaign->pin->local_handle;
        surface.guest_actor = campaign->guest->actor;
        surface.guest_handle = campaign->guest->handle;
        surface.active = true;
        surface.scene = campaign->scene;
    }
    atomic_store(&parts.expires, campaign->now + G_LEASE);
    atomic_store(&parts.live, surface.permit);
    if (timely(campaign->now, surface.sample, 50) || atomic_load(&parts.writers))
        return;
    surface.sample = campaign->now;
    const GeometryArea *a = surface.area;
    bool issued = false;
    for (unsigned j = 0; j < 3 && j < a->count; j++) {
        unsigned i = surface.cursor;
        surface.cursor = (i + 1) % a->count;
        const GeometryRule *r = geometry_rules + a->first + i;
        GeometryPart *t = surface.row + i;
        geometry_probe(campaign, i, r, t);
        if (!issued && t->order && t->state == G_READY && !t->retired && !t->pending && !t->issued
            && !timely(campaign->now, t->order, 800) && !timely(campaign->now, t->stable, 350)
            && geometry_peer(campaign, t, geometry_bit(i)))
            issued = geometry_retry(campaign, i, r, t);
    }
    if (!surface.traced && !timely(campaign->now, surface.began, 1200)) {
        uint32_t seen = 0, ready = 0;
        for (unsigned i = 0; i < a->count; i++) {
            unsigned status = surface.row[i].state;
            if (status >= G_LOADING)
                seen |= geometry_bit(i);
            if (status == G_READY || status == G_BROKEN)
                ready |= geometry_bit(i);
        }
        campaign->report("field.parts", campaign->mission, seen, ready);
        surface.traced = true;
    }
    geometry_publish(campaign);
}
#endif
