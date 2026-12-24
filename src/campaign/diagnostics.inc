#ifndef TANDEM_STORY_INCIDENT_H
#define TANDEM_STORY_INCIDENT_H

/* Snapshots are local, AFTER the ordinary F9 send/ack. No game pointer
   lookup, queue change, action, native request or timing decision here.
   Opaque owners are tested for presence only and never leave the bridge. */
enum { DETAIL_WAITS = 14, DETAIL_ORDERS = 10, DETAIL_GATES = 8 };

_Static_assert(2 + DETAIL_WAITS + DETAIL_ORDERS + DETAIL_GATES == STORY_MARK_LIMIT,
               "marker budget");

typedef struct {
    uint64_t detail;
    uint32_t key, rank;
} MarkDetail;

static void mark_rank(MarkDetail *list, unsigned limit, unsigned *n, MarkDetail item) {
    unsigned pos = *n;
    ++*n;
    if (pos >= limit) {
        if (item.rank <= list[limit - 1].rank)
            return;
        pos = limit - 1;
    }
    while (pos && list[pos - 1].rank < item.rank) {
        list[pos] = list[pos - 1];
        --pos;
    }
    list[pos] = item;
}

static unsigned mark_age(uint64_t now, uint64_t since) {
    if (!since || since > now)
        return 65535;
    return now - since > 65534 ? 65534 : (unsigned)(now - since);
}

static unsigned mark_waits(const Campaign *campaign, uint32_t marker, uint64_t token, uint64_t now,
                           const Area *area) {
    const MomentSpan *span = moment_span(area);
    MarkDetail kept[DETAIL_WAITS];
    unsigned n = 0;
    for (unsigned i = 0; i < span->count; i++) {
        const MomentNode *node = bridge.moments.sites + i;
        uint64_t id = atomic_load(&node->occurrence);
        if (id >> 8 != token || !(id & 15) || !atomic_load(&node->owner)
            || !atomic_load(&node->event))
            continue;
        uint64_t polled = atomic_load(&node->observed), start = atomic_load(&node->started);
        unsigned age = mark_age(now, polled);
        if (age > 450)
            continue;
        const MomentRule *rule = moments + span->first + i;
        uint64_t since = atomic_load(&node->run_since);
        if (!since || since > polled)
            continue;
        uint64_t span10 = (polled - since) / 10;
        if (span10 > 16383)
            span10 = 16383;
        unsigned ordinal = (unsigned)(id & 15);
        bool ours = atomic_load(&node->signal) == id;
        bool theirs = moment_edge(&story.peer.moments, i) == ordinal;
        bool echo = theirs && moment_echo(&story.peer.moments, i);
        uint64_t grant = now < atomic_load(&node->until) ? atomic_load(&node->grant) : 0;
        if (atomic_load(&node->occurrence) != id || atomic_load(&node->observed) != polled
            || atomic_load(&node->run_since) != since
            || (atomic_load(&node->consumed) & ~UINT64_C(0xf0)) == id)
            continue;
        unsigned flags =
            ours + 2u * theirs + 4u * echo + 8u * (grant == id)
            + 16u * (grant == (id | MOMENT_REPAIR))
            + 32u * (moment_timed(rule) && atomic_load(&bridge.moments.clock) != token);
        unsigned delay = mark_age(now, start);
        if (ours && delay == 65535)
            continue;
        uint64_t detail = ordinal | (rule->kind << 4) | (flags << 8) | ((uint64_t)age << 14)
                          | ((uint64_t)delay << 23) | (span10 << 39);
        /* 0xffff = no positive timestamp; 0xfffe is censored. Most
           pending predicates are ordinary, NOT evidence of a stall. */
        unsigned priority = ours != theirs                                                 ? 5
                            : (ours || theirs)                                             ? 4
                            : (rule->lead || rule->kind == MOMENT_RESIDENT)                ? 3
                            : (rule->kind >= MOMENT_HEALTH && rule->kind <= MOMENT_SHIELD) ? 2
                                                                                           : 1;
        mark_rank(kept, DETAIL_WAITS, &n,
                  (MarkDetail){detail, ((uint32_t)rule->event << 16) | (rule->slot << 8) | i,
                               priority * 65536 + 65535 - age});
    }
    for (unsigned j = 0; j < n && j < DETAIL_WAITS; j++)
        trace(campaign, "mark.wait", marker, kept[j].key, (int64_t)kept[j].detail);
    return n;
}

/* An appended ESD start need not reach f312. Negative, positive and
   retracted are different observations. Never submit an event here. */
