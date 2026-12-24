#ifndef TANDEM_STORY_ACCESS_CLOCK_H
#define TANDEM_STORY_ACCESS_CLOCK_H

/* The remote tap and the local held command are separate. Nothing here
   extends a network request, mints a second tap, or renews permission
   to touch the gauge. Keep only the unspent part of an ALREADY ADMITTED
   local hold while a matching pair has stopped its simulation. */
static bool access_stopped(void) {
    return story.me.pause || story.peer.pause || story.input.reader.local || story_reading()
           || atomic_load(&control.held) == STORY_CAMPAIGN;
}

static void discard_scan(const Campaign *campaign) {
    ScanBreak *p = &story.input.scan_break;
    if (p->grant)
        trace(campaign, "story.scan-clock", story.input.mission, 3, p->left);
    *p = (ScanBreak){0};
    atomic_store(&scan.live, 0);
    atomic_store(&scan.active, 0);
}

static bool scan_clock(const Campaign *campaign, uint64_t token, uint64_t now, bool stop) {
    ScanBreak *p = &story.input.scan_break;
    uint64_t active = atomic_load(&scan.active);
    uint64_t grant = atomic_load(&scan.grant);
    if (p->grant && (grant != p->grant || !active)) {
        /* A new owner or native end/cancel wins, even at the same
           placement. Never copy the old budget to a new grant. */
        trace(campaign, "story.scan-clock", story.input.mission, 3, p->left);
        *p = (ScanBreak){0};
    }
    if (!active)
        return false;
    const StoryFrame *local = &story.me, *r = &story.peer;
    uint64_t guest = atomic_load(&scan.guest);
    if (!token || active != token || campaign->peer_down || r->down
        || (campaign->guest && campaign->guest->handle && campaign->guest->handle != guest)) {
        discard_scan(campaign);
        return false;
    }
    if (!stop && !p->grant)
        return false;
    /* A menu tick can have no guest pointer. Hold its original handle
       only. Access still needs a fresh live binding after the menu. */
    if (!grant || !guest || !campaign->world || !campaign->linked || !campaign->scene
        || campaign->scene != campaign->peer_scene || !local->focus || !r->focus || local->film
        || r->film || field_action(local->plan.kind) || field_action(r->plan.kind)
        || token != atomic_load(&bridge.active) || !recent(campaign->now, story.rx, FRESH)
        || !story_simulation(campaign)) {
        discard_scan(campaign);
        return false;
    }
    if (!p->grant) {
        uint64_t end = atomic_load(&scan.expires);
        if (end <= now || end - now > 1500)
            return false;
        *p = (ScanBreak){.grant = grant,
                         .guest = guest,
                         .scene = campaign->scene,
                         .contact = now,
                         .deadline = end,
                         .left = (unsigned)(end - now)};
        trace(campaign, "story.scan-clock", local->live, 1, p->left);
    }
    if (p->scene != campaign->scene || p->guest != guest || now < p->contact
        || now - p->contact > FRESH || atomic_load(&scan.expires) != p->deadline) {
        discard_scan(campaign);
        return false;
    }
    p->contact = now;
    if (stop)
        return true;
    /* Only move the deadline of a still-open grant. We never set
       scan.active here. A concurrent 251, positive query, retirement
       or replacement therefore cannot be undone by the resume. */
    uint64_t expected = p->deadline;
    if (now > UINT64_MAX - p->left || atomic_load(&scan.active) != token
        || atomic_load(&scan.grant) != grant
        || !atomic_compare_exchange_strong(&scan.expires, &expected, now + p->left)) {
        discard_scan(campaign);
        return false;
    }
    trace(campaign, "story.scan-clock", local->live, 2, p->left);
    *p = (ScanBreak){0};
    return false;
}
#endif
