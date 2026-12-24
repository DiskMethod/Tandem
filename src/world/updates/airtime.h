#ifndef TANDEM_AIRTIME_H
#define TANDEM_AIRTIME_H

/* All services are per update, not catch-up credit. There are still at
   most three motion batches. The extra rows exist only for a measured
   crowd. They vanish on a busy callback, queue pressure or a hitch. */
/* Start the background priority ramp about three slow turns before
   the authority deadline, even when few foreground actors remain. */
enum { W_POST_LIMIT = 3 * W_BURST, WP_RENEW = W_AUTH_MS - 3 * (1000 / 24) };

static bool wp_departed(const WTrack *track, uint64_t now) {
    /* A recent burst of disposable points can make a traveler look
       well served even when the receiver lost the whole burst. At
       demotion use the last reliable edge, not the last attempt, to
       decide whether it needs one more reliable observation. */
    return track->sent && !track->play.level && (track->phase & W_ACTIVE)
           && track->play.serviced > track->anchor && !w_recent(now, track->sampled, 80)
           && !w_recent(now, track->anchor, 350) && w_recent(now, track->play.serviced, 400);
}

static bool wp_anchor(const WTrack *track, uint64_t now) {
    /* A stream just under the former 210 ms threshold could lose
       consecutive living observations, then be unable to verify a
       real AP-zero pair. Keep a reliable living anchor in hand before
       the next visit costs the renewal window. Frequent movement stays
       on the ordinary loss-tolerant lane. */
    if (ws.units <= W_BURST || !track->sent || !(track->phase & W_ACTIVE)
        || w_recent(now, track->sampled, 80))
        return false;
    return wp_departed(track, now) || !w_recent(now, track->anchor, 400)
           || !w_recent(now, track->sampled, 400)
           || (now - track->anchor) + (now - track->sampled) >= 400;
}

static unsigned wp_extra(const WAudience *u) {
    if (!u->room || u->count < 4)
        return 0;
    /* Two rows ahead of the eight-place inspection ceiling leaves
       room for background renewals when a full squad is in motion. */
    unsigned n = u->count > 6 ? u->count - 6 : 0;
    if (u->urgent >= 2)
        n += 2;
    unsigned limit = u->room == 2 ? 4 : 2;
    return n > limit ? limit : n;
}

static unsigned wp_visits(unsigned frame) {
    return frame <= 19 ? 12 : frame <= 26 ? 16 : frame <= 38 ? 20 : 24;
}

static unsigned wp_additional(const WAudience *u) {
    unsigned extra = wp_extra(u);
    if (u->room == 2 && u->count > 8) {
        extra += u->count - 8;
        if (extra > 8)
            extra = 8;
    }
    return extra;
}

static unsigned wp_allowance(const Campaign *campaign, unsigned base) {
    const WAudience *u = &ws.audience;
    unsigned extra = wp_extra(u);
    if (!extra || !u->frame || !w_recent(campaign->now, u->advised, WP_LEASE))
        return extra;
    /* Do not fill the wire with work that the slower viewer will
       have to supersede before it can use it. A guest report can only
       reduce the optional space, never cut the ordinary budget. */
    if (u->limited)
        return 0;
    unsigned capacity = wp_visits(u->frame) + wp_additional(u);
    unsigned limit = capacity * u->step * 95 / (100 * u->frame);
    if (base >= limit)
        return 0;
    return limit - base < extra ? limit - base : extra;
}

static unsigned wp_rank(const WTrack *track, unsigned age) {
    const WAudience *u = &ws.audience;
    unsigned step = u->step, level = track->play.level;
    unsigned reserve = level == 1 ? 360 : level == 2 ? 301 : 273;
    /* The native planner needs two real observations no more than
       95 ms apart. Missing *this* turn may make the next unusable.
       A motion deadline can overtake another mover but never an initial
       drain, zero, admission or an indefinitely waiting actor. */
    if (age + step > 94)
        reserve = 415;
    else if (age + step > 70 && step <= 26)
        reserve = 384;
    else if (age + step / 2 < track->play.gap)
        reserve = 170;
    return reserve + age;
}
#endif
