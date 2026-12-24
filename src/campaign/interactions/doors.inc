#ifndef TANDEM_STORY_DOOR_TICK_H
#define TANDEM_STORY_DOOR_TICK_H

/* f325 in t510 advances to a separate loop which waits for f332.
   Starting that loop remotely as well as sending the terminal wait
   leaves a second interaction alive after the shutter has moved.
   Only retire the redundant start if the local event really is polling.
   Never consume or suppress the initiating player's native input. */
bool story_shutter_wait(const Campaign *campaign, unsigned actor, unsigned placement) {
    const Area *area = story_map(campaign->mission);
    Inputs *inputs = &story.input;
    uint64_t token = inputs->token;
    if (!area || !campaign->engine || !token || token != atomic_load(&bridge.active)
        || campaign->epoch != inputs->local || campaign->peer_epoch != inputs->peer
        || inputs->mission != campaign->mission || !story.me.focus || !story.peer.focus
        || !story_simulation(campaign))
        return false;
    for (unsigned i = 0; i < area->n_input; i++) {
        const InputRule *rule = sensors + area->input + i;
        if (rule->object != actor)
            continue;
        const DoorSite *d = single_door(area, rule);
        if (d && d->placement == placement && !story_travel(rule)
            && (atomic_load(&bridge.watching[i]) == token
                || recent(campaign->now, inputs->gauge.seen[i], 350)))
            return true;
    }
    return false;
}

/* A peer offer, a mirrored start, a partial meter, and the Talk cleanup
   command are NOT evidence that the local mission accepted this gate.
   Only share_input's consumed false -> true transition can get here. */
static void door_consumed(const Area *area, const InputRule *q, uint64_t now) {
    if (!story_access(q->kind) || q->threshold || (q->test && q->test != 5) || q->witness
        || story_travel(q))
        return;
    for (unsigned j = 0; j < DOOR_SITES; j++) {
        const DoorSite *d = doors + j;
        if (d->mst == area->mst && d->sensor >= area->input
            && d->sensor < area->input + area->n_input && d->event == q->event
            && d->actor == q->object && q == sensors + d->sensor && !story.input.door[j].since)
            story.input.door[j].since = now;
    }
}

static void door_tick(const Campaign *campaign, const Area *area) {
    Inputs *inputs = &story.input;
    uint64_t t = inputs->token;
    for (unsigned j = 0; j < DOOR_SITES; j++) {
        uint64_t since = inputs->door[j].since;
        if (!since || inputs->door[j].reported)
            continue;
        const DoorSite *d = doors + j;
        DoorReceipt *r = bridge.doors + j;
        if (t && d->mst == area->mst && atomic_load(&bridge.active) == t) {
            if (atomic_load(&r->token) == t) {
                if (atomic_load(&r->omitted) == t) {
                    inputs->door[j].reported = true;
                    trace(campaign, "story.door", inputs->mission, d->event, 2);
                }
                continue;
            }
            if (!recent(campaign->now, since, 1600)) {
                inputs->door[j].reported = true;
                trace(campaign, "story.door", inputs->mission, d->event, 0);
                continue;
            }
            Target q;
            TandemRead read = campaign->read;
            uintptr_t modules;
            uint32_t raw;
            if (!campaign->synced || !access_scene(campaign)
                || !read_target(campaign, area, sensors + d->sensor, &q)
                || ((uint32_t)q.identity >> 28) != 1 || !GET(q.actor, 0x380, raw)
                || (raw != d->actor && local_id(area, raw) != d->actor)
                || !GET(q.actor, 0x320, modules)
                || enemy_placement(read, q.actor, modules, 9980) != (int32_t)d->placement
                || !story_ptr(read, modules, 0x1b0, q.component)
                || !story_ptr(read, q.actor, 8, q.identity) || atomic_load(&bridge.active) != t)
                continue;
            /* Store identities, not pointers. A recycled slot, a new
               attempt, or another map cannot inherit this receipt. */
            atomic_store(&r->token, 0);
            atomic_store(&r->handle, q.identity);
            atomic_store(&r->omitted, 0);
            atomic_store(&r->token, t);
            trace(campaign, "story.door", inputs->mission, d->event, 1);
        }
    }
}
#endif
