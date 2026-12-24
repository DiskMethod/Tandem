#ifndef TANDEM_STORY_SCORE_TICK_H
#define TANDEM_STORY_SCORE_TICK_H

/* A sidecar, never an extension of the already full StoryFrame. All
   forwarded observations are distinct from permissions. These functions
   run under the serialized campaign lock, not in a condition callback. */
static bool sc_valid(const Area *area, bool host, const ScoreRow *v) {
    if (v->reserved[0] || v->reserved[1] || v->reserved[2])
        return false;
    if (!area || !v->life || !v->frame || v->seen < v->frame || !v->cycle
        || !world_phase_shape(v->phase, v->fields))
        return false;
    if (v->kind == SC_ORDER) {
        const WaveSpan *s = wave_span(area);
        if (v->cycle != 1 || !s || v->site >= s->length || (!host && v->phase))
            return false;
        return sc_order(wave_rules + wave_arms[s->base + v->site].rule);
    }
    if (!host)
        return false;
    if (v->kind == SC_PHASE)
        return v->site < area->n_input && ep_rule(sensors + area->input + v->site);
    const MomentSpan *s = moment_span(area);
    if (v->cycle != 1 || v->site >= s->count)
        return false;
    const MomentRule *rule = moments + s->first + v->site;
    if (v->kind == SC_EFFECT)
        return sc_effect(rule);
    return (v->kind == SC_CROSS || v->kind == SC_ABOVE) && ed_level(rule);
}

static bool sc_receive(const Campaign *campaign, const void *data, size_t n) {
    if (!data || !campaign || n < offsetof(ScorePacket, row) || n > sizeof(ScorePacket))
        return false;
    ScorePacket p = {0};
    memcpy(&p, data, n);
    const Area *area = story_map(p.mission);
    if (!area || p.table != STORY_SCHEMA || p.version != STORY_VERSION || !p.sequence || !p.room
        || p.room != campaign->room || !p.host || !p.wing || !p.ticket || !p.scene || !p.count
        || !p.stamp || p.count > SC_ROWS
        || n != offsetof(ScorePacket, row) + sizeof(ScoreRow) * p.count)
        return false;
    bool used[SC_SITES] = {0};
    for (unsigned j = 0; j < p.count; j++) {
        const ScoreRow *r = p.row + j;
        if (!sc_valid(area, !campaign->host, r))
            return false;
        unsigned slot = sc_slot(r->kind, r->site);
        if (used[slot])
            return false;
        used[slot] = true;
    }
    if (!campaign->step || !ed_live(campaign) || p.mission != campaign->mission
        || p.ticket != story.me.duo.ticket
        || p.host != (campaign->host ? campaign->epoch : campaign->peer_epoch)
        || p.wing != (campaign->host ? campaign->peer_epoch : campaign->epoch)
        || p.scene != campaign->scene || bridge_area(story.input.token) != area)
        return true;
    ScoreBook *b = &story.input.score;
    uint64_t at = ed_observed_at(campaign, p.stamp, SC_FRESH);
    if (p.sequence <= b->received || p.stamp <= b->source || !at)
        return true;
    b->received = p.sequence;
    b->source = p.stamp;
    for (unsigned j = 0; j < p.count; j++) {
        const ScoreRow *r = p.row + j;
        ScoreReceipt *old = b->peer + sc_slot(r->kind, r->site);
        if (old->at
            && (old->value.cycle > r->cycle || old->value.life > r->life
                || (old->value.life == r->life && old->value.seen > r->seen)))
            continue;
        uint32_t paired = 0;
        if (sc_match(&old->value, r) && old->stamp < p.stamp && p.stamp - old->stamp <= SC_FRESH
            && recent(campaign->now, old->at, SC_FRESH))
            paired = old->paired ? old->paired : (r->seen > old->value.seen ? r->seen : 0);
        *old = (ScoreReceipt){.value = *r, .at = at, .stamp = p.stamp, .paired = paired};
    }
    return true;
}

