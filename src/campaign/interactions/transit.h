#ifndef TANDEM_TRANSIT_H
#define TANDEM_TRANSIT_H

/* Some maps have a joint: a zero-AP receiver, followed by a transient
   signal on a DIFFERENT live controller. The native signal has multiple
   simultaneous consumers and advances both geometry and a checkpoint.
   The controller is not a corpse and a zero health bar is not that signal.
   Do not bestow an effect, copy a flag, force a checkpoint, or grant a
   timed escape. Each local MAIN poll must be present independently. */

static void passage_suspend(MomentWork *in, uint64_t now) {
    in->passage.cut = now;
    in->passage.since = 0;
    in->passage.mask = in->passage.confirmed = 0;
}

static bool passage_ready(const MomentNode *node, uint64_t id) {
    return atomic_load(&node->occurrence) == id && atomic_load(&node->owner)
           && atomic_load(&node->event);
}

static void passage_cancel(MomentNode *node, uint64_t id) {
    uint64_t grant = id | MOMENT_REPAIR;
    atomic_compare_exchange_strong(&node->grant, &grant, 0);
}

static bool passage_tick(const Campaign *campaign, const Passage *r, MomentReader *reader,
                         MomentWork *work, MomentWire *mine, const MomentWire *peer, uint64_t token,
                         uint64_t now) {
    if (!r)
        return false;
    const unsigned slots[] = {r->gate, r->echo, r->aux};
    PassageWork *v = &work->passage;
    MomentNode *gate = reader->sites + r->arm;
    uint64_t id = (token << 8) | 1;
    bool ready = campaign->scene && campaign->scene == campaign->peer_scene
                 && campaign->scene != UINT32_MAX && passage_ready(gate, id)
                 && atomic_load(&gate->consumed) == id && moment_edge(mine, r->arm) == 1
                 && moment_echo(mine, r->arm) && moment_edge(peer, r->arm) == 1
                 && moment_echo(peer, r->arm);
    uint64_t finished = atomic_load(&gate->finished);
    if (ready && !v->epoch) {
        v->epoch = token;
        v->armed = finished;
        /* Missing or oversize lifetimes do not become valid just because
           a fresh actor later occupies that slot. */
        v->life = world_controller_life(campaign, r->controller);
    }
    uint8_t seen = 0, missing = 0;
    bool changed = false;
    if (ready && v->epoch == token && v->armed == finished && finished && v->life
        && v->life <= UINT16_MAX && recent(now, finished, 120000)
        && recent(campaign->now, story.rx, 300)) {
        uint64_t first = 0, last = 0;
        bool proposing = peer->ending[PASSAGE_CHANNEL] == v->life;
        for (unsigned j = 0; j < 3; j++) {
            unsigned k = slots[j];
            MomentNode *node = reader->sites + k;
            if (!passage_ready(node, id))
                continue;
            uint64_t stamp = atomic_load(&node->started), spent = atomic_load(&node->consumed);
            if (atomic_load(&node->signal) == id && stamp >= finished && stamp > v->cut
                && recent(now, stamp, 1100) && moment_edge(mine, k) == 1
                && (spent != (id | MOMENT_REPAIR))) {
                seen |= (uint8_t)(1u << j);
                if (!first || stamp < first)
                    first = stamp;
                if (stamp > last)
                    last = stamp;
            } else if (proposing && atomic_load(&node->signal) != id
                       && (spent & ~UINT64_C(0xf0)) != id
                       && recent(now, atomic_load(&node->observed), 200)
                       && moment_edge(peer, k) == 1 && moment_fresh(peer, k)) {
                missing |= (uint8_t)(1u << j);
            }
        }
        if ((seen & 3) != 3 || last - first > 175)
            seen = 0;
        if ((seen || missing) && world_controller_life(campaign, r->controller) != v->life)
            seen = missing = 0;
    }
    if (seen) {
        mine->ending[PASSAGE_CHANNEL] = (uint16_t)v->life;
        if (!(v->reported & 1)) {
            v->reported |= 1;
            changed = true;
            trace(campaign, "story.pulse", r->mst, seen, 1);
        }
        for (unsigned j = 0; j < 3; j++)
            if (seen & (1u << j)) {
                unsigned k = slots[j];
                if (moment_edge(peer, k) == 1 && !moment_echo(mine, k)) {
                    moment_offer(mine, k, 1, true);
                    changed = true;
                }
                moment_publish(mine, k, true);
            }
    }
    /* A retained frame never votes twice. Only original, not reflected,
       pulses carry fresh bits on these sites. */
    if (!missing || missing != v->mask) {
        v->mask = missing;
        v->confirmed = 0;
        v->since = now;
        v->sequence = story.peer.seq;
    } else if ((int32_t)(story.peer.seq - v->sequence) > 0 && now - v->since >= 32) {
        v->confirmed = missing;
    }
    for (unsigned j = 0; j < 3; j++) {
        unsigned k = slots[j];
        MomentNode *s = reader->sites + k;
        if (!(v->confirmed & (1u << j))) {
            passage_cancel(s, id);
            continue;
        }
        if (!moment_echo(mine, k) || moment_edge(mine, k) != 1) {
            moment_offer(mine, k, 1, true);
            changed = true;
        }
        if (moment_echo(peer, k) && atomic_load(&s->signal) != id) {
            atomic_store(&s->until, now + 110);
            atomic_store(&s->grant, id | MOMENT_REPAIR);
            if (!(v->reported & 2)) {
                v->reported |= 2;
                trace(campaign, "story.pulse", r->mst, missing, 2);
            }
        } else
            passage_cancel(s, id);
    }
    return changed;
}
#endif
