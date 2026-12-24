#ifndef TANDEM_SHARED_LEDGER_H
#define TANDEM_SHARED_LEDGER_H

/* Attempt lifetime, not WService lifetime. Only serialized engine/transport
   callbacks touch this. The collision and controller threads continue to
   use their much shorter, atomically published local leases. No address,
   transform, pending hit, pilot identity or command survives a re-seat. */

enum {
    WL_BATCH = 24,
    WL_NEEDS = 12,
    WL_BEAT = 64,
    WL_RETRY = 170,
    WL_QUESTION = 580,
    WL_ROTATE = 820,
    WL_LATE = 360,
    WL_PROOF = 420
};

enum {
    WL_NONE,
    WL_DISCOVER,
    WL_MISSING,
    WL_REFETCH,
    WL_REBIND,
    WL_ZERO,
    WL_RELEASED,
    WL_SCRIPT,
    WL_CLOSING
};

/* A fact is a compact reference to a particular host measurement, not a
   second AP channel. A repeated directory entry never refreshes that
   measurement or authorizes use of its values on a native body. */
typedef struct {
    uint32_t life, frame, ap, maximum, base, echo, proof;
    uint16_t placement, seat;
    uint32_t state;
} WLFact;

typedef struct {
    uint32_t life, token;
    uint16_t placement, seat;
    uint32_t why;
} WLNeed;

typedef struct {
    WHeader header;
    WLFact row[WL_BATCH];
} WLList;

typedef struct {
    WHeader header;
    WLNeed row[WL_NEEDS];
} WLQuestions;

_Static_assert(sizeof(WLFact) == 36 && sizeof(WLNeed) == 16 && sizeof(WLList) <= 1000
                   && sizeof(WLQuestions) <= 1000 && OR_SEATS <= UINT16_MAX,
               "campaign directory layout");

typedef struct {
    uint64_t at;
    uint32_t generation;
    uint16_t spawn;
    uint8_t kind;
    bool positive, ended;
} WLLocal;

typedef struct {
    uint64_t at, sent, ack;
    uint32_t token, life, after, floor, revision;
    uint16_t placement;
    uint8_t why;
} WLRequest;

typedef struct {
    WLFact truth;
    uint64_t observed, heard, announced;
    uint32_t known, stamped, retired, paired;
    /* known: last full host frame; stamped: last directory serial.
       retired: irreversible native ending for that lifetime.
       paired: previous host lifetime actually joined locally. */
    WLLocal local;
    WLRequest request;
    uint64_t interest, urgent, diagnostic, inspection;
    uint32_t last_token;
    uint32_t end_life;
    uint64_t end_requested;
    uint8_t end_replies;

    struct {
        uint32_t life, body, revision, end_frame;
        uint64_t active, concluded;
    } witness;

    WorldCue cue;
    uint64_t inspected_slot, registered_at;
    uint32_t registered_life;
    uint64_t origin_observation;
    uint8_t registration;
    uint16_t allow, deny;
    uint8_t status, want, flags, loaded, rejection;
    bool dirty;
} WLEntity;

typedef struct {
    ORMap map;
    uint64_t room, epoch, peer_epoch, now, next;
    int32_t mission;
    uint32_t scene, peer_scene, difficulty;
    bool host;
    unsigned rotation, question, asks, answered, joined, inspect, closure, review;
    uint64_t closed;
    WLEntity entry[OR_SEATS];
} WLLedger;

static WLLedger wl;

static bool wl_same(const Campaign *campaign) {
    return campaign && campaign->linked && wl.room && wl.room == campaign->room
           && wl.epoch == campaign->epoch && wl.peer_epoch == campaign->peer_epoch
           && wl.mission == campaign->mission && wl.scene == campaign->scene
           && wl.peer_scene == campaign->peer_scene && wl.host == campaign->host
           && wl.difficulty == campaign->difficulty && campaign->now >= wl.now;
}

static WLEntity *wl_at(unsigned i) {
    int n = or_seat(wl.map, i);
    return n < 0 ? NULL : wl.entry + n;
}

