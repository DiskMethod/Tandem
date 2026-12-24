#ifndef TANDEM_STATION_INTEREST_RECEIVER_H
#define TANDEM_STATION_INTEREST_RECEIVER_H

/* One temporary scheduling bit MAY be requested for this same actor
   if both games independently recognize the placement, its original
   layer, current incarnation and the other pilot's nearby active body.
   No inverse operation on presentation, health, gates, or mission state. */
static inline bool al_close_point(const Campaign *campaign, const ALNote *p, const float point[4]) {
    double difference = 0, range2 = 0;
    for (unsigned k = 0; k < 3; k++) {
        double observed = campaign->center[k] + p->point[k] * .001;
        double d = observed - point[k], e = observed - campaign->peer_xyz[k] * .001;
        difference += d * d;
        range2 += e * e;
    }
    return difference <= 110. * 110. && range2 <= AL_FAR * AL_FAR
           && w_distance(point, campaign->peer_xyz) <= AL_FAR * AL_FAR;
}

static inline bool al_holds(const Campaign *campaign, unsigned n, const ODResident *resident) {
    if (!al_fresh(campaign, n, resident->ticket.life != 0))
        return false;
    const ALDemand *d = al.peer + n;
    if (resident->ticket.life && !al_same(&resident->ticket, &d->note))
        return false;
    /* A newer host incarnation or any explicit retirement of that life
       takes precedence, even if a note arrived on another channel. */
    if (!campaign->host) {
        const WLEntity *entity = wl_at(od.map.first + n);
        if (entity
            && (entity->truth.life > d->note.life
                || (entity->truth.life == d->note.life
                    && (entity->truth.state != WORLD_ACTIVE
                        || entity->truth.placement != d->note.placement))))
            return false;
        const WFrame *frame = &w_remote(od.map.first + n)->latest;
        if (frame->lifetime > d->note.life
            || (frame->lifetime == d->note.life
                && (!(frame->flags & W_ACTIVE)
                    || (frame->flags & (W_HIDDEN | W_DEFEAT | W_SETTLING | W_DRAINED))
                    || !frame->health || frame->placement != d->note.placement)))
            return false;
    }
    return true;
}

static bool af_resident(const Campaign *campaign, unsigned i, const WTrack *track) {
    int n = or_seat(od.map, i);
    if (n < 0 || !al_ordinary(od.map, i))
        return false;
    const ODResident *resident = od_zone + n;
    if (!resident->delivered || !w_same_ref(&track->ref, &resident->r) || campaign->peer_down
        || !w_recent(campaign->now, resident->seen, 450))
        return false;
    if (resident->ticket.life)
        return resident->layer.active && al_holds(campaign, n, resident);
    return resident->radius > 0;
}

static inline bool al_space(void) {
    unsigned live = 0;
    for (unsigned n = 0; n < od.map.count; n++)
        if (od_zone[n].ticket.life)
            live++;
    return live < AL_LIMIT;
}

static inline unsigned al_end(ODResident *resident, TandemRead read) {
    unsigned outcome = al_return(read, &resident->layer);
    if (outcome == AL_RESTORED || outcome == AL_NATIVE)
        al.released++;
    else if (outcome)
        al.changes++;
    return outcome;
}

static inline bool al_shape(TandemRead read, const WRef *actor_ref, const ALNote *need) {
    uint16_t bits[2];
    if (!GET(actor_ref->actor, 0x4510, bits))
        return false;
    return need->placement == ((bits[0] & 255u) << 1 | ((bits[1] & 15u) << 9));
}

static inline bool al_needs_hold(const ALProof *p, const ODResident *resident, unsigned mask) {
    const ALMask *where = resident->layer.active ? &resident->layer.before : &p->actor.area;
    if (!al_count(where) || al_stamp(where) != mask || al_count(&p->local.area) != 1
        || al_overlap(where, &p->local.area))
        return false;
    if (!resident->ticket.life)
        return true;
    const ALMask *expected = resident->layer.active ? &resident->layer.held : where;
    return !memcmp(&p->actor.area, expected, sizeof *expected)
           && !memcmp(&resident->local_area, &p->local.area, sizeof resident->local_area);
}

