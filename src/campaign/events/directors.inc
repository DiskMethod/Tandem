#ifndef TANDEM_STORY_DIRECTOR_TICK_H
#define TANDEM_STORY_DIRECTOR_TICK_H

/* A separate, bounded receipt for an actual mismatch. Normal script
   heartbeats remain unchanged. Senders describe *observed* controller
   lives; a receiver cannot submit a count, an action, or an entity ID. */

/* The pose echo and the older encounter post spend ONE freshness
   budget. Arrival, consumption and the callback grant are not three
   new clocks. Retain the original host observation's local bound. */
static uint64_t ed_observed_at(const Campaign *campaign, uint64_t stamp, unsigned window) {
    if (!stamp || !campaign->pose_sender || !recent(campaign->now, campaign->pose_data, window))
        return 0;
    uint32_t age = campaign_sample_age(campaign, stamp, 0);
    return age < window && age < campaign->now ? campaign->now - age : 0;
}

static uint64_t ed_deadline(const Campaign *campaign, uint64_t now, uint64_t at, unsigned window) {
    if (!recent(campaign->now, at, window))
        return now;
    uint64_t remaining = window - (campaign->now - at);
    return now + (remaining < ED_GRANT ? remaining : ED_GRANT);
}

static bool ed_live(const Campaign *campaign) {
    const Inputs *v = &story.input;
    return campaign && campaign->cohort && campaign->linked && campaign->world && campaign->synced
           && !campaign->duel && campaign->guest && v->token && v->local == campaign->epoch
           && v->peer == campaign->peer_epoch && v->mission == campaign->mission
           && atomic_load(&bridge.active) == v->token && story.me.duo.ticket
           && story.me.duo.ticket == story.peer.duo.ticket && campaign->scene
           && campaign->scene != UINT32_MAX && campaign->scene == campaign->peer_scene
           && same_attempt(campaign) && recent(campaign->now, story.rx, 340) && story.me.focus
           && story.peer.focus && !story.me.film && !story.peer.film && !story.me.pause
           && !story.peer.pause && !story.me.retry && !story.peer.retry
           && !(campaign->down && campaign->peer_down) && !field_action(story.me.plan.kind)
           && !field_action(story.peer.plan.kind);
}

static bool ed_site(const Area *area, const MomentSpan *s, unsigned i) {
    if (i >= s->count)
        return false;
    const MomentRule *rule = moments + s->first + i;
    return ed_direct(rule) && av_site(area, rule, i) == AV_WAITS
           && (i + 1 == s->count || rule[1].lead != MOMENT_CODA);
}

#include "campaign/events/director_pages.h"

static bool ed_receive(const Campaign *campaign, const void *data, size_t n, bool wide) {
    size_t offset = wide ? offsetof(EdPart, packet) : 0;
    if (!campaign || campaign->host || !data || n < offset + offsetof(EdPacket, row)
        || n > offset + sizeof(EdPacket))
        return false;
    EdPart chunk = {0};
    if (wide)
        memcpy(&chunk, data, n);
    else
        memcpy(&chunk.packet, data, n);
    const EdPacket p = chunk.packet;
    n -= offset;
    const Area *area = story_map(p.mission);
    if (!area || p.version != STORY_VERSION || p.table != STORY_SCHEMA || !p.sequence || !p.stamp
        || !p.count || p.count > ED_ROWS || n != offsetof(EdPacket, row) + sizeof(EdRow) * p.count
        || !p.room || p.room != campaign->room || !p.host || !p.wing || !p.ticket || !p.scene)
        return false;
    if (wide) {
        if (!ed_fragment_valid(area, &chunk))
            return false;
    } else
        for (unsigned k = 0; k < p.count; k++) {
            if (p.row[k].count > WORLD_GROUP_BITS || !ed_complete(area, p.row + k, p.row[k].count))
                return false;
            for (unsigned b = 0; b < k; b++)
                if (p.row[b].site == p.row[k].site)
                    return false;
        }
    if (!ed_live(campaign) || p.mission != campaign->mission || p.host != campaign->peer_epoch
        || p.wing != campaign->epoch || p.ticket != story.me.duo.ticket
        || p.scene != campaign->scene || bridge_area(story.input.token) != area)
        return true;
    EdBoard *board = &story.input.moments.director;
    uint64_t at = ed_observed_at(campaign, p.stamp, ED_FRESH);
    if (!at)
        return true;
    if (wide)
        return ed_fragment(campaign, area, &chunk, at);
    if (p.sequence <= board->received || p.stamp <= board->source)
        return true;
    ed_abandon(board);
    board->received = p.sequence;
    board->source = p.stamp;
    for (unsigned k = 0; k < p.count; k++) {
        const EdRow *r = &p.row[k];
        EdObservation *o = &board->heard[r->site];
        bool repeated = !o->series && o->source && p.stamp > o->source
                        && p.stamp - o->source <= ED_FRESH && recent(campaign->now, o->at, ED_FRESH)
                        && !memcmp(r, &o->value, sizeof *r);
        *o = (EdObservation){.value = *r, .at = at, .source = p.stamp, .pair = repeated};
    }
    return true;
}