static void wl_begin(const Campaign *campaign) {
    if (!wl_same(campaign) || (!ws.room && !ws.spawn && !ws.serial)) {
        memset(&wl, 0, sizeof wl);
        wl.map = or_map(campaign->mission);
        wl.room = campaign->room;
        wl.epoch = campaign->epoch;
        wl.peer_epoch = campaign->peer_epoch;
        wl.scene = campaign->scene;
        wl.peer_scene = campaign->peer_scene;
        wl.mission = campaign->mission;
        wl.difficulty = campaign->difficulty;
        wl.host = campaign->host;
    } else {
        /* The two physical seats were rebuilt, not the campaign. Keep the
           authority history, drop every permission and request to use it. */
        for (unsigned j = 0; j < wl.map.count; j++) {
            WLEntity *entity = wl.entry + j;
            entity->request = (WLRequest){0};
            entity->local = (WLLocal){0};
            entity->urgent = entity->interest = entity->announced = entity->inspection = 0;
            entity->observed = entity->heard = entity->registered_at = 0;
            entity->dirty = false;
            entity->cue = 0;
            memset(&entity->witness, 0, sizeof entity->witness);
        }
        wl.next = 0;
    }
    wl.now = campaign->now;
}

static void wl_disconnect(const Campaign *campaign) {
    if (!campaign || !campaign->linked || campaign->room != wl.room || campaign->epoch != wl.epoch
        || campaign->peer_epoch != wl.peer_epoch || campaign->host != wl.host
        || campaign->now < wl.now)
        memset(&wl, 0, sizeof wl);
}

static WorldState wl_state(const WFrame *frame) {
    if (frame->flags & W_HIDDEN)
        return WORLD_ASLEEP;
    if (!frame->health)
        return frame->flags & W_DEFEAT ? WORLD_ENDED : WORLD_EMPTY;
    return frame->flags & W_ACTIVE ? WORLD_ACTIVE : WORLD_TRANSIT;
}

static void wl_observe(const Campaign *campaign, unsigned i, const WFrame *frame, bool positive,
                       bool ended) {
    WLEntity *entity = wl_at(i);
    const WTrack *track = w_track(i);
    if (!entity || track->inert || !track->life || !track->ref.actor
        || w_staged_member(campaign->staged, i) || entity->truth.life != frame->lifetime
        || entity->truth.frame != entity->known
        || (campaign->host ? track->life : track->bound_to) != frame->lifetime)
        return;
    unsigned rev = atomic_load(&w_revision);
    if (positive && wl_state(frame) == WORLD_ACTIVE && !track->terminal
        && track->seen == ws.sweep) {
        entity->witness.life = frame->lifetime;
        entity->witness.body = track->life;
        entity->witness.revision = rev;
        entity->witness.active = campaign->now;
        entity->witness.concluded = 0;
        entity->witness.end_frame = 0;
    } else if (ended && wl_state(frame) == WORLD_ENDED && !entity->witness.concluded
               && entity->witness.life == frame->lifetime && entity->witness.body == track->life
               && entity->witness.revision == rev && entity->witness.active) {
        entity->witness.concluded = campaign->now;
        entity->witness.end_frame = entity->known;
    }
}

static bool wl_accepts(unsigned i, const WFrame *f, uint32_t frame) {
    const WLEntity *entity = wl_at(i);
    if (!entity)
        return true; /* a secondary area keeps its own native path */
    if (f->lifetime < entity->truth.life || frame < entity->truth.frame || frame <= entity->known)
        return false;
    if (f->lifetime == entity->retired && wl_state(f) != WORLD_ENDED)
        return false;
    if (entity->truth.frame != frame)
        return true;
    return entity->truth.life == f->lifetime && entity->truth.state == wl_state(f)
           && entity->truth.ap == f->health && entity->truth.maximum == f->maximum
           && entity->truth.base == f->base && entity->truth.placement == f->placement;
}

static void wl_record(const Campaign *campaign, unsigned i, const WFrame *f, uint32_t frame,
                      uint64_t at) {
    WLEntity *entity = wl_at(i);
    if (!entity || !frame || !wl_accepts(i, f, frame))
        return;
    WLFact b = {.life = f->lifetime,
                .frame = frame,
                .ap = f->health,
                .maximum = f->maximum,
                .base = f->base,
                .placement = f->placement,
                .seat = (uint16_t)(i - wl.map.first),
                .state = (uint8_t)wl_state(f)};
    bool changed = entity->truth.life != b.life || entity->truth.state != b.state
                   || entity->truth.placement != b.placement;
    if (entity->truth.life != b.life) {
        if (entity->request.life && entity->request.life != b.life)
            entity->request = (WLRequest){0};
    }
    entity->truth = b;
    entity->known = frame;
    entity->observed = at;
    entity->heard = campaign->now;
    if (b.state == WORLD_ENDED) {
        entity->retired = b.life;
        if (entity->end_life != b.life) {
            entity->end_life = b.life;
            entity->end_replies = 0;
            entity->end_requested = 0;
        }
    }
    if (!campaign->host)
        return;
    wl_observe(campaign, i, f, b.state == WORLD_ACTIVE,
               b.state == WORLD_ENDED && w_track(i)->terminal);
    entity->dirty |= changed;
    /* A receipt requires a NEW, successfully submitted, post-question
       sample. Retransmitting a stored packet is not a new observation. */
    WLRequest *q = &entity->request;
    if (q->why != WL_REBIND || q->life != b.life || q->floor || frame <= q->after || q->at >= at
        || !w_recent(campaign->now, q->at, WL_QUESTION) || b.state != WORLD_ACTIVE
        || q->placement != b.placement || w_staged_member(campaign->staged, i) || w_track(i)->inert
        || w_track(i)->terminal || w_track(i)->life != b.life || w_track(i)->verified < q->at
        || !entity->local.positive || entity->local.ended || entity->local.generation != b.life
        || entity->local.at != at)
        return;
    q->floor = frame;
    q->ack = at;
    entity->dirty = true;
    wl.answered++;
}

