/* Publish the downed state only within the current mission attempt. */
static void scope(const Campaign *campaign) {
    if (life.room == campaign->room && life.epoch == campaign->epoch
        && life.peer == campaign->peer_epoch)
        return;
    drop_defeat();
    unbind();
    /* A partner using AC6's retry menu changes their epoch first.
       That retires our peer receipts, not our pilot. Only a local
       teardown/load or leaving this pairing can clear our knockout. */
    bool local = campaign->room && campaign->epoch && (campaign->world || campaign->mission > 0)
                 && life.room == campaign->room && life.epoch == campaign->epoch;
    life = (CLife){.room = campaign->room,
                   .epoch = campaign->epoch,
                   .peer = campaign->peer_epoch,
                   .down = local && life.down,
                   .attempt = local ? life.attempt : 0,
                   .practice_return = local ? life.practice_return : 0};
    if (!local) {
        local_ko = (CRPair){0};
        next_pilot_life();
    }
}

void recovery_peer(const CPose *pose, uint64_t now) {
    if (pose && cp_valid(pose)) {
        life.latest = *pose;
        life.last_seen = now;
    }
}

bool recovery_receive(const Campaign *campaign, uint16_t kind, const void *data, size_t n) {
    if (!campaign->room || !campaign->linked || !data)
        return false;
    scope(campaign);
    if (kind == CP_RECOVERY) {
        if (n != sizeof(CBeacon))
            return false;
        CBeacon p;
        memcpy(&p, data, n);
        if (p.epoch != campaign->peer_epoch || p.to != campaign->epoch || !cr_valid(&p))
            return false;
        if (p.seq <= life.remote.seq)
            return true;
        life.remote = p;
        life.last_notice = campaign->now;
        return true;
    }
    if (kind == CP_VITALS) {
        if (n != sizeof(CImpulse))
            return false;
        CImpulse p;
        memcpy(&p, data, n);
        if (p.epoch != campaign->peer_epoch || p.to != campaign->epoch || !p.seq || p.pad
            || p.reserved || !world_valid_impact(&p.gauge))
            return false;
        if (p.seq <= life.impulse.seq)
            return true;
        life.impulse = p;
        life.impulse_time = campaign->now;
        return true;
    }
    return false;
}

bool recovery_down(void) {
    return life.down;
}

/* A co-op KO retained the last AP of an actual lethal debit so AC6
   could keep the survivor playing. Only the *owner* can finish that
   debit after the team falls. Neither a remote AP nor a 1 AP poll is
   evidence of a lethal hit. Never bypass the stock setter's protection
   or call its death handlers, menu, checkpoint or result commands. */
static int settle_owned(const Campaign *campaign, bool apply, uint64_t held) {
    CRPair v;
    if (!campaign || !loaded || !campaign->engine || !campaign->world || !campaign->linked
        || !campaign->self || !campaign->down || !campaign->room || campaign->mission <= 0
        || campaign->mission == 9100 || campaign->duel
        || campaign->peer_mission != campaign->mission || !life.ready || !life.down || !life.attempt
        || life.epoch != campaign->epoch || life.peer != campaign->peer_epoch
        || life.room != campaign->room || !stamp || stamp == settled || knockout_id() != stamp
        || !api.ap || !take(&v) || v.stamp != stamp || !v.campaign || !v.down ||
        /* A valid partner seat must agree. Across cells sustain_local
           validates only our owner. In that case the paired story KO
           receipts, not an absent render pose, are authoritative. */
        (held ? (held != stamp || held != campaign->held_life || !apply)
              : (v.ac[1].actor && (!v.partner_down || !campaign->peer_down)))
        || campaign->image != v.image || campaign->self->actor != v.ac[0].actor
        || campaign->self->manager != v.manager || campaign->self->world != v.world
        || !current(&v, v.ac))
        return 0;
    TandemRead read = campaign->read;
    Vital live;
    uint8_t policy;
    const CRPilot *p = v.ac;
    if (!vital_read(campaign->image, read, p->actor, AC6_PLAYER_TYPE, &live) || live.current != 1
        || live.maximum != p->vital.maximum || !GET(p->data, 0x384, policy) || (policy & 0x1f)
        || assembly_protected(campaign->image, read, p->actor) || !current(&v, p))
        return 0;
    if (!apply)
        return 1;
    settled = stamp;
    api.ap(p->data, 0, 0);
    int hp = current(&v, p) && vital_read(campaign->image, read, p->actor, AC6_PLAYER_TYPE, &live)
                 ? live.current
                 : -1;
    if (campaign->report)
        campaign->report("pilot.settled", campaign->mission, life.attempt, hp);
    if (!hp) {
        start_defeat(campaign, &v);
        unbind();
    }
    return hp == 0 ? 1 : -1;
}

