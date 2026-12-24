#ifndef TANDEM_WORLD_GLIDE_H
#define TANDEM_WORLD_GLIDE_H

/* Local presentation only. Packet receipt/age still governs authority,
   AP, stale motion, reaction and retirements. Keep a short run of poses,
   never an action, a decision, a native object or a predicted destination. */
enum { WG_POINTS = 10, WG_QUICK = 34, WG_DELAY = 50, WG_MAX_DELAY = 86 };

typedef struct {
    uint64_t source, received;
    int32_t point[3];
    int16_t rotation[4];
    uint8_t direction;
    bool quiet_edge; /* no combat, focus or animation transition at this boundary */
} WGPoint;

typedef struct {
    WGPoint point[WG_POINTS];
    uint64_t at, moved_at;
    unsigned count, drift, delay, hold, demand;
    uint64_t eased_at;
    unsigned prior_q8;
} WGlide;

static unsigned wg_delay(const WGlide *g) {
    return g->delay >= WG_QUICK && g->delay <= WG_MAX_DELAY ? g->delay : WG_DELAY;
}

/* Delay is a target, not a tick to add immediately. A new packet may
   ask for another 14 ms of reserve during an 8 ms physics step. Moving
   the whole time axis by that much would make a perfectly straight
   trajectory run backwards. Slew the presentation cursor instead.
   Receipt, gameplay time and authoritative points are not retimed. */
static unsigned wg_delay_q8(const WGlide *g, uint64_t now) {
    unsigned goal = wg_delay(g) * 256;
    if (!g->eased_at || now < g->eased_at || now - g->eased_at >= 512
        || g->prior_q8 < WG_QUICK * 256 || g->prior_q8 > WG_MAX_DELAY * 256)
        return goal;
    unsigned from = g->prior_q8, step = (unsigned)(now - g->eased_at) * 48;
    if (goal > from && goal - from > step)
        return from + step;
    if (from > goal && from - goal > step)
        return from - step;
    return goal;
}

static unsigned wg_effective(const WGlide *g, uint64_t now) {
    return (wg_delay_q8(g, now) + 128) / 256;
}

typedef struct {
    const int32_t *a, *b;
    const int16_t *qa, *qb;
    double phase;
} WBlend;

static unsigned wg_lane(const WFrame *frame) {
    if (frame->flags & W_ACTIVE)
        return 1;
    if (frame->flags == W_DRAINED)
        return 2;
    return frame->flags == (W_DEFEAT | W_SETTLING) ? 3 : 0;
}

/* Map intervals, not absolute times, between the two machines. A
   burst delivered on one local step retains the host's spacing. Keep
   the earliest consistent arrival, allowing slow local clock drift.
   Return true only when a previously usable track had to be reset. */