static inline bool al_ordinary(ORMap, unsigned);

static void wl_local(const Campaign *campaign, unsigned i, const WLive *live) {
    WLEntity *entity = wl_at(i);
    if (!entity)
        return;
    WTrack *track = w_track(i);
    WorldBody kind = (live->ended & 0x27)                        ? BODY_ENDING
                     : !live->ap.current                         ? BODY_EMPTY
                     : w_staged_member(campaign->staged, i)      ? BODY_STAGED
                     : ac6_residency(&live->seat) == AC6_LEAVING ? BODY_LEAVING
                     : (live->spawn & 1) || !w_playing(live)     ? BODY_HIDDEN
                                                                 : BODY_PRESENT;
    uint32_t life = campaign->host ? track->life : track->bound_to;
    /* A local end is NOT permission to end the host life. It does mean
       that a later living actor cannot inherit its commands just
       because the game kept the same slot, handle and modules. Only
       ordinary, previously paired bodies with explicit native ending
       bits qualify. A zero alone is insufficient. */
    if (!campaign->host && life && !track->local_end && ac6_ending(live->ap.current, live->ended)
        && entity->truth.state == WORLD_ACTIVE && entity->truth.life == life && track->last_frame
        && entity->witness.active && entity->witness.life == life
        && entity->witness.body == track->life
        && entity->witness.revision == atomic_load(&w_revision) && !track->inert
        && !w_staged_member(campaign->staged, i) && al_ordinary(wl.map, i)) {
        track->local_end = life;
        wc_offer(i, 0);
        if (campaign->report)
            campaign->report("world.local-end", i, track->life, life);
    }
    if (track->local_end && kind == BODY_PRESENT) {
        track->verified = track->authority = 0;
        ws.rescan = true;
        wc_offer(i, 0);
    }
    bool paired = life && (campaign->host || (life == entity->truth.life && track->last_frame));
    if (paired)
        entity->paired = life;
    entity->local = (WLLocal){.at = campaign->now,
                              .generation = track->life,
                              .spawn = live->spawn,
                              .kind = (uint8_t)kind,
                              .positive = kind == BODY_PRESENT,
                              .ended = !!(live->ended & 0x27)};
}

typedef struct {
    uint8_t kind, status, want, flags;
} WLVisibility;

static void wl_census(const Campaign *campaign, const WLVisibility *visible) {
    for (unsigned n = 0; n < wl.map.count; n++) {
        WLEntity *entity = &wl.entry[n];
        unsigned i = wl.map.first + n;
        if (!w_slots[i])
            continue;
        entity->status = visible[n].status;
        entity->want = visible[n].want;
        entity->flags = visible[n].flags;
        if (visible[n].kind == BODY_UNBOUND && w_cached(i)->seen == ws.sweep && w_cached(i)->life
            && entity->local.generation == w_cached(i)->life)
            continue;
        /* A slot awaiting a budgeted bind is not a disappearance. */
        entity->local = (WLLocal){.at = campaign->now, .kind = visible[n].kind};
    }
}

static WLVisibility wl_slot(const WSlot *s) {
    static const uint8_t kinds[] = {
        [AC6_UNCERTAIN] = BODY_UNKNOWN, [AC6_VACANT] = BODY_ABSENT,
        [AC6_DORMANT] = BODY_DORMANT,   [AC6_PRELOADED] = BODY_PRELOADED,
        [AC6_ARRIVING] = BODY_LOADING,  [AC6_LEAVING] = BODY_LEAVING,
        [AC6_DISABLED] = BODY_HIDDEN,   [AC6_RESIDENT] = BODY_UNBOUND};
    unsigned kind = kinds[ac6_residency(s)];
    return (WLVisibility){(uint8_t)kind, s->status, s->want, s->flags};
}

