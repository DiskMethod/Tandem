#ifndef TANDEM_SHARED_DIRECTORY_H
#define TANDEM_SHARED_DIRECTORY_H

/* The rotating directory is independent of expensive drive selection.
   It carries no pose, attack, native handle, world flags or revive order.
   A missing projection gets attention, not authority. A repair consumes
   normal actor budget and ultimately requires two NEW real motion rows. */

static bool wl_can_talk(const Campaign *campaign) {
    return wl_same(campaign) && wl.map.count && !campaign->duel && campaign->scene
           && campaign->scene != UINT32_MAX && campaign->scene == campaign->peer_scene
           && !(campaign->down && campaign->peer_down);
}

static bool wl_valid_fact(const WLFact *b, unsigned i, uint32_t serial) {
    if (!b->life || !b->frame || b->frame >= serial || b->state < WORLD_ACTIVE
        || b->state > WORLD_ENDED || (b->placement & ~8191u) || !b->maximum
        || b->maximum > 10000000u || b->base > 10000000u || b->ap > b->maximum
        || !!b->echo != !!b->proof || b->proof > b->frame)
        return false;
    if (b->state == WORLD_ACTIVE && (!b->ap || b->placement & 1))
        return false;
    if (b->state == WORLD_TRANSIT && (!b->ap || b->placement & 1))
        return false;
    if (b->state == WORLD_ASLEEP && !(b->placement & 1))
        return false;
    if (b->state >= WORLD_EMPTY && (b->ap || (b->placement & 1)))
        return false;
    if (b->echo && (b->state != WORLD_ACTIVE || !al_ordinary(wl.map, i)))
        return false;
    return true;
}

static bool wl_valid_need(const WLNeed *q, unsigned i) {
    if (!q->why || q->why > WL_CLOSING || q->placement & ~8191u)
        return false;
    if (q->why == WL_CLOSING)
        return !q->token && q->life && !q->placement && al_ordinary(wl.map, i);
    if (q->why == WL_REBIND)
        return q->token && q->life && !(q->placement & 1) && al_ordinary(wl.map, i);
    return !q->token && !q->placement && (q->life || q->why == WL_DISCOVER || q->why == WL_SCRIPT);
}

static void wl_hear_fact(const Campaign *campaign, WLEntity *entity, unsigned i, const WLFact *b,
                         uint32_t serial, uint64_t at) {
    if (serial <= entity->stamped)
        return;
    entity->stamped = serial;
    if (entity->truth.life > b->life || (entity->retired == b->life && b->state != WORLD_ENDED))
        return;
    if (b->frame >= entity->truth.frame) {
        /* Directory may arrive before or after the full pose. Only an
           actual state change fences an in-flight motion stream. A normal
           pulse lost in transport does NOT stop a healthy projection. */
        bool fence = entity->truth.life != b->life || entity->truth.state != b->state
                     || entity->truth.placement != b->placement;
        if (b->frame == entity->truth.frame
            && (fence || entity->truth.ap != b->ap || entity->truth.maximum != b->maximum
                || entity->truth.base != b->base))
            return;
        if (fence || !entity->known || entity->truth.frame > entity->known) {
            if (entity->truth.life != b->life || b->state != WORLD_ACTIVE) {
                entity->request = (WLRequest){0};
            }
            if (fence) {
                entity->urgent = at;
                /* A newer directory entry may reach us first. It can
                   withdraw an old drive, never activate a new one. */
                if (w_track(i)->bound_to) {
                    md_yield(i);
                    steer_retire(i);
                    w_bias_drop(i);
                    w_remote(i)->glide = (WGlide){0};
                }
                if (w_track(i)->bound_to
                    && (w_track(i)->bound_to != b->life
                        || (b->state != WORLD_ACTIVE && b->state != WORLD_TRANSIT))) {
                    /* Invalidate only cached application rights. The next
                       engine tick publishes the revised collision lease. */
                    wc_offer(i, 0);
                    w_track(i)->authority = 0;
                }
            }
            entity->truth = *b;
            entity->truth.echo = entity->truth.proof = 0;
            if (b->state == WORLD_ENDED)
                entity->retired = b->life;
        }
        entity->heard = at;
    }
    WLRequest *q = &entity->request;
    if (!b->echo || b->echo != q->token || q->why != WL_REBIND || q->life != b->life
        || b->life != entity->truth.life || entity->truth.state != WORLD_ACTIVE
        || entity->truth.placement != q->placement || q->placement != b->placement
        || q->token != w_track(i)->life || b->proof <= q->after || q->floor
        || !w_recent(campaign->now, q->at, WL_QUESTION) || q->revision != atomic_load(&w_revision))
        return;
    q->ack = campaign->now;
    q->floor = b->proof;
}

