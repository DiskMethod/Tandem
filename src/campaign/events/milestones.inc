#ifndef TANDEM_STORY_MILESTONE_TICK_H
#define TANDEM_STORY_MILESTONE_TICK_H

/* No packet completes a wait. A temporary lease can only delay an
   originally positive local result, and only after both have observed
   the same wait in the same native queue generation. */
static void milestone_tick(const Campaign *campaign, const Area *area) {
    const MilestoneSpan *s = milestone_span(area);
    if (!s)
        return;
    StoryFrame *local = &story.me, *peer = &story.peer;
    MilestoneWork *in = &story.input.milestones;
    uint64_t now = callback_now(), token = story.input.token;
    bool eligible = campaign->engine && campaign->world && campaign->synced && campaign->guest
                    && !local->film && !peer->film && local->focus && peer->focus && !local->pause
                    && !peer->pause && !(local->down && peer->down)
                    && campaign->action != CAMPAIGN_DECLINE && !field_action(local->plan.kind)
                    && !field_action(peer->plan.kind);
    bool ready = eligible && recent(campaign->now, story.rx, 340);
    for (unsigned i = 0; i < s->count; i++) {
        MilestoneNode *node = &bridge.milestones.row[i];
        uint64_t stamp = atomic_load(&node->scope);
        MilestoneStatus *out = &local->milestones.row[i];
        if ((stamp >> 8) != token || !(stamp & 255)) {
            if (out->ordinal) {
                *out = (MilestoneStatus){0};
                story.urgent = true;
            }
            continue;
        }
        const MilestoneRule *r = &milestones[s->first + i];
        const MilestoneStatus other = peer->milestones.row[i];
        unsigned n = stamp & 255;
        uint64_t finished = atomic_load(&node->finished), since = atomic_load(&node->started);
        unsigned end = finished >> 8 == stamp ? (unsigned)(finished & 255) : 0;
        bool same = n == other.ordinal;
        bool negative = atomic_load(&node->negative) == stamp;
        bool polled = negative && recent(now, atomic_load(&node->polled), 410);
        bool retracted = atomic_load(&node->retracted) == stamp;
        bool positive = !retracted && atomic_load(&node->positive) == stamp;
        /* A few lost heartbeats can expire a fresh permission before the
           partner reaches this point. Keep an already paired hold under
           the ordinary link grace, but do not issue a grant on stale data.
           MS_NATIVE is a fallback, not a stronger version of MS_SHARED. */
        bool acknowledged = same && other.phase >= MS_POSITIVE && other.phase <= MS_SHARED;
        bool retaining = eligible && atomic_load(&node->invite) == stamp
                         && recent(campaign->now, story.rx, DUO_HICCUP);
        bool invite = (ready || retaining) && negative && (polled || positive) && same
                      && other.phase >= MS_POLL && other.phase <= MS_SHARED && !end && !retracted;
        unsigned phase = end        ? (end == MS_PEER ? MS_SHARED : MS_NATIVE)
                         : positive ? (acknowledged ? MS_ECHO : MS_POSITIVE)
                         : polled   ? MS_POLL
                                    : MS_OPEN;
        if (out->ordinal != n) {
            in->waiting[i] = 0;
            in->warned[i] = 0;
        }
        if (out->phase != phase || out->ordinal != n) {
            *out = (MilestoneStatus){(uint8_t)n, (uint8_t)phase};
            story.urgent = true;
        }
        atomic_store(&node->until, invite ? now + 320 : 0);
        atomic_store(&node->invite, invite ? stamp : 0);
        atomic_store(&node->grant,
                     ready && invite && positive && other.phase >= MS_ECHO ? stamp : 0);
        if (end && in->reported[i] != stamp) {
            in->reported[i] = stamp;
            uint64_t elapsed = since && now >= since ? now - since : 0;
            trace(campaign, "story.handoff", local->live, r->event,
                  (int64_t)(((elapsed > 65535 ? 65535 : elapsed) << 24) | (end << 16) | (n << 8)
                            | r->slot));
        }
        if (ready && polled && !positive && !end && acknowledged && !retracted) {
            if (!in->waiting[i])
                in->waiting[i] = now;
            if (!in->warned[i] && !recent(now, in->waiting[i], 4600)) {
                in->warned[i] = 1;
                trace(campaign, "story.handoff-gap", local->live, r->event, (n << 8) | r->slot);
            }
        } else
            in->waiting[i] = 0;
    }
}
#endif