static WorldBody wl_body(const Campaign *campaign, unsigned i, const WLEntity *entity) {
    const WTrack *track = w_cached(i);
    if (!ws.scan || !entity->local.at)
        return BODY_UNKNOWN;
    if (track->seen != ws.sweep || !track->ref.actor || !track->life
        || entity->local.generation != track->life)
        return entity->local.generation ? BODY_UNBOUND : (WorldBody)entity->local.kind;
    if (w_staged_member(campaign->staged, i))
        return BODY_STAGED;
    if (entity->local.kind != BODY_PRESENT)
        return (WorldBody)entity->local.kind;
    if (track->local_end)
        return BODY_REPLACED;
    /* A failed live identity check invalidates an earlier positive
       observation immediately. Keep the host fact, not a phantom local
       witness until the next census. A later exact read can recover. */
    if (!track->verified)
        return BODY_UNBOUND;
    if (!campaign->host && track->blocked_life && track->blocked_life >= entity->truth.life)
        return BODY_REPLACED;
    if (!campaign->host
        && (!track->bound_to || track->bound_to != entity->truth.life || !track->last_frame))
        return BODY_WAITING;
    return BODY_PRESENT;
}

static bool wl_requested(const Campaign *campaign, const WLEntity *entity) {
    return entity->request.why && entity->request.why != WL_RELEASED
           && w_recent(campaign->now, entity->request.at, WL_QUESTION)
           && (!entity->request.life || entity->request.life == entity->truth.life);
}

static bool wl_attention(const Campaign *campaign, unsigned i) {
    const WLEntity *entity = wl_at(i);
    return entity
           && (w_recent(campaign->now, entity->urgent, WL_QUESTION)
               || w_recent(campaign->now, entity->interest, WL_QUESTION));
}

static bool wl_owner_ok(unsigned i, uint32_t life) {
    const WLEntity *entity = wl_at(i);
    if (entity && !wl.host && w_track(i)->local_end)
        return false;
    if (!entity || !entity->truth.life)
        return true;
    if (wl.host && life > entity->truth.life)
        return true; /* verified local replacement */
    return life && life == entity->truth.life && life != entity->retired
           && entity->truth.state == WORLD_ACTIVE && entity->known == entity->truth.frame;
}

bool world_entity(const Campaign *campaign, uint16_t i, WorldEntity *out) {
    if (!out)
        return false;
    *out = (WorldEntity){0};
    if (!wl_same(campaign) || !w_session(campaign))
        return false;
    const WLEntity *entity = wl_at(i);
    if (!entity)
        return false;
    const WLFact *b = &entity->truth;
    const WTrack *track = w_cached(i);
    WorldBody body = wl_body(campaign, i, entity);
    bool matched = body == BODY_PRESENT && b->life
                   && (campaign->host ? track->life : track->bound_to) == b->life;
    *out = (WorldEntity){
        .lifetime = b->life,
        .incarnation = entity->local.generation,
        .placement = i,
        .frame = b->frame,
        .ap = b->ap,
        .maximum = b->maximum,
        .base = b->base,
        .observed_ms = entity->observed,
        .inspected_ms = entity->local.at,
        .state = (WorldState)b->state,
        .local = body,
        .matched = matched,
        .local_motion = (WorldMotion)track->movement.kind,
        .host_motion = (WorldMotion)(campaign->host ? track->movement.sent : w_received(i)->mover),
        .recent =
            entity->known == b->frame && w_recent(campaign->now, entity->observed, W_VITAL_MS),
        .peer_missing = campaign->host && wl_requested(campaign, entity)};
    return true;
}

bool world_population(const Campaign *campaign, uint16_t entity, WorldPopulation *out) {
    if (!out)
        return false;
    *out = (WorldPopulation){0};
    if (!wl_same(campaign) || !w_session(campaign))
        return false;
    const WSubject *subject = w_subject(w_route(campaign->mission), entity);
    if (!subject)
        return false;
    for (unsigned j = 0; j < subject->count; j++) {
        unsigned i = w_members[subject->first + j];
        WorldEntity b;
        if (!world_entity(campaign, (uint16_t)i, &b))
            continue;
        ++out->placements;
        if (b.state != WORLD_UNKNOWN)
            ++out->observed;
        if (b.state == WORLD_ENDED)
            ++out->ended;
        else if (b.state == WORLD_ACTIVE && b.recent) {
            ++out->live;
            if (b.matched)
                ++out->projected;
            else
                ++out->unresolved;
        } else
            ++out->unresolved;
    }
    return out->placements != 0;
}
#endif