static unsigned al_visit(const Campaign *campaign, unsigned n, const WArea *area, const WSlot *seat,
                         const WRef *actor_ref, ODResident *resident, const float point[4],
                         uint32_t allow, uint32_t deny, ODGap home, ODRange range) {
    unsigned i = od.map.first + n;
    bool first = !resident->ticket.life;
    if (!al_holds(campaign, n, resident)
        || (first && (!al_space() || w_recent(campaign->now, al.blocked[n], AL_COLD)))
        || !al_ordinary(od.map, i) || w_staged_member(campaign->staged, i) || !w_session(campaign)
        || !w_anchors(campaign))
        return 30;
    const ALNote *need = &al.peer[n].note;
    TandemRead read = campaign->read;
    ALProof p;
    uint8_t script;
    if (!al_close_point(campaign, need, point) || !al_shape(read, actor_ref, need)
        || !GET(actor_ref->policy, 0x28, script) || (script & 1)
        || !w_hostile(read, campaign->self->actor, actor_ref->actor)
        || !al_read(campaign, &ws.index, area, actor_ref, &p)
        || !al_needs_hold(&p, resident, need->shape))
        return 31;
    if (resident->layer.active) {
        if (!w_same_ref(actor_ref, &resident->layer.r) || (deny & ~9u)
            || (deny == 9 && !w_recent(campaign->now, resident->issued, 450))
            || (!resident->delivered && !w_recent(campaign->now, resident->issued, 1450)))
            return 32;
        if (seat->status == 4 && !resident->delivered) {
            uint8_t ready;
            if (!GET(actor_ref->actor, 0x369, ready) || !(ready & 1))
                return 0;
            resident->delivered = campaign->now;
            al.ready++;
            if (campaign->report)
                campaign->report("al.ready", i, campaign->now - resident->issued, need->life);
        }
        resident->seen = campaign->now;
        return 0;
    }
    if (seat->status || seat->want
        || !((deny == 13 && allow == 498) || (deny == 9 && allow == 502)))
        return 33;
    if (first) {
        resident->r = *actor_ref;
        resident->ticket = *need;
        resident->local_area = p.local.area;
        resident->seen = resident->prior = campaign->now;
        return 0;
    }
    if (!resident->prior || !w_recent(campaign->now, resident->prior, 1200)
        || !w_recent(campaign->now, resident->seen, 450))
        return 34;
    resident->seen = campaign->now;
    if (campaign->now - resident->prior < 75 || !al_due(campaign, n))
        return 0;
    if (deny == 13) {
        /* Let the original loader satisfy the distance predicate FIRST.
           It must confirm that only the observed layer veto remains. */
        if (resident->radius)
            return 0;
        if (od_inside(range, home, false) || !od_radius_owned(read, actor_ref, 0)
            || !w_area_same(campaign->image, read, &ws.index, area))
            return 35;
        double distance = sqrt(fmax(home.xz, home.y));
        float request = (float)(ceil((distance + 180.) / 100.) * 100.);
        WSlot check;
        if (!(request >= 10 && request <= 18500.f) || !GET(actor_ref->slot, 0, check)
            || memcmp(&check, seat, sizeof check) || !w_keep(actor_ref, read)
            || !oz_set(actor_ref->actor, request))
            return 36;
        resident->radius = request;
        resident->started = campaign->now;
        if (!od_radius_owned(read, actor_ref, request))
            return 37;
        if (campaign->report)
            campaign->report("al.range", i, (int)request, need->life);
        return 0;
    }
    if (!resident->radius && !od_inside(range, home, false))
        return 38;
    if (!al_request(campaign, &ws.index, area, actor_ref, resident->radius, &p, &resident->layer))
        return 39;
    resident->issued = campaign->now;
    al.granted++;
    if (campaign->report)
        campaign->report("al.demand", i, need->life, resident->radius != 0);
    return 0;
}
#endif
