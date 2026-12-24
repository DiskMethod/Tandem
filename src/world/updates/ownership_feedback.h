#ifndef TANDEM_OWNERSHIP_FEEDBACK_H
#define TANDEM_OWNERSHIP_FEEDBACK_H

/* Drive eligibility is one-way. Scheduling evidence is not. These fast
   reports refer to an actual host roster. The separate directory channel
   covers an absent projection even outside it. Neither ever installs a
   target, alters a health value, or extends any permission. */
enum { OR_PLANS = 12, OR_SILENCE = 260, OR_ASK = 72, OR_NEAR_LIMIT = 90 };

typedef struct {
    uint32_t plan, local, basis, drive, running;
} OrDelivery;

typedef struct {
    WHeader header;
    OrDelivery result;
} OrAnswer;

_Static_assert(OR_LIVE < 32 && sizeof(OrDelivery) == 20 && sizeof(OrAnswer) <= TC_SMALL,
               "a delivery response fits one short datagram");

typedef struct {
    uint32_t serial, revision;
    uint64_t sent;
    OrPlan roster;
} OrOffered;

typedef struct {
    uint64_t basis, drive, issued;
    uint32_t life, revision;
} OrDemand;

static struct {
    OrOffered recent[OR_PLANS];
    OrDemand need[OR_SEATS];
    unsigned put, hot, eligible, driven, answers, priority;
    uint32_t accepted;
    uint64_t source, report, hold, arrival;
} feedback;

static void or_remember(const Campaign *campaign, const OrMessage *p) {
    OrOffered *r = feedback.recent + (feedback.put++ % OR_PLANS);
    *r = (OrOffered){p->h.serial, atomic_load(&w_revision), campaign->now, p->list};
}

/* The directory can still contain the previous body after its local
   death. Distinguish that from a missed drive, and don't claim that
   a body is available just because an old pointer is still cached. */
enum OrGap {
    OR_PRESENT,
    OR_NO_BODY,
    OR_OFF_MAP,
    OR_PREMATURE_ZERO,
    OR_TERMINAL,
    OR_INACTIVE,
    OR_REPLACED,
    OR_UNBOUND
};

static unsigned or_gap(const Campaign *campaign, unsigned i, uint32_t life) {
    const WTrack *track = w_track(i);
    if (track->mismatch_life == life && track->mismatch_zero)
        return OR_PREMATURE_ZERO;
    if (!track->ref.actor)
        return OR_NO_BODY;
    if (track->seen != ws.sweep)
        return OR_OFF_MAP;
    if (track->terminal || track->dead_handled == life || track->set_zero == life)
        return OR_TERMINAL;
    if (track->inert || w_staged_member(campaign->staged, i))
        return OR_INACTIVE;
    if (track->blocked_life >= life || track->bound_to > life)
        return OR_REPLACED;
    if (track->bound_to != life)
        return OR_UNBOUND;
    return OR_PRESENT;
}

/* One response per short interval. Distinguish residency, fresh body,
   fresh input, and an input the local AC6 consumer actually received.
   Do not walk any game structures just to make this report. */
static void or_answer(const Campaign *campaign) {
    if (campaign->host || !campaign->engine || !or_plan_fresh(campaign) || !seats.latest.count
        || w_recent(campaign->now, feedback.report, OR_ASK))
        return;
    OrAnswer packet = {.header = {.count = 1}};
    OrDelivery *a = &packet.result;
    a->plan = seats.serial;
    uint64_t tick = w_clock();
    const OrPlan *plan = &seats.latest;
    for (unsigned j = 0; j < plan->count; j++) {
        unsigned n = plan->seat[j], i = od.map.first + n;
        uint32_t life = plan->life[j], bit = 1u << j;
        if (n >= od.map.count || i >= W_MAX)
            continue;
        const WTrack *track = w_track(i);
        const WRemote *remote = w_remote(i);
        unsigned gap = or_gap(campaign, i, life);
        if (gap != OR_PRESENT && gap != OR_UNBOUND)
            continue;
        a->local |= bit;
        if (track->bound_to == life && remote->latest.lifetime == life
            && remote->latest.key == w_slots[i] && (remote->latest.flags & W_ACTIVE)
            && remote->series >= 2 && w_recent(campaign->now, track->authority, OR_NEAR_LIMIT)
            && w_recent(campaign->now, w_motion_at(remote), OR_NEAR_LIMIT))
            a->basis |= bit;
        const ODInbox *inbox = od.inbox + n;
        if (inbox->sequence && inbox->data.life == life && inbox->data.key == w_slots[i]
            && w_recent(campaign->now, w_sample_at(inbox->seen, inbox->lag), OR_NEAR_LIMIT))
            a->drive |= bit;
        const ODDock *dock = od.slot + n;
        if (track->bound_to == life && track->life == od.life[n] && track->life && od_number(dock)
            && atomic_load(&dock->engaged) && atomic_load(&dock->taken)
            && atomic_load(&dock->actor) == track->ref.actor
            && w_recent(tick, atomic_load(&dock->applied_at), OD_LAG))
            a->running |= bit;
    }
    if (w_send(campaign, TC_DELIVERY, &packet.header, sizeof *a))
        feedback.report = campaign->now;
}

/* A reply is useful for latency, never a transport acknowledgement.
   Late packets cannot be decoded against a different output order.
   Membership is checked again at the service turn. */
