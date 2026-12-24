#ifndef TANDEM_CONTENT_WATCH_H
#define TANDEM_CONTENT_WATCH_H
#include <stdint.h>
#include <stdbool.h>

/* Local evidence only. Never take an ID, table size or authority grant
   from the network or turn one failed read into a user-facing diagnosis. */
enum TDSource {
    TD_NONE,
    TD_MAP_SPAN,
    TD_PLAYER_SHOTS,
    TD_NPC_SHOTS,
    TD_PLAYER_ACTIONS,
    TD_NPC_ACTIONS,
    TD_PART,
    TD_MISSION,
    TD_BINDING,
    TD_LAYOUT,
    TD_SOURCES
};

typedef struct {
    uint64_t since, seen;
    uint32_t key, expected, actual;
    uint8_t samples;
} TDEvidence;

typedef struct {
    uint64_t room, epoch;
    int32_t mission;
    uint32_t reported;
    TDEvidence row[TD_SOURCES];
} TDWatch;

static inline bool td_scope(const TDWatch *w, uint64_t room, uint64_t epoch, int32_t mission) {
    return w && w->room == room && w->epoch == epoch && w->mission == mission;
}

static inline bool td_confirmed(const TDEvidence *e, uint64_t now) {
    return e->seen && e->seen <= now && now - e->seen <= 5000 && e->samples >= 3
           && e->seen >= e->since && e->seen - e->since >= 350;
}

/* An actor can earn proof in its own slot while other, independent
   placements are being inspected. Retain only a bounded public summary. */
static inline bool td_placement(TDWatch *w, uint64_t room, uint64_t epoch, int32_t mission,
                                uint64_t now, enum TDSource source, TDEvidence proof) {
    if (!w || !room || !epoch || mission <= 0 || !now
        || (source != TD_BINDING && source != TD_LAYOUT) || proof.seen != now
        || !td_confirmed(&proof, now) || proof.actual == proof.expected)
        return false;
    if (!td_scope(w, room, epoch, mission))
        *w = (TDWatch){.room = room, .epoch = epoch, .mission = mission};
    w->row[source] = proof;
    const uint32_t bit = 1u << source;
    bool fresh = !(w->reported & bit);
    w->reported |= bit;
    return fresh;
}

static inline bool td_record(TDWatch *w, uint64_t room, uint64_t epoch, int32_t mission,
                             uint64_t now, enum TDSource source, uint32_t key, uint32_t expected,
                             uint32_t actual) {
    if (!w || !room || !epoch || !now || mission <= 0 || (unsigned)source >= TD_SOURCES
        || source == TD_NONE)
        return false;
    if (!td_scope(w, room, epoch, mission))
        *w = (TDWatch){.room = room, .epoch = epoch, .mission = mission};
    TDEvidence *e = w->row + source;
    if (actual == expected) {
        if (e->key == key)
            *e = (TDEvidence){0};
        return false;
    }
    if (!e->seen || e->key != key || e->actual != actual || e->expected != expected || now < e->seen
        || now - e->seen > 3000)
        *e = (TDEvidence){.since = now, .key = key, .expected = expected, .actual = actual};
    if (e->seen == now)
        return false; /* many hits or attempts on one turn */
    e->seen = now;
    if (e->samples < 3)
        ++e->samples;
    const uint32_t bit = 1u << source;
    /* A canceled, positively identified unsupported campaign selection
       is an action, not a sample. It needs immediate feedback. */
    if ((w->reported & bit) || (source != TD_MISSION && (e->samples < 3 || now - e->since < 350)))
        return false;
    w->reported |= bit;
    return true;
}

static inline enum TDSource td_current(const TDWatch *w, uint64_t room, uint64_t epoch,
                                       int32_t mission, uint64_t now) {
    if (!td_scope(w, room, epoch, mission))
        return TD_NONE;
    /* A single unbound actor may be a legitimate scripted phase.
       Record repeated failures for F9, not a misleading mod warning. */
    for (unsigned i = 1; i < TD_SOURCES; i++) {
        if (i == TD_BINDING)
            continue;
        const TDEvidence *e = w->row + i;
        if ((w->reported & (1u << i))
            && (i == TD_MISSION ? (e->seen && e->seen <= now && now - e->seen <= 5000)
                                : td_confirmed(e, now)))
            return (enum TDSource)i;
    }
    return TD_NONE;
}
#endif