static bool wg_push(WGlide *g, const WFrame *prior, const WFrame *frame, uint64_t sample,
                    uint64_t at) {
    unsigned before = g->count;
    if (!sample || !at || !wg_lane(frame)) {
        g->count = 0;
        return false;
    }
    /* Death animations may also arrive at 15 or 30 Hz. Rebuild the
       curve at EACH state change, never interpolate from a live point
       to an AP-zero/defeated point or through an archived terminal. */
    if (g->count && wg_lane(prior) != wg_lane(frame))
        g->count = 0;
    if (g->count) {
        const WGPoint *last = g->point + g->count - 1;
        uint64_t dt = sample > last->source ? sample - last->source : 0;
        double jump = 0;
        for (unsigned j = 0; j < 3; j++) {
            double d = (double)frame->point[j] - last->point[j];
            jump += d * d;
        }
        double limit = 8000. + 650. * (double)dt; /* mm; do not bridge a warp */
        if (!dt || dt > 110 || prior->lifetime != frame->lifetime
            || prior->placement != frame->placement || prior->key != frame->key
            || at < last->received || at - last->received > 145 || jump > limit * limit
            || g->at > UINT64_MAX - dt || g->at + dt > at + 50 || g->at + dt + 95 < at)
            g->count = 0;
        else {
            uint64_t expected = g->at + dt;
            if (expected >= at) {
                g->at = at;
                g->drift = 0;
            } else {
                g->at = expected;
                if (++g->drift >= 32) {
                    g->at++;
                    g->drift = 0;
                }
            }
        }
    }
    /* Intermittent streams can arrive just after the previous segment
       ran dry. Measure that shortage in source time, including delivery
       lateness against this actor's own clock. Ease into a small reserve,
       never by more than a fraction of a segment. A fast stream needs no
       extra delay. Authority and damage always use the original receipt. */
    if (g->count) {
        unsigned dt = (unsigned)(sample - g->point[g->count - 1].source);
        g->prior_q8 = wg_delay_q8(g, at);
        g->eased_at = at;
        unsigned span = dt + (unsigned)(at - g->at);
        /* An asynchronous network callback can land between motion
           updates. Include how far the actual consumer asked to travel
           on this segment; packet intervals alone miss that phase. */
        if (g->demand > span)
            span = g->demand;
        unsigned minimum = wg_lane(frame) == 1 ? WG_QUICK : WG_DELAY;
        unsigned need = span > WG_MAX_DELAY ? WG_MAX_DELAY : span < minimum ? minimum : span;
        if (need > g->delay) {
            unsigned rise = (dt + 5) / 6;
            g->delay += need - g->delay < rise ? need - g->delay : rise;
            g->hold = 700;
        } else if (need + 2 >= g->delay)
            g->hold = 700;
        else if (g->hold >= dt)
            g->hold -= dt;
        else if (g->delay > minimum) {
            /* Return one ms at a time, even on a broken run. A healthy
               fast stream can present earlier than the old fixed 50 ms. */
            --g->delay;
            g->hold = 38;
        }
    } else {
        g->at = at;
        g->drift = 0;
        g->moved_at = 0;
        g->eased_at = 0;
        g->prior_q8 = 0;
        g->delay = WG_DELAY;
        g->hold = 340;
    }
    g->demand = 0;
    if (g->count
        && (memcmp(prior->point, frame->point, sizeof frame->point)
            || memcmp(prior->rotation, frame->rotation, sizeof frame->rotation)))
        g->moved_at = g->at;
    if (g->count == WG_POINTS) {
        memmove(g->point, g->point + 1, (WG_POINTS - 1) * sizeof *g->point);
        g->count--;
    }
    WGPoint *p = g->point + g->count++;
    p->direction = 0;
    p->quiet_edge = g->count > 1 && prior->flags == frame->flags && prior->focus == frame->focus
                    && prior->body_epoch == frame->body_epoch && prior->health == frame->health
                    && prior->maximum == frame->maximum
                    && !memcmp(prior->arms, frame->arms, sizeof frame->arms);
    p->source = sample;
    p->received = at;
    memcpy(p->point, frame->point, sizeof p->point);
    memcpy(p->rotation, frame->rotation, sizeof p->rotation);
    return before >= 2 && g->count == 1;
}

/* A repeated final sample need not mean the displayed actor is there
   yet. Drain the last segment without polling idle actors forever. */
static bool wg_draining(const WGlide *g, uint64_t now) {
    return g->count >= 2 && g->moved_at && now >= g->moved_at
           && now - g->moved_at < wg_effective(g, now) + 17;
}

/* Interpolate only between accepted observations on this binding. If
   the path runs dry, wait at its last real observation. Never project
   speed, turn rate or a previous life into an unseen future. */
static bool wg_read(const WGlide *g, uint64_t now, uint64_t bound, WBlend *out) {
    if (g->count < 2 || now < g->at)
        return false;
    const WGPoint *last = g->point + g->count - 1;
    if (last->received < bound || now < last->received)
        return false;
    double delay = wg_delay_q8(g, now) / 256.;
    double back = now - g->at >= delay ? 0 : delay - (now - g->at);
    if (!back) {
        *out = (WBlend){last->point, last->point, last->rotation, last->rotation, 1.};
        return true;
    }
    for (unsigned j = g->count - 1; j; j--) {
        const WGPoint *b = &g->point[j], *a = b - 1;
        if (a->received < bound)
            break;
        uint64_t ahead = last->source - a->source;
        if (ahead >= back) {
            *out = (WBlend){a->point, b->point, a->rotation, b->rotation,
                            (ahead - back) / (b->source - a->source)};
            return true;
        }
    }
    /* A fresh series need not have a full buffer yet. */
    for (unsigned j = 0; j < g->count; j++) {
        const WGPoint *a = g->point + j;
        if (a->received < bound)
            continue;
        *out = (WBlend){a->point, a->point, a->rotation, a->rotation, 1.};
        return true;
    }
    return false;
}
#endif