static void sc_reset(void) {
    ScoreBook *b = &story.input.score;
    /* Preserve receive high-water marks through a pause. A replayed
       pre-pause sample must not become the first post-pause poll. */
    memset(b->peer, 0, sizeof b->peer);
    memset(b->offer, 0, sizeof b->offer);
    memset(b->crossing, 0, sizeof b->crossing);
    memset(b->wait, 0, sizeof b->wait);
    b->valid = 0;
    b->turn = 0;
}

static void sc_offer(const Campaign *campaign, unsigned kind, unsigned i, unsigned cycle,
                     uint16_t entity, const WorldStep *v) {
    if (!v->life || !v->frame || !v->incarnation || !v->ap || v->ap > v->maximum)
        return;
    ScoreBook *b = &story.input.score;
    ScorePost *p = b->offer + sc_slot(kind, i);
    ScoreRow *r = &p->value;
    /* Freeze the cause at its original cut. Refresh the evidence, not
       the target. A slower receiver is not made to chase a moving bar. */
    if (r->kind != kind || r->life != v->life || p->body != v->incarnation || r->cycle != cycle
        || !recent(campaign->now, p->at, SC_FRESH)) {
        *p = (ScorePost){.body = v->incarnation, .entity = entity, .placement = v->placement};
        /* A guest may acknowledge the host frame it actually applied.
           Its latest gauge heartbeat is not a new host phase boundary. */
        *r = (ScoreRow){.kind = (uint8_t)kind,
                        .site = (uint16_t)i,
                        .cycle = (uint8_t)cycle,
                        .life = v->life,
                        .frame = v->frame,
                        .phase = campaign->host ? v->phase : 0,
                        .fields = campaign->host ? v->fields : 0};
        /* An effect or AI change can occur between full actor samples.
           Don't introduce a script event to the guest on the authority
           of the last frame BEFORE that event. */
        if (campaign->host && kind >= SC_EFFECT && v->observed_ms < campaign->now) {
            p->after = campaign->now;
            if (campaign->interest)
                campaign->interest(campaign, entity, v->placement, WORLD_ACTIVATION);
        }
    }
    if (v->frame >= r->seen) {
        r->seen = v->frame;
        p->at = b->valid = campaign->now;
    }
}

static void sc_publish(const Campaign *campaign) {
    ScoreBook *b = &story.input.score;
    if (!campaign->step || !campaign->engine || !campaign->send || !ed_live(campaign)
        || b->sent == UINT32_MAX || recent(campaign->now, b->turn, SC_SEND)
        || !recent(campaign->now, b->valid, SC_HOLD))
        return;
    ScorePacket p = {.room = campaign->room,
                     .ticket = story.me.duo.ticket,
                     .stamp = campaign->now,
                     .host = campaign->host ? campaign->epoch : campaign->peer_epoch,
                     .wing = campaign->host ? campaign->peer_epoch : campaign->epoch,
                     .scene = campaign->scene,
                     .table = STORY_SCHEMA,
                     .sequence = b->sent + 1,
                     .mission = (uint16_t)campaign->mission,
                     .version = STORY_VERSION};
    const Area *area = bridge_area(story.input.token);
    unsigned slots[SC_ROWS], start = b->cursor;
    for (unsigned q = 0; q < SC_SITES && p.count < SC_ROWS; q++) {
        unsigned n = (start + q) % SC_SITES;
        ScorePost *offer = b->offer + n;
        if (!recent(campaign->now, offer->at, SC_HOLD)
            || (offer->sent >= offer->at && (offer->value.kind != SC_PHASE || offer->copies >= 2))
            || !sc_valid(area, campaign->host, &offer->value))
            continue;
        if (offer->after) {
            WorldStep v;
            if (!campaign->step(campaign, offer->entity, offer->placement, &v)
                || v.life != offer->value.life || v.incarnation != offer->body
                || v.observed_ms < offer->after)
                continue;
            offer->value.frame = offer->value.seen = v.frame;
            offer->value.phase = v.phase;
            offer->value.fields = v.fields;
            offer->after = 0;
        }
        p.row[p.count] = offer->value;
        slots[p.count++] = n;
        b->cursor = (n + 1) % SC_SITES;
    }
    b->turn = campaign->now;
    if (!p.count)
        return;
    if (campaign->send(SC_PACKET, &p, offsetof(ScorePacket, row) + p.count * sizeof(ScoreRow),
                       false)) {
        ++b->sent;
        for (unsigned k = 0; k < p.count; k++) {
            ScorePost *sent = b->offer + slots[k];
            sent->sent = campaign->now;
            sent->copies++;
        }
    }
}

