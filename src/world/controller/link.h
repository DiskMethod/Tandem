#ifndef TANDEM_STATION_LINK_H
#define TANDEM_STATION_LINK_H

/* One owner-thread pass per simulation step. Capture the host's controller
   intent, qualify the guest's incoming samples, then lend the matching
   local actor a short-lived right to consume them. The worker never
   hands the network parser a native game object. */
#include "world/controller/capture.inc"
#include "world/controller/handoff.inc"
#include "world/controller/publication.inc"
#include "world/controller/diagnostics.inc"

#include "world/controller/lifetime/residency.h"
#include "world/controller/lifetime/last_pilot.h"
#include "world/controller/scheduling/interest.h"

static void od_enter(const Campaign *campaign) {
    or_reset_plan();
    od_retire_zones();
    od_depart();
    memset(&al, 0, sizeof al);
    memset(od.inbox, 0, sizeof od.inbox);
    memset(od.life, 0, sizeof od.life);
    memset(od.handoff, 0, sizeof od.handoff);
    memset(od.reason, 0, sizeof od.reason);
    od.map = or_map(campaign->mission);
    od.mission = campaign->mission;
    od.attempt = campaign->epoch;
    od.party = campaign->peer_epoch;
    od.send = od.report = od.detail = 0;
    od.down = od.tx = od.rx = od.wait = 0;
    if (campaign->report)
        campaign->report("od.begin", campaign->mission, campaign->host, atomic_load(&od.ready));
}

