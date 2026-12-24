#ifndef TANDEM_MOTION_SETTLEMENT_H
#define TANDEM_MOTION_SETTLEMENT_H

/* A successful setter is not evidence that the next physics step kept
   the movement. For an ordinary NPC, compare three points: before the
   command, immediate readback, and the next local observation. Subtract
   the host's own displacement before attributing a reversal to physics.
   All comparisons here use millimetres, not engine world units. */
typedef struct {
    uint64_t stamp, since;
    uint32_t interval, serial, receipt;
    unsigned reversals, aligned;
} OUSettlement;

static inline bool ou_reversed(const OURequest *q, const OUReceipt *r, const float live[4]) {
    if (!r || !r->ready || !r->native_turn || !r->ticket || r->interval != q->interval
        || r->life != q->life || r->placement != q->placement || r->area != q->area
        || q->stamp < r->at || q->stamp - r->at > 55 || q->frame.serial <= r->serial)
        return false;
    double wanted[3], paid[3], change[3], returned[3];
    for (unsigned k = 0; k < 3; ++k) {
        wanted[k] = r->goal[k] - r->before[k] * 1000.;
        paid[k] = (r->after[k] - (double)r->before[k]) * 1000.;
        change[k] = q->frame.point[k] - r->goal[k];
        returned[k] = change[k] - (live[k] - (double)r->after[k]) * 1000.;
    }
    double debt = ou_len(wanted), along = 0., lost = 0.;
    if (!(debt > 4000. && debt <= 120000. && ou_len(change) <= 8500.))
        return false;
    for (unsigned k = 0; k < 3; ++k) {
        along += paid[k] * wanted[k] / debt;
        lost += returned[k] * wanted[k] / debt;
    }
    /* Don't confuse an accelerating target, a single impact, a sideways
       collision or normal convergence with a repeatedly undone step. */
    return along >= 900. && along <= 120000. && lost >= .7 * along && ou_len(change) < .55 * lost;
}

/* This selects a translation consumer only. The existing relay retains
   heading, animation, attacks, AP, and the exact same authority expiry.
   A copied packet never advances either end of the hysteresis. */
static inline bool ou_settle(OUSettlement *s, const OURequest *q, const OUReceipt *r,
                             const float live[4]) {
    if (!q->interval || !q->stamp || !q->frame.serial || q->frame.kind != OU_WALK
        || s->interval != q->interval || q->stamp < s->stamp || q->stamp - s->stamp > 90
        || q->frame.serial < s->serial) {
        *s = (OUSettlement){.interval = q->interval, .stamp = q->stamp, .serial = q->frame.serial};
        return false;
    }
    if (s->serial == q->frame.serial)
        return s->since != 0;
    s->serial = q->frame.serial;
    s->stamp = q->stamp;
    double offset[3], drive[3], body[3];
    for (unsigned k = 0; k < 3; ++k) {
        offset[k] = q->frame.point[k] - q->reference[k];
        drive[k] = q->frame.point[k] - live[k] * 1000.;
        body[k] = q->reference[k] - live[k] * 1000.;
    }
    double gap = ou_len(body);
    if (!(ou_len(offset) <= 10000. && gap <= 120000. && ou_len(drive) <= 120000.)) {
        *s = (OUSettlement){0};
        return false;
    }
    if (s->since) {
        s->aligned = gap < 2500. && ou_len(drive) < 3000. ? s->aligned + 1 : 0;
        if (q->stamp - s->since < 240 || s->aligned < 4)
            return true;
        s->since = s->aligned = 0;
    }
    bool back = gap >= 6000. && ou_len(drive) >= 6000. && r && r->ticket != s->receipt
                && ou_reversed(q, r, live);
    if (r)
        s->receipt = r->ticket;
    s->reversals = back ? s->reversals + 1 : 0;
    if (s->reversals < 3)
        return false;
    s->since = q->stamp;
    s->reversals = 0;
    return true;
}

/* Never pay a multi-frame correction as one frame of velocity, including
   after a scheduler gap. The target remains the verified body timeline. */
static inline double ou_catchup(uint64_t now, uint64_t last, double gap2) {
    double dt = last && now > last ? fmin(34., (double)(now - last)) : 16.;
    double reach = .27 * dt;
    return gap2 > reach * reach ? reach / sqrt(gap2) : 1.;
}
#endif