static void sc_report(const Campaign *campaign) {
    ScoreBook *b = &story.input.score;
    if (!campaign->report || recent(campaign->now, b->diagnostic, 3900))
        return;
    b->diagnostic = campaign->now;
    if (b->delayed || b->passes || b->missed || b->waves || b->eligible) {
        trace(campaign, "clock.script", b->delayed, b->passes, b->missed);
        trace(campaign, "clock.links", b->eligible, b->waves, b->sent);
        b->delayed = b->passes = b->missed = b->waves = b->eligible = 0;
    }
}

/* A phase pulse belongs to a specific actor lifetime, not just an ordinal. Leave native behavior
 * alone when a transition cannot be observed. Never apply a pulse to a successor. */
static bool sc_phase(const Campaign *campaign, const InputRule *rule, unsigned i, unsigned n,
                     uint32_t life) {
    if (!campaign->step || !ed_live(campaign))
        return true;
    ScoreBook *b = &story.input.score;
    WorldStep v;
    bool known =
        life && campaign->step(campaign, (uint16_t)rule->object, UINT16_MAX, &v) && v.life == life;
    if (campaign->host) {
        if (known) {
            sc_offer(campaign, SC_PHASE, i, n, (uint16_t)rule->object, &v);
            ++b->eligible;
        }
        return true;
    }
    if (b->wait[i].n != n) {
        b->wait[i].n = (uint8_t)n;
        b->wait[i].since = campaign->now;
    }
    const ScoreReceipt *receipt = b->peer + sc_slot(SC_PHASE, i);
    const ScoreRow *source = &receipt->value;
    if (source->kind == SC_PHASE && source->cycle == n) {
        if (life && source->life != life)
            return false;
        if (known && recent(campaign->now, receipt->at, SC_FRESH) && sc_covers(&v, source)) {
            ++b->passes;
            return true;
        }
        if (campaign->interest)
            campaign->interest(campaign, (uint16_t)rule->object, UINT16_MAX, WORLD_RECONCILE);
        if (recent(campaign->now, b->wait[i].since, SC_FRESH * 2)) {
            ++b->delayed;
            return false;
        }
    } else if (recent(campaign->now, b->wait[i].since, SC_HOLD)) {
        ++b->delayed;
        return false;
    }
    /* Delivery of the optional receipt cannot be a liveness requirement.
       After a short gap fall back to the existing native proof and cycle
       checks. This path does not by itself satisfy any test. */
    ++b->missed;
    return true;
}

/* Corrective re-issues, never original wave execution. Both games have
   their own local authored order, plus a dated observation of a match.
   A previous match from the same slot on an earlier life is not enough. */
static bool sc_wave_retry(const Campaign *campaign, const WaveRule *r, const WaveArm *arm,
                          unsigned i) {
    if (!campaign->step || !sc_order(r))
        return true;
    if (!ed_live(campaign))
        return false;
    ScoreBook *b = &story.input.score;
    const ScoreReceipt *x = b->peer + sc_slot(SC_ORDER, i);
    WorldStep v;
    if (x->value.kind == SC_ORDER && recent(campaign->now, x->at, SC_FRESH)
        && campaign->step(campaign, r->subject, arm->placement, &v) && sc_covers(&v, &x->value)) {
        ++b->waves;
        return true;
    }
    ++b->delayed;
    if (campaign->interest)
        campaign->interest(campaign, r->subject, arm->placement, WORLD_RECONCILE);
    return false;
}

static void sc_wave_match(const Campaign *campaign, const WaveRule *r, const WaveArm *arm,
                          unsigned i) {
    if (!campaign->step || !sc_order(r) || !ed_live(campaign))
        return;
    WorldStep v;
    if (campaign->step(campaign, r->subject, arm->placement, &v))
        sc_offer(campaign, SC_ORDER, i, 1, r->subject, &v);
    else if (campaign->interest)
        campaign->interest(campaign, r->subject, arm->placement, WORLD_RECONCILE);
}
#endif