static void ed_suspend(MomentWork *in) {
    memset(in->director.heard, 0, sizeof in->director.heard);
    /* A stale generation cannot be reassembled after resuming. */
    for (unsigned j = 0; j < ED_HISTORY; j++)
        in->director.recent[j].sequence = 0;
    for (unsigned j = 0; j < MOMENT_LIMIT; j++)
        atomic_store(&bridge.moments.sites[j].decision, 0);
}

static bool ed_open(const MomentNode *node, uint64_t id, uint64_t now) {
    return atomic_load(&node->occurrence) == id && atomic_load(&node->owner)
           && atomic_load(&node->event) && recent(now, atomic_load(&node->observed), 150)
           && (atomic_load(&node->consumed) & ~UINT64_C(0xf0)) != id;
}

static void ed_report(const Campaign *campaign, const Area *area, const MomentSpan *s,
                      uint64_t token, uint64_t now) {
    EdBoard *board = &story.input.moments.director;
    if (!campaign->host || !s->count || !campaign->send || !ed_live(campaign)
        || recent(campaign->now, board->published, ED_SEND) || board->sent == UINT32_MAX)
        return;
    board->published = campaign->now;
    EdPacket p = {.room = campaign->room,
                  .host = campaign->epoch,
                  .wing = campaign->peer_epoch,
                  .ticket = story.me.duo.ticket,
                  .scene = campaign->scene,
                  .stamp = campaign->now,
                  .mission = (uint16_t)campaign->mission,
                  .table = STORY_SCHEMA,
                  .version = STORY_VERSION,
                  .sequence = board->sent + 1};
    unsigned start = board->cursor;
    uint64_t id = (token << 8) | 1;
    for (unsigned j = 0; j < s->count && p.count < ED_ROWS; j++) {
        unsigned i = (start + j) % s->count;
        const MomentNode *node = &bridge.moments.sites[i];
        if (!ed_site(area, s, i) || !ed_open(node, id, now))
            continue;
        uint64_t observed = atomic_load(&node->observed), raw = atomic_load(&node->native_result);
        bool yes = raw == (id | MOMENT_CAPTURE);
        if (observed <= board->observed[i] || (raw != id && !yes))
            continue;
        bool mine = moment_edge(&story.me.moments, i) == 1;
        bool other = moment_edge(&story.peer.moments, i) == 1;
        if (yes ? (!mine || atomic_load(&node->signal) != id
                   || (other && moment_echo(&story.peer.moments, i)))
                : (!other || mine || atomic_load(&node->signal) == id))
            continue;
        WorldCohort group;
        const MomentRule *rule = moments + s->first + i;
        if (!campaign->cohort(campaign, (uint16_t)rule->subject, &group))
            continue;
        EdRow rows[WORLD_GROUP_WORDS];
        if (!ed_collect(area, i, yes ? ED_CONCLUDED : ED_PENDING, &group, rows)
            || atomic_load(&node->observed) != observed || !ed_open(node, id, now))
            continue;
        if (group.count > WORLD_GROUP_BITS) {
            /* One complete wide poll per turn. Never split a group into
               independent decisions, or displace an already staged row. */
            if (p.count) {
                board->cursor = i;
                break;
            }
            board->sent = p.sequence;
            board->observed[i] = observed;
            board->cursor = (i + 1) % s->count;
            ed_send_group(campaign, &p, rows, group.count);
            return;
        }
        p.row[p.count++] = rows[0];
        board->observed[i] = observed;
        board->cursor = (i + 1) % s->count;
    }
    if (!p.count)
        return;
    if (campaign->send(ED_PACKET, &p, offsetof(EdPacket, row) + sizeof(EdRow) * p.count, false)) {
        board->sent = p.sequence;
    }
}

