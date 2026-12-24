/* One confirmed interaction per living pilot. Repeated polls must not repeat the refill. */
/* An Access hold belongs to the AC doing the scan. The receiver can
   be spectating. Do not reuse the two-living-pilot station quorum for
   this read lease or use the observer's own out-of-range AC instead. */
#include "campaign/interactions/access_clock.h"

static bool access_link(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    return campaign && campaign->engine && campaign->world && campaign->synced && campaign->guest
           && !campaign->peer_down && !peer->down && local->focus && peer->focus && !local->film
           && !peer->film && !access_stopped() && recent(campaign->now, story.rx, 450)
           && story_simulation(campaign) && story.input.token
           && atomic_load(&bridge.active) == story.input.token;
}

static bool supply_link(const Campaign *campaign) {
    return access_link(campaign) && !campaign->down && !story.me.down;
}

bool story_supply_present(const Campaign *campaign, uint32_t ordinal) {
    if (!ordinal || ordinal > STATIONS || !supply_link(campaign))
        return false;
    uint64_t token = story.input.token;
    const Area *area = bridge_area(token);
    SupplyWatch *watch = &station[ordinal - 1];
    uint64_t handle = atomic_load(&watch->handle);
    uint32_t model = 0;
    return atomic_load(&watch->observed) == token && map_key(area, (uint32_t)(handle >> 32))
           && (supply_mask(area) & (1u << (ordinal - 1)))
           && local_geometry(campaign->read, campaign->image, handle, &model) && model == 840900
           && atomic_load(&watch->handle) == handle && atomic_load(&bridge.active) == token;
}

uint32_t story_supply_used(const Campaign *campaign) {
    if (!supply_link(campaign))
        return 0;
    Inputs *inputs = &story.input;
    unsigned pending = inputs->supplied & ~inputs->delivered;
    for (unsigned i = 0; i < STATIONS; i++)
        if (pending & (1u << i)) {
            inputs->delivered |= (uint8_t)(1u << i);
            return i + 1;
        }
    return 0;
}

/* Access holds and station grants have different owners. A scan can
   follow a living pilot while the local pilot is already spectating. */
static void update_access_hold(const Campaign *campaign, bool access, uint64_t token,
                               uint64_t now) {
    /* A KO cannot lend its own positive proximity test. With two
       live pilots retain the local native controller fallback. */
    atomic_store(&scan.no_primary,
                 campaign->down || campaign->peer_down || story.me.down || story.peer.down ? token
                                                                                           : 0);
    bool stopped = access_stopped();
    if (stopped)
        atomic_store(&scan.live, 0);
    bool held_scan = scan_clock(campaign, token, now, stopped);
    if (access && !stopped && campaign->guest->handle) {
        atomic_store(&scan.pilot, campaign->guest->handle);
        atomic_store(&scan.until, now + 190);
        atomic_store(&scan.live, token);
    } else
        atomic_store(&scan.live, 0);
    if (!held_scan && atomic_load(&scan.active) && now >= atomic_load(&scan.expires))
        atomic_store(&scan.active, 0);
    if (atomic_load(&scan.started) || atomic_load(&scan.ended)
        || (atomic_load(&scan.steps) && !atomic_load(&scan.active)))
        trace(campaign, "story.winghold", atomic_exchange(&scan.started, 0),
              atomic_exchange(&scan.steps, 0), atomic_exchange(&scan.ended, 0));
    if (!atomic_load(&scan.active) && atomic_load(&scan.requested))
        trace(campaign, "story.wing-drive-end", campaign->mission, atomic_load(&scan.script),
              atomic_exchange(&scan.requested, 0));
}

enum { SUPPLY_PEER_MS = 550, SUPPLY_POLL_MS = 320, SUPPLY_PERMIT_MS = 220 };

/* Each press belongs to one current local handle and attempt. Only the
   post-agreement game callback is time limited, not the wait for consent.
   The matching station event must finish locally to confirm delivery. */
