#ifndef TANDEM_DEFEAT_CONTROL_H
#define TANDEM_DEFEAT_CONTROL_H

/* A zero-AP AC is already in the game's loss flow. Release combat
   ownership immediately. The original pilot controller can still
   process input before the native results menu takes over. Only that
   exact controller gets the old neutral branch. No key, UI, camera,
   AP, target lease or guest object is owned by this channel. */
typedef struct {
    CRPair body;
    int32_t mission;
    uint64_t room, local, other;
    unsigned attempt;
} DefeatInput;

static DefeatInput defeat_input;
static atomic_uint defeat_ticks;

static void drop_defeat(void) {
    if (!defeat_input.body.stamp)
        return;
    atomic_fetch_and_explicit(&control_ticket.ticket, ~UINT64_C(3), memory_order_release);
    defeat_input = (DefeatInput){0};
}

static void start_defeat(const Campaign *campaign, const CRPair *v) {
    defeat_input = (DefeatInput){
        *v, campaign->mission, campaign->room, campaign->epoch, campaign->peer_epoch, life.attempt};
    CRPair *b = &defeat_input.body;
    b->ac[1] = (CRPilot){0};
    b->partner_down = b->campaign = b->rivals = false;
    b->until = campaign->now + CR_LEASE;
    write_channel(&control_ticket, b);
}

static void renew_defeat(const Campaign *campaign) {
    static uint64_t reported;
    if (!reported || campaign->now < reported || campaign->now - reported >= 500
        || !defeat_input.body.stamp) {
        unsigned turns = atomic_exchange(&defeat_ticks, 0);
        if (turns && campaign->report)
            campaign->report("pilot.defeat-idle", campaign->mission, life.attempt, turns);
        reported = campaign->now;
    }
    CRPair *b = &defeat_input.body;
    if (!b->stamp)
        return;
    if (!life.down || !life.attempt || life.attempt != defeat_input.attempt || !campaign->engine
        || !campaign->world || !campaign->linked || campaign->duel
        || campaign->action == CAMPAIGN_LEAVE || campaign->mission != defeat_input.mission
        || campaign->epoch != defeat_input.local || campaign->room != defeat_input.room
        || campaign->peer_epoch != defeat_input.other || !campaign->self
        || campaign->self->actor != b->ac[0].actor || campaign->self->world != b->world
        || campaign->self->manager != b->manager || campaign->image != b->image
        || campaign->read != b->read || settled != b->stamp || stamp != b->stamp
        || knockout_id() != b->stamp || campaign->now >= b->until || !current(b, b->ac)
        || !equal(b->read, b->ac[0].ctrl, 0, b->image + 0x37e0688u)) {
        drop_defeat();
        return;
    }
    b->until = campaign->now + CR_LEASE;
    write_channel(&control_ticket, b);
}

static bool defeat_idle(uintptr_t self) {
    CRPair v;
    return read_channel(&control_ticket, &v) && self == v.ac[0].ctrl && v.stamp == knockout_id()
           && current(&v, v.ac) && equal(v.read, self, 0, v.image + 0x37e0688u)
           && v.stamp == knockout_id() && (atomic_load(&control_ticket.ticket) & CR_OPEN);
}
#endif