/* This is a scheduling hint for a local authoring join, not permission
   to execute any order named by the other peer. Group condition numbers
   are not actor IDs. A guard supersedes the generic event subject. */
static void ed_attention(const Campaign *campaign, const MomentRule *rule, unsigned i, bool first,
                         bool remote, uint64_t now, EdBoard *board) {
    if (!campaign->interest || !first || recent(now, board->requested[i], 190))
        return;
    unsigned entity = rule->guard & MOMENT_GUARD_ID;
    if (!entity) {
        if (rule->kind == MOMENT_GROUP || rule->kind == MOMENT_BREAK || rule->kind <= MOMENT_DELAY)
            return;
        entity = rule->subject;
    }
    if (entity < 200 || entity >= 10000)
        return;
    campaign->interest(campaign, (uint16_t)entity, UINT16_MAX,
                       remote ? WORLD_RECONCILE : WORLD_CONDITION);
    if (!rule->guard && rule->kind == MOMENT_RANGE && rule->operand >= 200 && rule->operand < 10000)
        campaign->interest(campaign, (uint16_t)rule->operand, UINT16_MAX, WORLD_CONDITION);
    board->requested[i] = now;
}

/* A contradictory live host poll may briefly withhold a premature
   guest result. A concluded poll can recover only the whole cohort,
   after both AC6 copies have independently shown native endings for
   every previously living body, in the same order, on the same lives. */
static unsigned ed_decide(const Campaign *campaign, const Area *area, const MomentSpan *s,
                          unsigned i, uint64_t id, uint64_t now, bool other, bool local,
                          MomentNode *node) {
    if (campaign->host || (id & 255) != 1 || !campaign->cohort || !ed_site(area, s, i))
        return 0;
    EdObservation *o = &story.input.moments.director.heard[i];
    const EdRow *r = &o->value;
    uint64_t prior = atomic_exchange(&node->decision, 0);
    if (!o->pair || !recent(campaign->now, o->at, ED_FRESH) || !ed_open(node, id, now)
        || !ed_live(campaign))
        return 0;
    bool end = r->state == ED_CONCLUDED;
    if (end ? (!other || local) : (other || !local))
        return 0;
    uint64_t native = atomic_load(&node->native_result);
    if (end ? native != id : (native != id && native != (id | MOMENT_CAPTURE)))
        return 0;
    WorldCohort cohort;
    if (!campaign->cohort(campaign, (uint16_t)moments[s->first + i].subject, &cohort)
        || !ed_agree(campaign, &story.input.moments.director, o, &cohort))
        return 0;
    /* Never hold a script indefinitely if playback of the encounter
       stalls. This is a contradiction extension, not a mission pause. */
    if (!end && !recent(now, atomic_load(&node->started), 3800))
        return 0;
    uint64_t signal = id | (end ? MOMENT_REPAIR : 0);
    atomic_store(&node->decision_until, ed_deadline(campaign, now, o->at, ED_FRESH));
    atomic_store(&node->decision, signal);
    if (prior != signal)
        trace(campaign, end ? "director.end" : "director.live", campaign->mission, i, cohort.count);
    return r->state;
}
#endif
