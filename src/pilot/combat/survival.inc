/* Distinguish a continuing knockout from normal armor and environmental damage. */
static void life_beacon(const Campaign *campaign) {
    CBeacon offer = {.epoch = campaign->epoch,
                     .to = campaign->peer_epoch,
                     .version = CR_VERSION,
                     .seq = life.tx + 1,
                     .attempt = life.attempt,
                     .down = life.down,
                     .observed = cr_seen(&life, campaign)};
    if (!offer.seq)
        offer.seq = 1;
    bool changed =
        offer.down != life.beacon.down || offer.observed != life.beacon.observed || !life.tx;
    if (changed || !cr_fresh(campaign->now, life.last_beacon, 145)) {
        if (campaign->send(CP_RECOVERY, &offer, sizeof(offer), changed)) {
            life.beacon = offer;
            life.tx = offer.seq;
            life.last_beacon = campaign->now;
        }
    }
}

static void team(const Campaign *campaign) {
    life_beacon(campaign);
    if (!cr_fresh(campaign->now, life.last_impact, 95)) {
        CImpulse p = {
            .epoch = campaign->epoch, .to = campaign->peer_epoch, .seq = life.impact_id + 1};
        if (world_impact(campaign, false, &p.gauge)
            && campaign->send(CP_VITALS, &p, sizeof(p), false))
            life.impact_id = p.seq;
        life.last_impact = campaign->now;
    }
}

/* A lethal hit is latched by the damage callback. A partner loading
   another map between that hit and this step must not erase the latch. */
static void observe_knockout(Campaign *campaign, const CRPilot *me) {
    uint64_t trace = atomic_load(&knocked);
    if (life.down || !(trace & CR_KNOCKED) || trace >> 4 != stamp)
        return;
    /* The damage callback, not a subsequent AP poll, proved the hit
       lethal and read the floor back at one AP on this generation. A
       same-frame supply heal is not a resurrection. Never override an
       actual stock death or a practice round's own return condition. */
    if (me->vital.current <= 0 || (campaign->mission == 9100 && me->vital.current != 1)) {
        next_pilot_life();
        return;
    }
    life.down = true;
    life.confirmed_at = 0;
    life.checkpoint = 0;
    life.rally_since = life.rally_check = 0;
    life.rally_notified = false;
    if (!++life.attempt)
        ++life.attempt;
    if (campaign->mission == 9100) {
        life.practice_return = campaign->now + 3000;
        campaign->notice("Round complete. AC reboot in 3 seconds.", 2800);
    } /* Campaign notification is one short HUD edge; details stay in F2. */
    campaign->report("pilot.down", life.attempt, atomic_load(&saved), campaign->mission);
    if ((trace & 7) && (trace & 7) <= 5)
        campaign->report("pilot.down-route", life.attempt, trace & 7, campaign->mission);
    report_ko(campaign);
}

/* Both scripts can reach the checkpoint before the two local actors
   are back in the same cell. That alone is never a placement receipt.
   If the gap persists, tell the disabled pilot how to regroup rather
   than leaving them waiting or ordering a restart without permission. */
static void separated_rally(const Campaign *campaign) {
    if (life.rally_notified || cr_fresh(campaign->now, life.rally_check, 120))
        return;
    if (!cr_fresh(campaign->now, life.rally_check, CR_LIVE))
        life.rally_since = 0;
    life.rally_check = campaign->now;
    uint16_t marker = campaign->linked ? story_recovery(campaign) : 0;
    if (!marker) {
        life.rally_since = 0;
        return;
    }
    if (!life.rally_since || marker != life.rally_marker) {
        life.rally_since = campaign->now;
        life.rally_marker = marker;
    } else if (campaign->now - life.rally_since >= 4000) {
        life.rally_notified = true;
        campaign->report("pilot.rally-wait", campaign->mission, marker, life.attempt);
        campaign->notice("Wingmate reached a checkpoint. Waiting for their AC to load nearby.",
                         5200);
    }
}

/* A catapult, stream gap, or partner's native restart can retire the
   *rendered* wing for seconds. Keep the same local disabled pilot's
   neutral controls and AI exclusion. A living survivor keeps the normal
   KO path only with a fresh, attempt-qualified spectator witness. Never
   infer a checkpoint or award AP without a fresh living partner. */
