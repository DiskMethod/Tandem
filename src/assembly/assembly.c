/* Per-deployment symmetric AC exchange for the pinned two-pilot build.
   Serialized by the campaign coordinator. Equip requires a vacant guest
   reservation. A live bay swap uses only the confirmed guest's own actor. */
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include "assembly/assembly.h"
#include <string.h>
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error Requires little-endian host
#endif

#include "assembly/typed.inc"
#include "assembly/wire.inc"
#include "assembly/capture.inc"
#include "assembly/retail.inc"
#include "assembly/art.inc"
#include "assembly/bay.inc"
#include "assembly/protection.inc"
#include "assembly/combat.inc"

void assembly_tick(const Campaign *campaign) {
    if (!select_scope(campaign))
        return;
    if (!pair.tx.size && campaign->engine && campaign->world && campaign->synced && !campaign->guest
        && campaign->now >= pair.check_at) {
        unsigned omitted = 0;
        unsigned reason = capture(campaign, &pair.local, &omitted);
        if (!reason && !encode(&pair.tx, &pair.local, campaign->mission))
            reason = CAP_WIRE;
        if (reason == CAP_UNKNOWN || !reason)
            campaign_evidence(campaign, TD_PART, 0, 0, reason == CAP_UNKNOWN);
        if (reason) {
            pair.check_at = campaign->now + 350;
            if (pair.failure != reason) {
                if (campaign->report)
                    campaign->report("assembly-source", campaign->mission, reason, 0);
                if (campaign->notice && reason == CAP_UNKNOWN)
                    campaign->notice(
                        "Unrecognized AC equipment. Deployment is waiting for a supported build.",
                        6000);
                pair.failure = reason;
            }
        } else {
            pair.failure = 0;
            if (campaign->report)
                campaign->report("assembly-local", campaign->mission, pair.tx.size, omitted);
            if (omitted && campaign->notice)
                campaign->notice("Some custom artwork could not be shared. Check the build log.",
                                 5000);
        }
    }
    send_pending(campaign);
}

static unsigned apply(Work *w) {
    if (!prepare(w))
        return 1;
    if (!apply_parts(w, &pair.peer))
        return 2;
    if (!apply_levels(w, &pair.peer))
        return 3;
    if (!apply_names(w, &pair.peer))
        return 4;
    if (!apply_art(w, &pair.peer))
        return 5;
    const Campaign *campaign = w->c;
    if (!retained(w)
        || !guest_recheck_seat(campaign->image, campaign->read, campaign->self, w->p, w->number))
        return 6;
    return 0;
}

bool assembly_equip(const Campaign *campaign, const GuestSeat *pin) {
    if (!pin || !assembly_ready(campaign) || !campaign->engine || !campaign->synced
        || campaign->guest || !build_valid(&pair.peer, campaign->mission))
        return false;
    Work w = {.c = campaign, .p = pin};
    unsigned stage = apply(&w);
    if (!stage) {
        pair.applied = pair.rx;
        pair.reseat = false;
    }
    memset(&art, 0, sizeof(art));
    if (campaign->report)
        campaign->report(stage ? "assembly-refused" : "assembly-applied", campaign->mission, stage,
                         w.number == 1);
    return !stage;
}

bool assembly_attack_levels(const Campaign *campaign, uint8_t levels[5]) {
    if (!levels || !assembly_ready(campaign) || !campaign->host || pair.reseat || !pair.applied.size
        || pair.bay.primary_os != BAY_OS_LIVE || !pair.bay.incoming
        || pair.bay.scene != campaign->scene || campaign->scene != campaign->peer_scene
        || campaign->now < pair.bay.received || campaign->now - pair.bay.received > BAY_OS_FRESH
        || !campaign->world || !campaign->synced || !campaign->engine || !campaign->guest
        || !campaign->pin || !campaign->self || campaign->guest->data != campaign->pin->slot
        || campaign->guest->data_id != 1 || campaign->pin->primary == campaign->pin->slot
        || campaign->pin->actor != campaign->self->actor
        || campaign->guest->controller.shape != CONTROL_NUMBERED
        || campaign->guest->binding.kind != BIND_NUMBERED)
        return false;
    for (unsigned i = 0; i < 5; i++)
        if (pair.peer.os[i] > os_limits[i])
            return false;
    memcpy(levels, pair.peer.os, 5);
    return true;
}

void assembly_sync(const Campaign *campaign) {
    Live self, other;
    if (!assembly_ready(campaign) || pair.reseat || !campaign->guest || !campaign->pin
        || !campaign->engine || !campaign->world || !campaign->synced || campaign->down
        || !live(campaign, false, &self))
        return;
    if (campaign->peer_down) {
        /* The living wing still attacks the local host's enemies while
           the host spectates. Do not actuate the disabled AC's gear. */
        if (!campaign->host && has_attack_ranks(&pair.local))
            send_bay(campaign, &self);
        return;
    }
    if (!live(campaign, true, &other) || self.actor == other.actor || self.gear == other.gear
        || self.weapon == other.weapon || self.act == other.act)
        return;
    sync_combat(campaign, &self, &other);
    sync_bay(campaign, &self, &other);
}