static void supply_tick(const Campaign *campaign, const Area *area) {
    bool access = access_link(campaign);
    bool linked = access && !campaign->down && !story.me.down;
    uint64_t now = callback_now(), token = story.input.token;

    update_access_hold(campaign, access, token, now);
    unsigned mask = supply_mask(area);
    uint8_t before = story.me.supply, peer = story.peer.supply, next = 0;
    bool clear = campaign->down || story.me.down || story.exit.active
                 || field_action(story.me.plan.kind) || field_action(story.peer.plan.kind);
    bool awake = !clear && campaign->engine && campaign->world && story.me.focus && !story.me.film
                 && !story.me.pause && !story_reading() && !story.peer.pause
                 && recent(campaign->now, story.rx, SUPPLY_PEER_MS);
    bool survivor = awake && story.peer.down;

    for (unsigned i = 0; i < STATIONS; i++) {
        unsigned bit = 1u << i;
        if (!(mask & bit))
            continue;
        SupplyWatch *watch = &station[i];
        enum SupplyStage previous = supply_stage(before, i);
        enum SupplyStage partner = supply_stage(peer, i);
        bool consumed = atomic_load(&watch->requested) == token;
        if (atomic_load(&watch->finished) == token && !(story.input.supplied & bit)) {
            story.input.supplied |= bit;
            trace(campaign, "story.supply", story.me.live, i + 1,
                  atomic_load(&watch->original) == token);
        }
        if (consumed) {
            if (!(story.input.admitted_station & bit)) {
                story.input.admitted_station |= bit;
                trace(campaign, "story.supply-tap", story.me.live, i + 1,
                      atomic_load(&watch->single) == token ? 3 : 2);
            }
            /* Preserve a real paired receipt through the first movie.
               A survivor's solo interaction is not a second vote. */
            if (atomic_load(&watch->single) != token)
                next |= supply_bits(SUPPLY_CONSUMED, i);
            atomic_store(&watch->armed, 0);
            atomic_store(&watch->permit, 0);
            continue;
        }
        if (clear)
            atomic_store(&watch->original, 0);
        uint64_t handle = atomic_load(&watch->handle);
        bool pressed = handle && atomic_load(&watch->observed) == token
                       && atomic_load(&watch->original) == token;
        bool poll = pressed && recent(now, atomic_load(&watch->when), SUPPLY_POLL_MS);
        bool paired = awake && linked && !story.peer.down;

        /* Read the previous offer before publishing a new one. Otherwise a
           first local press could act as its own second observation. */
        if (!pressed || partner == SUPPLY_ABSENT || story.peer.down || campaign->peer_down)
            atomic_store(&watch->offered, 0);
        SupplyDecision decision = supply_decide((SupplyEvidence){
            .previous = previous,
            .peer = partner,
            .pressed = pressed,
            .polling = poll,
            .paired = paired,
            .may_finish = awake && !story.peer.down && !campaign->peer_down,
            .offered_before = handle && atomic_load(&watch->offered) == handle,
        });
        if (decision.stage == SUPPLY_OFFERED && !decision.finishing)
            atomic_store(&watch->offered, handle);
        if (pressed && previous == SUPPLY_ABSENT)
            trace(campaign, "story.supply-tap", story.me.live, i + 1, 1);
        if (decision.stage == SUPPLY_PRESSED && partner == SUPPLY_ABSENT && paired && !survivor) {
            story.cue = CUE_WAIT_SUPPLY;
            say("Resupply ready. Waiting for your wingmate to interact.");
        } else if (!pressed && partner == SUPPLY_PRESSED && paired) {
            story.cue = CUE_SUPPLY;
            say("Wingmate ready. Use Interact at the same resupply point.");
        }
        next |= supply_bits(decision.stage, i);
        atomic_store(&watch->permit, decision.grant ? handle : 0);
        atomic_store(&watch->solo, survivor ? token : 0);
        atomic_store(&watch->until, now + SUPPLY_PERMIT_MS);
        bool listening = paired || survivor || decision.finishing;
        atomic_store(&watch->armed, listening ? token : 0);
    }
    if (before != next) {
        trace(campaign, "story.station", story.me.live, next, peer);
        story.me.supply = next;
        story.urgent = true;
    }
}