static bool sustain_local(Campaign *campaign) {
    CRPair copy = local_ko, *v = &copy;
    CRPilot *me = &v->ac[0];
    if (!stamp || v->stamp != stamp || !v->campaign || !campaign->room || !campaign->epoch
        || !campaign->world || campaign->mission <= 0 || campaign->mission == 9100 || campaign->duel
        || campaign->action == CAMPAIGN_LEAVE || !campaign->self || campaign->image != v->image
        || campaign->read != v->read || campaign->self->world != v->world
        || campaign->self->manager != v->manager)
        return false;
    bool survivor = !life.down && campaign->linked && story_spectator_witness(campaign);
    if ((!life.down && !survivor && knockout_id() != stamp) || campaign->self->actor != me->actor
        || !current(v, me)
        || !vital_read(campaign->image, campaign->read, me->actor, AC6_PLAYER_TYPE, &me->vital)
        || me->vital.current <= 0)
        return false;
    observe_knockout(campaign, me);
    if (!life.down && !survivor)
        return false;
    campaign->down = v->down = life.down;
    if (life.down)
        campaign->held_life = stamp;
    if (life.down)
        separated_rally(campaign);
    /* Keep the spectator heartbeat independent of the borrowed body. Missing AP on the replica says
     * nothing about our own knockout. A single-seat heartbeat must not include partner receipts,
     * positions or checkpoints. */
    if (life.down && life.ready && life.attempt && !campaign->peer_down && campaign->linked
        && campaign->send && campaign->synced && campaign->pin && campaign->guest
        && campaign->watch_contact && campaign->scene && campaign->scene == campaign->peer_scene
        && player_linked() && cr_fresh(campaign->now, life.last_seen, CR_LIVE)
        && (life.latest.flags & CP_VISITOR) && !(life.latest.flags & CP_DOWN))
        life_beacon(campaign);
    if (survivor) {
        campaign->owner_ap = PILOT_POSITIVE;
        campaign->peer_down = true;
        CRPilot wing = {0};
        if (campaign->guest && campaign->pin && campaign->guest->actor != me->actor
            && pilot(campaign, &wing, true) && current(v, &wing)) {
            v->ac[1] = wing;
            v->partner_down = true;
        }
    }
    v->until = campaign->now + CR_LEASE;
    publish(v);
    return true;
}

/* A native result can arrive without an observed co-op KO. In that case
   an unreadable pilot must never masquerade as zero AP. Use the previous
   good engine sample and a fully validated local zero on the same actor.
   This never changes AP or sends a number to the peer. Alone it cannot
   establish a loss: that requires the same mission's native result. */
static struct {
    uint64_t generation, peer, when, handle;
    uintptr_t actor, data;
    int32_t mission, maximum, positive;
} ap_sample;

/* Fall penalties can bypass the ordinary hit path. A matching fall record and an independent AP
 * loss are both required to classify a terminal fall. */
static bool terminal_fall(const CRPair *v, const CRPilot *p, int32_t before) {
    TandemRead read = v->read;
    uintptr_t owner;
    uint8_t flags[5], again[5];
    int32_t hp;
    return before > 0 && GET(p->modules, 0x70, owner) && equal(read, owner, 0, v->image + 0x3817850)
           && equal(read, owner, 8, p->actor) && GET(owner, 0x12, flags) && !flags[0]
           && flags[1] == 1 && !flags[2] && flags[3] == 1 && !flags[4] && GET(owner, 0x18, hp)
           && hp == before && GET(owner, 0x12, again) && !memcmp(flags, again, sizeof flags)
           && equal(read, owner, 8, p->actor) && equal(read, p->modules, 0x70, owner)
           && GET(p->data, 0x278, hp) && !hp && current(v, p);
}

static void report_zero(Campaign *campaign, const CRPair *v) {
    const CRPilot *p = v->ac;
    if (!ap_sample.when)
        return;
    uint64_t when = ap_sample.when;
    ap_sample.when = 0;
    if (!life.ready || life.down || ap_sample.generation != stamp
        || ap_sample.peer != campaign->peer_epoch || ap_sample.mission != campaign->mission
        || !cr_fresh(campaign->now, when, 600) || p->vital.current || p->vital.maximum <= 0
        || p->vital.maximum != ap_sample.maximum || p->actor != ap_sample.actor
        || p->handle != ap_sample.handle || p->data != ap_sample.data || !current(v, p))
        return;
    Vital reread;
    if (vital_read(campaign->image, campaign->read, p->actor, AC6_PLAYER_TYPE, &reread)
        && !reread.current && reread.maximum == ap_sample.maximum && current(v, p)) {
        if (v->stamp == stamp && knockout_id() != stamp && ap_sample.positive > 0
            && campaign->engine && campaign->world && campaign->linked && !campaign->duel
            && campaign->mission != 9100)
            campaign->owner_ap = PILOT_ZERO_EDGE;
        if (campaign->report)
            campaign->report("pilot.zero-sample", ap_sample.positive, campaign->now - when,
                             campaign->mission);
        if (campaign->report && terminal_fall(v, p, ap_sample.positive))
            campaign->report("pilot.fall-edge", ap_sample.positive, campaign->now - when,
                             campaign->mission);
    }
}