static void wl_hear_need(const Campaign *campaign, WLEntity *entity, unsigned i, const WLNeed *v,
                         uint32_t serial, uint64_t at) {
    if (serial <= entity->stamped)
        return;
    entity->stamped = serial;
    const WLFact *b = &entity->truth;
    WLRequest *q = &entity->request;
    if (v->life && v->life != b->life)
        return;
    if (v->why == WL_CLOSING) {
        if (b->state == WORLD_ENDED && b->life == entity->end_life && entity->end_replies < 2)
            entity->end_requested = campaign->now;
        return;
    }
    if (v->why == WL_RELEASED) {
        *q = (WLRequest){0};
        entity->urgent = 0;
        return;
    }
    if (v->why == WL_REBIND
        && (b->state != WORLD_ACTIVE || v->placement != b->placement
            || v->token < entity->last_token || w_track(i)->life != v->life))
        return;
    if (v->token)
        entity->last_token = v->token;
    bool repeat = v->why == q->why && v->life == q->life && v->token == q->token
                  && v->placement == q->placement && w_recent(campaign->now, q->at, WL_QUESTION)
                  && (!q->floor || w_recent(campaign->now, q->ack, WL_PROOF));
    if (!repeat)
        *q = (WLRequest){.life = v->life,
                         .token = v->token,
                         .placement = v->placement,
                         .why = v->why,
                         .after = ws.serial,
                         .revision = atomic_load(&w_revision)};
    /* Measure from receipt on THIS clock. A late question can never
       certify a capture which happened before it arrived. */
    q->at = campaign->now;
    entity->urgent = at;
    if (v->why == WL_REBIND && q->floor)
        entity->dirty = true;
    if (!repeat && v->why != WL_DISCOVER)
        entity->dirty = true;
}

static bool wl_receive(const Campaign *campaign, unsigned type, const WHeader *header,
                       const uint8_t *src, size_t bytes, unsigned lag, uint64_t sample) {
    bool host = type == TC_RECOVER;
    if (campaign->host != host || !sample || !header->count
        || header->count > (host ? WL_NEEDS : WL_BATCH)
        || bytes != header->count * (host ? sizeof(WLNeed) : sizeof(WLFact)))
        return false;
    if (!wl_can_talk(campaign))
        return true; /* an actor restart can outlive delivery */
    WLFact facts[WL_BATCH];
    WLNeed asks[WL_NEEDS];
    if (host)
        memcpy(asks, src, bytes);
    else
        memcpy(facts, src, bytes);
    bool seen[OR_SEATS] = {0};
    for (unsigned j = 0; j < header->count; j++) {
        unsigned n = host ? asks[j].seat : facts[j].seat;
        unsigned i = wl.map.first + n;
        if (n >= OR_SEATS || seen[n] || or_seat(wl.map, i) != (int)n
            || !(host ? wl_valid_need(&asks[j], i) : wl_valid_fact(&facts[j], i, header->serial)))
            return false;
        seen[n] = true;
    }
    unsigned age = w_intent_age(campaign, sample, lag);
    if (age > WL_LATE || age >= campaign->now)
        return true;
    for (unsigned j = 0; j < header->count; j++) {
        unsigned n = host ? asks[j].seat : facts[j].seat;
        WLEntity *entity = &wl.entry[n];
        if (host)
            wl_hear_need(campaign, entity, wl.map.first + n, &asks[j], header->serial,
                         campaign->now - age);
        else
            wl_hear_fact(campaign, entity, wl.map.first + n, &facts[j], header->serial,
                         campaign->now - age);
    }
    return true;
}

static bool wl_check_due(const Campaign *campaign, unsigned i) {
    const WLEntity *entity = wl_at(i);
    return entity && entity->request.why == WL_REBIND && !entity->request.floor
           && wl_requested(campaign, entity);
}