static bool or_accept_delivery(const Campaign *campaign, const WHeader *header, const uint8_t *src,
                               size_t size, unsigned lag, uint64_t sample) {
    if (!campaign->host || !sample || header->count != 1 || size != sizeof(OrDelivery))
        return false;
    OrDelivery a;
    memcpy(&a, src, sizeof a);
    if (!a.plan || (a.local >> OR_LIVE) || ((a.basis | a.drive | a.running) & ~a.local))
        return false;
    if (header->serial <= feedback.accepted || sample < feedback.source || lag > OD_LAG)
        return true;
    const OrOffered *found = NULL;
    for (unsigned i = 0; i < OR_PLANS; i++)
        if (feedback.recent[i].serial == a.plan) {
            found = &feedback.recent[i];
            break;
        }
    if (!found || found->revision != atomic_load(&w_revision)
        || !w_recent(campaign->now, found->sent, OR_SILENCE))
        return true;
    const OrPlan *p = &found->roster;
    if (!p->count || a.local >> p->count)
        return false;
    uint64_t at = w_sample_at(campaign->now, lag);
    if (!at || at < found->sent)
        return true;
    feedback.accepted = header->serial;
    feedback.source = sample;
    feedback.arrival = at;
    feedback.eligible = (unsigned)__builtin_popcount(a.local);
    feedback.driven = (unsigned)__builtin_popcount(a.running);
    ++feedback.answers;
    unsigned late = 0;
    for (unsigned j = 0; j < p->count; j++) {
        unsigned n = p->seat[j], bit = 1u << j;
        if (n >= od.map.count)
            continue;
        unsigned i = od.map.first + n;
        if (i >= W_MAX)
            continue;
        const WTrack *track = w_track(i);
        if (track->life != p->life[j] || !track->life || track->terminal || track->inert)
            continue;
        OrDemand *q = feedback.need + n;
        if (q->revision != found->revision || q->life != track->life)
            *q = (OrDemand){.life = track->life, .revision = found->revision};
        q->basis = (a.local & bit) && !(a.basis & bit) ? at : 0;
        q->drive = (a.local & bit) && !(a.drive & bit) ? at : 0;
        if ((q->basis || q->drive) && !w_recent(campaign->now, track->bound, 275))
            ++late;
    }
    /* No independent assessment of a new actor or a slow engine
       frame means no bandwidth penalty. Two crowded snapshots in a
       row can trim expansion, not the ordinary roster or vital edges. */
    if (feedback.eligible > OR_NORMAL && late * 3 >= feedback.eligible) {
        if (++feedback.hot >= 2) {
            feedback.hold = campaign->now;
            feedback.hot = 2;
        }
    } else
        feedback.hot = 0;
    return true;
}

static bool or_requested(const Campaign *campaign, unsigned n, bool pose) {
    if (n >= od.map.count || !campaign->host || !seats.offered.count
        || !w_recent(campaign->now, feedback.arrival, 145))
        return false;
    const OrDemand *d = feedback.need + n;
    const WTrack *track = w_track(od.map.first + n);
    if (!d->life || track->life != d->life || d->revision != atomic_load(&w_revision)
        || !track->sent || track->terminal || track->inert || !(track->phase & W_ACTIVE))
        return false;
    uint64_t at = pose ? d->basis : d->drive;
    return w_recent(campaign->now, at, 145) && (pose ? track->authority : d->issued) < at;
}

static void or_service_hint(const Campaign *campaign, ORSelection *set) {
    /* Break at most one tie outside the guaranteed core. A longer
       service debt always wins. No new candidate, send or budget. */
    if (set->count <= OR_ROWS || !w_recent(campaign->now, feedback.arrival, 145))
        return;
    for (unsigned j = OR_CORE; j < set->count; j++) {
        unsigned n = set->pick[j].seat;
        if (!or_requested(campaign, n, false))
            continue;
        ORChoice value = set->pick[j];
        memmove(set->pick + OR_CORE + 1, set->pick + OR_CORE, (j - OR_CORE) * sizeof value);
        set->pick[OR_CORE] = value;
        feedback.priority++;
        return;
    }
}

/* Mark only successfully queued rows against a demand. The next
   receiver report may ask again if the network lost that packet. */
static bool or_send_rows(const Campaign *campaign, ODMail *batch) {
    unsigned count = 0;
    uint16_t back[OD_CAP];
    for (unsigned j = 0; j < batch->h.count; j++) {
        int i = w_find(batch->rows[j].key);
        if (i < 0 || !ct_live(campaign, (unsigned)i, batch->rows[j].life))
            continue;
        WTrack *track = w_track(i);
        uint16_t delta = ct_back(ws.serial + 1, track->timeline.driver_frame);
        if (!delta) {
            track->rush = true;
            continue;
        }
        back[count] = delta;
        batch->rows[count++] = batch->rows[j];
    }
    batch->h.count = (uint16_t)count;
    if (!count)
        return false;
    memcpy((uint8_t *)batch + sizeof batch->h + sizeof(ODRecord) * count, back,
           sizeof(*back) * count);
    if (!w_send(campaign, OD_DRIVE, &batch->h, OD_WIDTH))
        return false;
    for (unsigned j = 0; j < batch->h.count; j++) {
        int i = w_find(batch->rows[j].key);
        if (i < 0)
            continue;
        int n = or_seat(od.map, (unsigned)i);
        if (n >= 0) {
            seats.posted[n].at = campaign->now;
            seats.posted[n].serial = batch->h.serial;
            seats.posted[n].life = batch->rows[j].life;
            seats.posted[n].revision = atomic_load(&w_revision);
            if (feedback.need[n].life == batch->rows[j].life)
                feedback.need[n].issued = campaign->now;
        }
    }
    return true;
}
#endif