int recovery_settle(const Campaign *campaign, bool apply) {
    return settle_owned(campaign, apply, 0);
}

int recovery_finish_down(const Campaign *campaign, uint64_t held) {
    /* The survivor reached native zero, so their seat will not advertise
       a retained KO. The story coordinator must instead match the exact
       local life which was already disabled when AC6 observed the loss. */
    return held ? settle_owned(campaign, true, held) : 0;
}

uint32_t recovery_spectator_id(const Campaign *campaign) {
    /* The owner issues a different KO number even when rescue does not
       replace either actor or change the current mission generation. */
    if (!campaign || !campaign->linked || !campaign->world || !campaign->room
        || life.room != campaign->room || life.epoch != campaign->epoch
        || life.peer != campaign->peer_epoch || campaign->down != life.down
        || campaign->down == campaign->peer_down)
        return 0;
    if (life.down)
        return life.attempt;
    return cr_seen(&life, campaign);
}

uint32_t recovery_watching(const Campaign *campaign) {
    if (!campaign || !campaign->down || !campaign->guest || !campaign->self
        || campaign->held_life != stamp || !stamp || settled == stamp || !life.ready
        || life.checkpoint || !life.attempt || life.remote.observed != life.attempt
        || life.remote.down || !life.latest.hp || !(life.latest.flags & CP_VISITOR)
        || (life.latest.flags & (CP_DOWN | CP_PAUSED))
        || !cr_fresh(campaign->now, life.last_notice, CR_LIVE)
        || !cr_fresh(campaign->now, life.last_seen, CR_LIVE) || !lease_filter())
        return 0;
    CRPair pair;
    uintptr_t subject;
    if (!take(&pair) || pair.stamp != stamp || !pair.campaign || !pair.down || pair.partner_down
        || pair.ac[0].actor != campaign->self->actor || pair.ac[1].actor != campaign->guest->actor
        || pair.ac[1].handle != campaign->guest->handle || campaign->now >= pair.until
        || !current(&pair, &pair.ac[0]) || !current(&pair, &pair.ac[1])
        || !crv_shot(&pair, &subject) || subject != campaign->guest->actor)
        return 0;
    return recovery_spectator_id(campaign);
}

bool recovery_gauge(uint64_t now, unsigned *ap, unsigned *maximum, unsigned *acs) {
    if (!cr_fresh(now, life.last_seen, 850) || !life.latest.capacity)
        return false;
    *ap = life.latest.hp;
    *maximum = life.latest.capacity;
    *acs = cr_fresh(now, life.impulse_time, 850) ? life.impulse.gauge.total : 0;
    return true;
}

void recovery_vitals(const Campaign *campaign, CPose *pose) {
    Vital v;
    if (vital_read(campaign->image, campaign->read, campaign->self->actor, AC6_PLAYER_TYPE, &v)) {
        pose->hp = (uint32_t)v.current;
        pose->capacity = (uint32_t)v.maximum;
    }
    if (life.down) {
        pose->flags |= CP_DOWN;
        pose->hp = pose->capacity ? 1 : 0;
    }
}