static unsigned wl_pressure(const Campaign *campaign, unsigned i, unsigned age) {
    const WLEntity *entity = wl_at(i);
    if (!entity || !campaign->host || age < W_PERIOD || w_staged_member(campaign->staged, i))
        return 0;
    const WTrack *track = w_track(i);
    if (track->terminal || track->drains || track->inert)
        return 0;
    bool story = w_recent(campaign->now, entity->interest, WL_QUESTION);
    if (!story && !wl_requested(campaign, entity))
        return 0;
    bool rebind = entity->request.why == WL_REBIND
                  && (!entity->request.floor || w_recent(campaign->now, entity->request.ack, 100));
    unsigned spacing = rebind ? W_PERIOD : story ? (entity->cue == WORLD_RECONCILE ? 45 : 80) : 120;
    if (age < spacing && track->sampled >= entity->urgent && track->sampled >= entity->interest)
        return 0;
    return 7000000u + age + (rebind ? 330 : story ? 280 : 175);
}

static void wl_advertise(const Campaign *campaign) {
    WLList list = {0};
    bool included[OR_SEATS] = {0};
    unsigned start = wl.rotation;
    for (unsigned phase = 0; phase < 3 && list.header.count < WL_BATCH; phase++) {
        for (unsigned j = 0; j < wl.map.count && list.header.count < WL_BATCH; j++) {
            unsigned n = (start + j) % wl.map.count, i = wl.map.first + n;
            WLEntity *entity = &wl.entry[n];
            const WLFact *b = &entity->truth;
            if (!b->life || included[n] || !entity->observed || b->life != w_track(i)->life)
                continue;
            if (b->state != WORLD_ENDED
                && (!w_recent(campaign->now, entity->observed, W_VITAL_MS)
                    || w_track(i)->seen != ws.sweep || !w_track(i)->ref.actor || w_track(i)->inert
                    || w_staged_member(campaign->staged, i)))
                continue;
            const WLRequest *q = &entity->request;
            bool answer = q->why == WL_REBIND && q->floor && b->state == WORLD_ACTIVE
                          && q->life == b->life && q->placement == b->placement
                          && w_recent(campaign->now, q->ack, WL_PROOF)
                          && q->revision == atomic_load(&w_revision);
            if (phase == 0 && !(answer && entity->dirty))
                continue;
            if (phase == 1 && !entity->dirty)
                continue;
            if (phase == 2
                && w_recent(campaign->now, entity->announced,
                            b->state == WORLD_ENDED ? 4 * WL_ROTATE : WL_ROTATE))
                continue;
            WLFact v = *b;
            if (answer) {
                v.echo = q->token;
                v.proof = q->floor;
            }
            list.row[list.header.count++] = v;
            included[n] = true;
        }
    }
    if (!list.header.count || !w_send(campaign, TC_DIRECTORY, &list.header, sizeof(WLFact)))
        return;
    for (unsigned j = 0; j < list.header.count; j++) {
        unsigned n = list.row[j].seat;
        WLEntity *e = wl.entry + n;
        e->announced = campaign->now;
        e->dirty = false;
        wl.rotation = (n + 1) % wl.map.count;
    }
}

static unsigned wl_deficit(const Campaign *campaign, unsigned i, const WLEntity *entity) {
    const WTrack *track = w_track(i);
    const WLFact *b = &entity->truth;
    WorldBody here = wl_body(campaign, i, entity);
    if (here == BODY_MISMATCH || here == BODY_STAGED || w_staged_member(campaign->staged, i))
        return WL_NONE;
    if (b->state == WORLD_ENDED) {
        /* Merely receiving a closing frame isn't local readback: the
           actor may have been absent when the reliable copy arrived.
           Do not let a late defeat seek out a new occupant. */
        return track->bound_to == b->life && entity->paired == b->life && track->last_frame
                       && track->dead_handled != b->life && track->bar_defeat != b->life
                       && track->set_zero != b->life && !track->terminal && !track->inert
                       && track->blocked_life < b->life && here == BODY_PRESENT
                       && track->life == entity->local.generation
                       && entity->local.spawn == b->placement && al_ordinary(wl.map, i)
                       && !w_recent(campaign->now, w_remote(i)->when, W_VITAL_MS)
                       && entity->end_replies < 3
                   ? WL_CLOSING
                   : WL_NONE;
    }
    if (w_recent(campaign->now, entity->interest, WL_QUESTION)
        && (!b->life || !w_recent(campaign->now, entity->observed, W_AUTH_MS)))
        return WL_SCRIPT;
    if (!b->life || b->state == WORLD_TRANSIT
        || (b->state != WORLD_ENDED && !w_recent(campaign->now, entity->heard, 2 * WL_ROTATE))) {
        if ((here == BODY_PRESENT || here == BODY_WAITING || here == BODY_REPLACED)
            && track->pace.at
            && w_distance(track->pace.position, campaign->state->xyz1000) <= AL_NEAR * AL_NEAR)
            return WL_DISCOVER;
        return WL_NONE;
    }
    if (b->state != WORLD_ACTIVE)
        return WL_NONE;
    if (here == BODY_EMPTY || here == BODY_ENDING)
        return WL_ZERO;
    if (here == BODY_REPLACED && track->blocked_life == b->life && entity->paired == b->life
        && track->life && !track->bound_to && entity->local.positive
        && b->placement == entity->local.spawn && !track->ref.ac && al_ordinary(wl.map, i))
        return WL_REBIND;
    if (world_pending(here) || here == BODY_REPLACED || here == BODY_HIDDEN)
        return WL_MISSING;
    if (here == BODY_WAITING || !w_recent(campaign->now, track->authority, W_AUTH_MS)
        || b->life != track->bound_to)
        return WL_REFETCH;
    if (here == BODY_PRESENT && !w_recent(campaign->now, w_remote(i)->when, 35)
        && ct_wanted(campaign, i) > w_remote(i)->frame)
        return WL_REFETCH;
    return WL_NONE;
}

