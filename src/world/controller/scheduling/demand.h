#ifndef TANDEM_STATION_DEMAND_H
#define TANDEM_STATION_DEMAND_H
#define TANDEM_QUERY 1

/* An interest notice means this pilot's own game loaded an ordinary
   enemy near this pilot. Never a transform, AP report or order. Coordinates
   are only a discrepancy veto. No native set or actor handle crosses. */
enum {
    AL_QUERY = 44,
    AL_VIEW = 43,
    AL_ROWS = 3,
    AL_SPAN = 325,
    AL_GAP = 270,
    AL_COLD = 550,
    AL_NEAR = 520,
    AL_FAR = 690,
    AL_LIMIT = 6
};

typedef struct {
    uint64_t key;
    uint32_t life, shape;
    uint16_t placement, unused;
    int32_t point[3];
} ALNote;

typedef struct {
    WHeader header;
    ALNote row[AL_ROWS];
} ALMail;

_Static_assert(sizeof(ALNote) == 32 && sizeof(ALMail) == 128 && AL_LIMIT == 2 * AL_ROWS,
               "two send turns per funded cohort");

typedef struct {
    ALNote note;
    uint64_t sample, at, received;
    uint32_t sequence, revision;
    bool pair;
} ALDemand;

/* A dormant slot nominates a local question only. The bit is an
   index in a shared, immutable placement table, not a native mask or
   actor handle. No query or missing reply grants a residency request. */
typedef struct {
    uint32_t bits[OR_SEATS / 32];
} ALList;

typedef struct {
    WHeader header;
    ALList list;
} ALQuery;

_Static_assert(sizeof(ALQuery) == sizeof(WHeader) + OR_SEATS / 8 && sizeof(ALQuery) <= 1000,
               "one small query");

static inline bool al_listed(const ALList *s, unsigned n) {
    return n < OR_SEATS && (s->bits[n >> 5] & (1u << (n & 31)));
}

static struct {
    uint64_t probed[OR_SEATS], asked[OR_SEATS], requested, queried;
    uint32_t seen, origin[OR_SEATS];
    uint64_t offered[OR_SEATS];
    ALList wanted, last;
    unsigned sent_queries, got_queries;
    ALDemand peer[OR_SEATS];
    uint64_t tried[OR_SEATS], blocked[OR_SEATS], stamp;
    unsigned sequence, attempts, offers, receipts, pairs, late, granted, released, changes, ready;
} al;

static inline bool al_ordinary(ORMap map, unsigned i) {
    return or_seat(map, i) >= 0 && !or_ac(i) && !w_bar(i) && !w_driven[i] && !w_proxy(i)
           && !w_rule_index[i];
}

static inline bool al_query(const Campaign *campaign, const WHeader *header, const uint8_t *data,
                            size_t size, unsigned lag, uint64_t sample) {
    if (!sample || header->count != 1 || size != sizeof(ALList))
        return false;
    ALList wanted;
    memcpy(&wanted, data, size);
    ORMap map = or_map(campaign->mission);
    for (unsigned n = 0; n < OR_SEATS; n++)
        if (al_listed(&wanted, n) && (n >= map.count || !al_ordinary(map, map.first + n)))
            return false;
    if (header->serial <= al.seen)
        return true;
    al.seen = header->serial;
    unsigned age = w_intent_age(campaign, sample, lag);
    if (campaign->down || campaign->duel || campaign->scene != campaign->peer_scene
        || age > AL_SPAN)
        return true;
    al.wanted = wanted;
    al.requested = w_sample_at(campaign->now, age);
    al.got_queries++;
    return true;
}

static inline bool al_same(const ALNote *a, const ALNote *b) {
    return a->key == b->key && a->life == b->life && a->shape == b->shape
           && a->placement == b->placement;
}

/* Serialized staging, no native calls. Validate the whole batch first.
   One proof on a different source turn cannot qualify a stale, replaced
   or stage-gated body. Re-reads of one sample are never a second proof. */
static bool al_receive(const Campaign *campaign, const WHeader *header, const uint8_t *data,
                       size_t n, unsigned lag, uint64_t sample) {
    if (!sample || !header->count || header->count > AL_ROWS || n != header->count * sizeof(ALNote))
        return false;
    ORMap map = or_map(campaign->mission);
    unsigned place[AL_ROWS];
    ALNote row[AL_ROWS];
    memcpy(row, data, n);
    for (unsigned k = 0; k < header->count; k++) {
        const ALNote *p = row + k;
        int i = w_find(p->key);
        if (i < 0 || !al_ordinary(map, (unsigned)i) || !p->life || !p->shape
            || (p->placement & ~0x1ffeu) || p->unused)
            return false;
        place[k] = (unsigned)i - map.first;
        for (unsigned prior = 0; prior < k; prior++)
            if (place[prior] == place[k])
                return false;
        for (unsigned x = 0; x < 3; x++)
            if (p->point[x] < -100000000 || p->point[x] > 100000000)
                return false;
    }
    if (header->serial <= al.sequence)
        return true;
    al.sequence = header->serial;
    if (campaign->peer_down || campaign->duel || campaign->scene != campaign->peer_scene)
        return true;
    uint32_t age = w_intent_age(campaign, sample, lag);
    uint64_t at = age <= AL_GAP ? w_sample_at(campaign->now, age) : 0;
    if (!at) {
        ++al.late;
        return true;
    }
    unsigned revision = atomic_load(&w_revision);
    for (unsigned k = 0; k < header->count; k++) {
        if (!w_recent(campaign->now, al.asked[place[k]], 600))
            continue;
        ALDemand *d = al.peer + place[k];
        if (d->sample && (sample <= d->sample || at < d->at || row[k].life < d->note.life))
            continue;
        bool pair = d->sample && d->revision == revision && sample - d->sample >= 14
                    && sample - d->sample <= AL_GAP && w_recent(at, d->at, AL_GAP)
                    && al_same(&d->note, row + k);
        *d = (ALDemand){.note = row[k],
                        .sample = sample,
                        .at = at,
                        .received = campaign->now,
                        .sequence = header->serial,
                        .revision = revision,
                        .pair = pair};
        al.receipts++;
        al.pairs += pair;
    }
    return true;
}

/* AL_SPAN is always the upper bound for pose freshness and for issuing
   a NEW request. The loader can itself take a quarter of a second.
   Do not tear a valid request down solely because the next proof is in
   transit. Only the same already-validated actor gets one observation
   interval from actual receipt, with the sender and local ages bounded
   independently. No bearing on movement, attacks, the AI or damage. */
static inline bool al_fresh(const Campaign *campaign, unsigned n, bool holding) {
    if (n >= od.map.count || n >= OR_SEATS || campaign->peer_down || campaign->duel
        || !campaign->linked || !campaign->synced || !campaign->world || !campaign->engine
        || !campaign->pose_sender || !campaign->scene || campaign->scene == UINT32_MAX
        || campaign->scene != campaign->peer_scene
        || !w_recent(campaign->now, campaign->pose_data, AL_SPAN))
        return false;
    const ALDemand *d = al.peer + n;
    unsigned age = holding ? 2 * AL_GAP : AL_SPAN;
    return d->pair && d->revision == atomic_load(&w_revision) && w_recent(campaign->now, d->at, age)
           && w_recent(campaign->now, d->received, AL_GAP)
           && d->note.key == w_slots[od.map.first + n]
           && w_intent_age(campaign, d->sample, 0) <= age;
}

static inline bool al_due(const Campaign *campaign, unsigned n) {
    return al_fresh(campaign, n, false);
}
#endif