static unsigned mark_gates(const Campaign *campaign, uint32_t marker, uint64_t token, uint64_t now,
                           const Area *area) {
    const MilestoneSpan *span = milestone_span(area);
    if (!span)
        return 0;
    MarkDetail kept[DETAIL_GATES];
    unsigned n = 0;
    for (unsigned i = 0; i < span->count; i++) {
        const MilestoneNode *s = bridge.milestones.row + i;
        uint64_t id = atomic_load(&s->scope);
        if (id >> 8 != token || !(id & 255) || !atomic_load(&s->owner))
            continue;
        unsigned queued = mark_age(now, atomic_load(&s->queued_at));
        unsigned no =
            atomic_load(&s->negative) == id ? mark_age(now, atomic_load(&s->polled)) : 65535;
        unsigned yes =
            atomic_load(&s->positive) == id ? mark_age(now, atomic_load(&s->started)) : 65535;
        bool withdrawn = atomic_load(&s->retracted) == id;
        bool invited = atomic_load(&s->invite) == id && now < atomic_load(&s->until);
        bool grant = invited && atomic_load(&s->grant) == id;
        if (queued == 65535 || (no != 65535 && no > queued) || (yes != 65535 && yes > queued)
            || (withdrawn && (no == 65535 || yes == 65535)) || (invited && no == 65535)
            || (grant && yes == 65535) || (atomic_load(&s->finished) >> 8) == id
            || atomic_load(&s->scope) != id)
            continue;
        unsigned priority = withdrawn ? 5 : yes != 65535 ? 4 : no <= 410 ? 3 : no != 65535 ? 2 : 1;
        unsigned flags = withdrawn + 2u * invited + 4u * grant;
        uint64_t detail =
            queued | ((uint64_t)no << 16) | ((uint64_t)yes << 32) | ((uint64_t)flags << 48);
        const MilestoneRule *r = milestones + span->first + i;
        mark_rank(kept, DETAIL_GATES, &n,
                  (MarkDetail){detail,
                               ((uint32_t)r->event << 16) | (r->slot << 8) | (unsigned)(id & 255),
                               priority * 65536 + queued});
    }
    for (unsigned j = 0; j < n && j < DETAIL_GATES; j++)
        trace(campaign, "mark.gate", marker, kept[j].key, (int64_t)kept[j].detail);
    return n;
}

static unsigned mark_orders(const Campaign *campaign, uint32_t marker, uint64_t token, uint64_t now,
                            const Area *area) {
    const WaveSpan *span = wave_span(area);
    const WaveReader *reader = &bridge.waves;
    if (!span || atomic_load(&reader->writers))
        return 0;
    MarkDetail kept[DETAIL_ORDERS];
    unsigned n = 0;
    for (unsigned i = 0; i < span->length; i++) {
        const WaveArm *arm = wave_arms + span->base + i;
        const WaveRule *r = wave_rules + arm->rule;
        const _Atomic(uint64_t) *last = &reader->newest[arm->target][wave_field(r->verb)];
        uint64_t serial = wave_stamp(token, i);
        if (atomic_load(last) != serial)
            continue;
        const WaveCheck *row = story.input.waves.row + i;
        unsigned age = mark_age(now, atomic_load(&reader->at[arm->rule - span->first]));
        bool steering = r->verb == WO_PATROL || r->verb == WO_POINT;
        if (age > (steering ? 60000 : 10000))
            continue;
        unsigned flags = row->why + 16u * !!row->attempt + 32u * row->matched + 64u * row->met
                         + 128u * row->closed;
        if (atomic_load(&reader->writers) || atomic_load(last) != serial)
            continue;
        uint64_t detail = flags | ((uint64_t)arm->placement << 8) | ((uint64_t)r->verb << 32)
                          | ((uint64_t)(age / 100) << 43);
        unsigned priority = (!row->matched && !row->closed) ? 4 : steering ? 3 : !row->met ? 2 : 1;
        mark_rank(kept, DETAIL_ORDERS, &n,
                  (MarkDetail){detail, ((uint32_t)r->event << 16) | (r->slot << 8) | r->pc,
                               priority * 65536 + 65535 - age});
    }
    for (unsigned j = 0; j < n && j < DETAIL_ORDERS; j++)
        trace(campaign, "mark.order", marker, kept[j].key, (int64_t)kept[j].detail);
    return n;
}

void story_mark(const Campaign *campaign, uint32_t marker) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    const Inputs *inputs = &story.input;
    const OutcomeWork *work = &story.outcome;
    if (!campaign || !campaign->report || !(marker & 0x7fffffff) || !campaign->room
        || campaign->room != local->room || !campaign->epoch || local->epoch != campaign->epoch
        || !local->live || local->live != campaign->mission || work->epoch != campaign->epoch
        || !work->token || local->outcome.id != local->live || !local->outcome.stamp)
        return;
    uint64_t token = inputs->token, now = callback_now();
    const Area *area = story_map(local->live);
    bool shared = area && token && inputs->mission == local->live
                  && inputs->local == campaign->epoch && inputs->peer == campaign->peer_epoch
                  && peer->epoch == campaign->peer_epoch && peer->live == local->live
                  && peer->outcome.stamp == local->outcome.stamp
                  && atomic_load(&bridge.active) == token && now < atomic_load(&bridge.expires);
    bool fresh = shared && recent(campaign->now, story.rx, 450);
    uint64_t path = atomic_load(&bridge.result_path);
    uint32_t mask = (path >> 8) == work->token ? (unsigned)(path & 255) : work->path;
    unsigned flags = shared + 2u * fresh + 4u * local->down + 8u * (fresh && peer->down)
                     + 16u * !!local->pause + 32u * !!local->film + 64u * !!story.split_held
                     + 128u * !!campaign->synced;
    uint64_t checks = atomic_load(&bridge.loss_reads);
    unsigned losses = checks >> 8 == work->token ? (unsigned)(checks & 15) : work->losses;
    trace(campaign, "mark.story", marker, local->live,
          ((int64_t)losses << 48) | ((int64_t)local->outcome.stamp << 16) | (mask << 8) | flags);
    unsigned waits = 0, orders = 0, gates = 0;
    if (shared) {
        waits = mark_waits(campaign, marker, token, now, area);
        orders = mark_orders(campaign, marker, token, now, area);
        gates = mark_gates(campaign, marker, token, now, area);
    }
    trace(campaign, "mark.coverage", marker, waits,
          (orders & 255u) | (gates << 8) | ((orders >> 8) << 16));
}
#endif