static void wl_ask(const Campaign *campaign) {
    WLQuestions mail = {0};
    unsigned start = wl.question;
    /* First serve positive replacements, then rotate ordinary losses.
       No room scan, engine access, or wake transition on this path. */
    for (unsigned phase = 0; phase < 2 && mail.header.count < WL_NEEDS; phase++) {
        for (unsigned j = 0; j < wl.map.count && mail.header.count < WL_NEEDS; j++) {
            unsigned n = (start + j) % wl.map.count, i = wl.map.first + n;
            if (!w_slots[i])
                continue;
            WLEntity *entity = wl.entry + n;
            WLRequest *q = &entity->request;
            if (!entity->truth.life && !entity->local.generation && !entity->interest)
                continue;
            unsigned why = wl_deficit(campaign, i, entity);
            if (!why && q->why && q->life)
                why = WL_RELEASED;
            if (!why || ((why == WL_REBIND) != (phase == 0)))
                continue;
            const WTrack *track = w_track(i);
            uint32_t token = why == WL_REBIND ? track->life : 0;
            if (why == q->why && token == q->token && q->life == entity->truth.life
                && w_recent(campaign->now, q->sent, why == WL_REBIND ? WL_RETRY : WL_RETRY * 2))
                continue;
            mail.row[mail.header.count++] = (WLNeed){.life = entity->truth.life,
                                                     .token = token,
                                                     .placement = token ? entity->local.spawn : 0,
                                                     .seat = (uint16_t)n,
                                                     .why = (uint8_t)why};
        }
    }
    if (!mail.header.count || !w_send(campaign, TC_RECOVER, &mail.header, sizeof(WLNeed)))
        return;
    for (unsigned j = 0; j < mail.header.count; j++) {
        WLNeed *v = mail.row + j;
        WLEntity *e = &wl.entry[v->seat];
        WLRequest *q = &e->request;
        wl.question = (v->seat + 1) % wl.map.count;
        if (v->why == WL_RELEASED) {
            *q = (WLRequest){0};
            e->urgent = 0;
            continue;
        }
        if (v->why == WL_CLOSING) {
            if (e->end_life != v->life) {
                e->end_life = v->life;
                e->end_replies = 0;
            }
            e->end_replies++;
        }
        if (v->why != q->why || v->token != q->token || v->life != q->life
            || !w_recent(campaign->now, q->at, WL_QUESTION)
            || (q->ack && !w_recent(campaign->now, q->ack, WL_PROOF))
            || q->revision != atomic_load(&w_revision)) {
            *q = (WLRequest){.at = campaign->now,
                             .token = v->token,
                             .life = v->life,
                             .after = e->truth.frame,
                             .why = v->why,
                             .placement = v->placement,
                             .revision = atomic_load(&w_revision)};
            if (campaign->report
                && (!e->diagnostic || !w_recent(campaign->now, e->diagnostic, 4000))) {
                campaign->report("world.request", wl.map.first + v->seat, v->why, v->life);
                e->diagnostic = campaign->now;
            }
        }
        q->sent = campaign->now;
        e->urgent = campaign->now;
        wl.asks++;
    }
}

static void wl_exchange(const Campaign *campaign) {
    if (!wl_can_talk(campaign) || !campaign->engine
        || w_recent(campaign->now, wl.next, WL_BEAT - 1))
        return;
    wl.next = campaign->now;
    if (campaign->host)
        wl_advertise(campaign);
    else
        wl_ask(campaign);
}
#endif