static void od_run(const Campaign *campaign) {
    if (od.attempt != campaign->epoch || od.party != campaign->peer_epoch
        || od.mission != campaign->mission)
        od_enter(campaign);
    if (!atomic_load(&od.ready))
        return;
    bool report = campaign->report && !w_recent(campaign->now, od.report, 600);
    bool send = campaign->host && !w_recent(campaign->now, od.send, 14);
    ODMail batch = {0};
    WLimbs cues = {0};
    unsigned remaining = OX_SPAN;
    if (send)
        od.send = campaign->now;
    bool scope =
        w_session(campaign) && w_anchors(campaign) && !(campaign->down && campaign->peer_down);
    unsigned down = campaign->down + 2u * campaign->peer_down;
    if (od.down != down) {
        for (unsigned b = 0; b < od.active.count; b++)
            ot_cancel(od.slot + od.active.seats[b]);
        od.down = down;
    }
    oc_drain(campaign, scope);
    if (scope) {
        od_regions(campaign, report);
        al_emit(campaign, report);
    } else
        od_retire_zones();
    ORVisit visit = or_schedule(campaign, scope, send, report);
    /* Do not line up a full diagnostic dump of every actor on the same
       frame. The data plane and graph drains retain their own cadence. */
    unsigned detail = OR_SEATS;
    if (campaign->report && !w_recent(campaign->now, od.detail, 82))
        for (unsigned b = 0; b < visit.count; b++) {
            unsigned id = visit.seats[b];
            if (!w_recent(campaign->now, od.slot[id].detailed, 390)
                && (detail == OR_SEATS || od.slot[detail].detailed > od.slot[id].detailed))
                detail = id;
        }
    for (unsigned b = 0; b < visit.count; b++) {
        unsigned n = visit.seats[b], i = (unsigned)od.map.first + n;
        ODDock *dock = od.slot + n;
        ot_flush(campaign, i, dock);
        og_drain(campaign, i, dock);
        if (n == detail) {
            od.detail = dock->detailed = campaign->now;
            od_habitat(campaign, i);
        }
        WTrack *track = w_track(i);
        const WRef *actor_ref = &track->ref;
        WLive live;
        uintptr_t remote = 0;
        if (track->seen != ws.sweep || !actor_ref->actor
            || (actor_ref->ac && (!OQ_ACTIVE || !oq_map(campaign->read, actor_ref))) || track->inert
            || w_staged_member(campaign->staged, i) || !w_live(campaign, actor_ref, &live)
            || !w_playing(&live) || (oa_drivers(campaign, actor_ref, &remote) & 0xbf) != 0xbf
            || !remote) {
            or_retire(n);
            od.history[n].until = campaign->now + 200;
            if (n == detail && track->seen == ws.sweep && track->ref.actor)
                campaign->report("od.missing", i, oa_drivers(campaign, actor_ref, NULL),
                                 track->inert);
            continue;
        }
        if (atomic_load(&dock->actor) != actor_ref->actor || atomic_load(&dock->remote) != remote
            || track->life != od.life[n]) {
            ot_cancel(dock);
            atomic_store(&dock->recover, 0);
            dock->clock = (OFTracker){0};
            dock->observed_clock = 0;

            atomic_store(&dock->serial, 0);
            atomic_store(&dock->engaged, 0);
            atomic_store(&dock->taken, 0);
            atomic_store(&dock->moving, false);
            dock->qualify = dock->rest = 0;
            dock->settlement = (OUSettlement){0};
            dock->path = (ODPath){0};
            od_watch(n, false);
            atomic_store(&dock->remote, remote);
            atomic_store(&dock->com, actor_ref->command);
            atomic_store(&dock->actor, actor_ref->actor);
            od.life[n] = track->life;
            od_watch(n, true);
            if (campaign->report)
                campaign->report("od.bound", i, track->life, track->bound_to);
        }
        if (campaign->report)
            od_path(&dock->path, &live, campaign->now);
        int result = od.reason[n];
        if (campaign->host) {
            if (b < visit.sent) {
                if (batch.h.count == OD_CAP) {
                    if (w_anchors(campaign) && or_send_rows(campaign, &batch))
                        od.tx += batch.h.count;
                    batch = (ODMail){0};
                }
                ODDrive item = {0};
                result = od_record(campaign, n, &live, &item);
                ot_offer(campaign, n, remote, result ? NULL : &item);
                if (!result) {
                    batch.rows[batch.h.count++] = od_pack(&item);
                    od.inbox[n].data = item;
                    od.inbox[n].seen = campaign->now;
                    WFrame frame;
                    /* Leave two reads per unsampled command, then give
                       unused reads to the next actual graph producer. */
                    unsigned floor = ox_quota(visit.sent);
                    unsigned reserve = (visit.sent - b - 1) * (floor > 2 ? 2 : floor);
                    unsigned allowance = remaining > reserve ? remaining - reserve : 0;
                    if (track->sent && track->animated && allowance && cues.header.count < W_CHANGES
                        && w_frame(campaign, i, live, &frame)
                        && w_keep(actor_ref, campaign->read)) {
                        unsigned first = cues.header.count;
                        remaining -= ox_follow(campaign, i, allowance, &frame, &cues);
                        if (cues.header.count > first && !w_keep(actor_ref, campaign->read))
                            cues.header.count = (uint16_t)first;
                    }
                }
            }
        } else {
            od_finish(dock, actor_ref->actor, false);
            result = od_publish(campaign, n, remote, &live);
            od_resolve_publication(dock, campaign->now, result);
            if (!result && od.reason[n])
                steer_retire(i);
            if (drive_requires_recheck(result))
                od.history[n].until = campaign->now + DRIVE_RECHECK_MS;
        }
        if (result)
            md_refused(campaign, i, result);
        od.reason[n] = result;
        if (n == detail)
            od_trace(campaign, n, remote, &live, result);
    }
    if (scope && !campaign->host)
        or_answer(campaign);
    if (batch.h.count && scope && w_anchors(campaign) && or_send_rows(campaign, &batch))
        od.tx += batch.h.count;
    if (cues.header.count && scope && w_anchors(campaign)
        && maps_same(campaign->image, campaign->read, &ws.index)) {
        if (campaign->report)
            for (unsigned j = 0; j < cues.header.count; j++) {
                const WLimb *v = cues.row + j;
                campaign->report("ox.found", w_find(v->key), v->lane, v->action.entries);
            }
        w_parts_send(campaign, &cues);
    }
    if (report) {
        od.report = campaign->now;
        if (od.tx || od.rx)
            campaign->report("od.wire", od.tx, od.rx, od.wait);
        od.tx = od.rx = od.wait = 0;
    }
}

/* F9 records the same shared decision in both reports, even when the
   player's foreground sample contains no movement at all. Rank special
   encounters before the current drive set. No additional game reads,
   no addresses and no commands on the report path. */
