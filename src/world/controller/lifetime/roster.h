#ifndef TANDEM_STATION_ROSTER_H
#define TANDEM_STATION_ROSTER_H

/* The host chooses leases. Receiver order may differ; a receiver never
   elects a different enemy because its own pilot is closer. */
typedef struct {
    unsigned seat;
    int cost;
} ORChoice;

typedef struct {
    ORChoice pick[OR_LIVE];
    unsigned count, candidates;
} ORSelection;

typedef struct {
    uint64_t until;
    uint32_t life;
    uint8_t owed; /* sends skipped, saturating */
} ORHistory;

/* Sorted ascending. Hard boss/script and current pilot interest take
   precedence. Retention only smooths close calls between competitors of
   the same tier. It cannot strand an actor behind a dropped pilot. */
typedef struct {
    double metres;
    bool scripted, target, urgent, foreground, active, retained, handoff;
} ORInterest;

static inline int or_score(ORInterest h) {
    if (!(h.metres >= 0 && h.metres <= 200000))
        return INT_MAX;
    int group = h.scripted                   ? 0
                : h.target                   ? 1
                : h.urgent                   ? 2
                : (h.foreground && h.active) ? 3
                : h.foreground               ? 4
                : h.active                   ? 5
                                             : 6;
    /* Bound the distance component even on unusually large maps. */
    int distance = (int)fmin(h.metres, 3000.);
    /* Keep the existing group order: even 350 + 95 is smaller
       than the 1096-point margin between tiers. */
    return group * 4096 + distance - (h.retained ? 95 : 0) - (h.handoff && group >= 3 ? 350 : 0);
}

static inline bool or_before(ORChoice a, ORChoice b) {
    return a.cost < b.cost || (a.cost == b.cost && a.seat < b.seat);
}

static inline void or_offer(ORSelection *s, ORChoice q) {
    if (q.seat >= OR_SEATS)
        return;
    for (unsigned k = 0; k < s->count; k++)
        if (s->pick[k].seat == q.seat)
            return;
    s->candidates++;
    unsigned j = s->count;
    while (j && or_before(q, s->pick[j - 1]))
        --j;
    if (j >= OR_LIVE)
        return;
    if (s->count < OR_LIVE)
        ++s->count;
    for (unsigned k = s->count - 1; k > j; --k)
        s->pick[k] = s->pick[k - 1];
    s->pick[j] = q;
}

/* At saturation, send the four highest priorities and rotate the rest.
   If the order changes, give a missed tick precedence over static rank,
   so cycling contenders cannot indefinitely displace the same actor.
   This is a transmission schedule, never an extension of TTL. */
typedef struct {
    unsigned seats[OR_LIVE], count, sent;
} ORVisit;

static inline ORVisit or_visit(const ORSelection *s, ORHistory *history, bool send) {
    ORVisit v = {.count = s->count};
    for (unsigned j = 0; j < s->count; j++) {
        unsigned seat = s->pick[j].seat;
        /* First four get every send. Keep original priority on ties,
           rotate all other active actors by longest wait. A boolean
           owed would starve the last row of a larger roster. */
        unsigned k = j;
        while (send && k > OR_CORE && history[v.seats[k - 1]].owed < history[seat].owed) {
            v.seats[k] = v.seats[k - 1];
            --k;
        }
        v.seats[k] = seat;
    }
    if (send) {
        v.sent = s->count < OR_ROWS ? s->count : OR_ROWS;
        for (unsigned k = 0; k < v.count; k++) {
            ORHistory *h = history + v.seats[k];
            if (k < v.sent)
                h->owed = 0;
            else if (h->owed < UINT8_MAX)
                ++h->owed;
        }
    }
    return v;
}
#endif