static void od_mark(const Campaign *campaign, uint32_t marker) {
    if (!atomic_load(&od.ready) || !od.map.count || od.mission != campaign->mission
        || od.attempt != campaign->epoch || od.party != campaign->peer_epoch)
        return;
    /* The missing actor is exactly the one absent from the display
       sample. Walk only the latest validated plan, no game reads. */
    if (or_plan_fresh(campaign)) {
        unsigned gaps = 0;
        for (unsigned j = 0; j < seats.latest.count && gaps < WM_DRIVERS; j++) {
            unsigned n = seats.latest.seat[j], i = od.map.first + n;
            uint32_t life = seats.latest.life[j];
            if (n >= od.map.count || i >= W_MAX || !life)
                continue;
            unsigned gap = or_gap(campaign, i, life);
            if (!gap)
                continue;
            const WRemote *remote = w_received(i);
            bool fresh = remote->latest.lifetime == life && remote->latest.key == w_slots[i]
                         && (remote->latest.flags & W_ACTIVE)
                         && w_recent(campaign->now, w_motion_at(remote), OD_LAG);
            uint64_t key = w_mark_key(i, life);
            campaign->report("od.gap", marker, (int64_t)key,
                             gap + 16LL * (fresh ? remote->latest.health : 0));
            gaps++;
        }
    }
    unsigned count = 0;
    for (unsigned pass = 0; pass < 2; pass++) {
        unsigned total = pass ? od.active.count : ws.units;
        for (unsigned z = 0; z < total && count < WM_DRIVERS; z++) {
            unsigned i = pass ? od.map.first + od.active.seats[z] : ws.active[z];
            int n = or_seat(od.map, i);
            if (n < 0 || !!(w_bar(i) || w_driven[i] || w_special(campaign, w_slots[i])) == !!pass)
                continue;
            const WTrack *track = w_cached(i);
            unsigned life = wm_life(campaign, i);
            if (!life || track->seen != ws.sweep)
                continue;
            const ODDock *dock = od.slot + n;
            const ODInbox *box = od.inbox + n;
            const ODDrive *drive = &box->data;
            bool bound = track->life == od.life[n] && atomic_load(&dock->actor) == track->ref.actor;
            bool known = box->seen && drive->life == life && drive->key == w_slots[i];
            uint64_t sample = campaign->host ? box->seen : w_sample_at(box->seen, box->lag);
            uint64_t age = known && sample && sample <= campaign->now
                               ? wm_clip(campaign->now - sample, 4095)
                               : 4095;
            uint64_t id = w_mark_key(i, life);
            uint64_t status =
                (unsigned)bound | ((uint64_t)!!(bound && atomic_load(&dock->engaged)) << 1)
                | ((uint64_t)!!(bound && od_number(dock)) << 2) | ((uint64_t)known << 3)
                | ((uint64_t)(od.reason[n] & 255) << 4) | (age << 12)
                | ((uint64_t)(campaign->host ? track->body : track->body_received) << 24);
            campaign->report("od.mark", marker, (int64_t)id, (int64_t)status);
            if (known) {
                uint64_t choice = od_label(drive->lane[0].role)
                                  | ((uint64_t)od_label(drive->lane[1].role) << 12)
                                  | ((uint64_t)od_label(drive->held) << 24)
                                  | ((uint64_t)od_label(drive->aim.trigger) << 36)
                                  | ((uint64_t)(drive->aim.flags & 2047) << 48);
                campaign->report("od.aim", marker, (int64_t)id, (int64_t)choice);
            }
            const WArmor *armor = campaign->host ? &track->armor : &w_received(i)->armor;
            if (armor->lifetime == life && armor->key == w_slots[i] && (armor->fields & W_SHIELD)) {
                uint64_t gauge = (uint64_t)lroundf(
                    10000.f * fminf(1.f, fmaxf(0.f, armor->barrier / armor->capacity)));
                uint64_t phase = gauge | ((uint64_t)ag_band(armor) << 14)
                                 | ((uint64_t)!!track->shield.serial << 17)
                                 | ((uint64_t)(campaign->host ? 0 : track->last_armor) << 18);
                campaign->report("od.charge", marker, (int64_t)id, (int64_t)phase);
            }
            ++count;
        }
    }
}
#endif
