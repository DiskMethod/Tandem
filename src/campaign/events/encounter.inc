/* Read flags, recover a late entry and reconcile active encounter predicates. */
/* Read-only receipts. The local field controller owns progression. Map
   bits corroborate an observed input; they are not instructions to set a
   flag. In particular an item-event bit is NOT inventory credit. */
static void sample_flags(const Campaign *campaign, const Area *area) {
    Inputs *inputs = &story.input;
    if (!campaign->read || !campaign->world || !area->n_flag
        || recent(campaign->now, inputs->poll, 40))
        return;
    inputs->poll = campaign->now;
    for (unsigned n = 0; n < 6 && n < area->n_flag; n++) {
        unsigned i = inputs->cursor++ % area->n_flag;
        uint32_t id = story_map_base(area) + observed_flags[area->flag + i];
        int v = tandem_flag(campaign->image, campaign->read, id);
        uint64_t bit = UINT64_C(1) << (i % 64);
        uint64_t *known = &story.me.known[i / 64], *on = &story.me.on[i / 64];
        if (v == 1)
            *on |= bit;
        else
            *on &= ~bit;
        if (v == UNKNOWN)
            *known &= ~bit;
        else
            *known |= bit;
    }
}

static bool event_done(const StoryFrame *frame, const Area *area, uint16_t event) {
    for (unsigned i = 0; i < area->n_flag; i++) {
        unsigned k = observed_flags[area->flag + i];
        if (k == event)
            return !!(frame->on[i / 64] & (UINT64_C(1) << (i % 64)));
        if (k > event)
            break;
    }
    return false;
}

static void recover_entrance(const Campaign *campaign, const InputRule *rule, unsigned i) {
    /* Unlike a late event-bit write, this cannot wake a missing event,
       skip another condition or jump ahead. AC6 must be evaluating that
       exact authored entrance on this screen, in this attempt. */
    Inputs *inputs = &story.input;
    bool door = rule->kind == ASSET_BUTTON;
    if (!rule->witness || rule->witness > FLAG_WORDS * 64 || (!door && campaign->host)
        || inputs->recovered[i])
        return;
    /* An asset witness is the latch ordinal, not the event ordinal.
       Only a locally waiting button may consume the resulting pulse. */
    if (door
        && (!event_done(&story.peer, story_map(campaign->mission), rule->event)
            || event_done(&story.me, story_map(campaign->mission), rule->event))) {
        inputs->witness_at[i] = 0;
        return;
    }
    unsigned j = rule->witness - 1, word = j / 64;
    uint64_t bit = UINT64_C(1) << (j % 64);
    if (!campaign->world || !story.peer.focus || story.me.film || story.peer.film
        || !(story.me.known[word] & bit) || (story.me.on[word] & bit)
        || !(story.peer.on[word] & bit) || !recent(campaign->now, story.rx, 550)) {
        inputs->witness_at[i] = 0;
        return;
    }
    if (!inputs->witness_at[i])
        inputs->witness_at[i] = campaign->now;
    if (recent(campaign->now, inputs->witness_at[i], 1600)
        || recent(campaign->now, inputs->lease[i], 5000)
        || recent(campaign->now, inputs->last[i], 5000))
        return;
    inputs->recovered[i] = true;
    inputs->lease[i] = campaign->now;
    atomic_store(&bridge.permit[i], inputs->token);
    trace(campaign, "story.witness", story.me.live, rule->event, i);
}

static bool sc_phase(const Campaign *, const InputRule *, unsigned, unsigned, uint32_t);

static void encounter_tick(const Campaign *campaign, const Area *area) {
    const TDEncounter *policy = td_encounter(campaign->mission);
    if (!policy || policy->area != area->mst)
        return;
    Inputs *inputs = &story.input;
    uint64_t token = inputs->token;
    bool paired = campaign->engine && campaign->world && campaign->synced && campaign->guest
                  && !story.me.film && !story.peer.film;
    bool ready = paired && world_encounter(campaign);
    /* A single missed map read is not a unilateral success. Only an
       already armed guest may retain an existing local wait. No new
       authorizations or negative evidence during the gap. */
    bool brief = paired && !ready && atomic_load(&bridge.encounter) == token
                 && recent(campaign->now, inputs->ledger.verified, EP_BRIEF);
    atomic_store(&bridge.encounter, (ready || brief) && !campaign->host ? token : 0);
    inputs->phase_live = ready ? campaign->now : 0;
    if (!ready || !area->n_input)
        return;
    EpBinding owner = {0};
    if (!campaign->host && ep_owner(&story.peer))
        inputs->ledger.sender = ep_owner(&story.peer);
    ep_sample_owner(campaign, area, &owner);
    unsigned checks = 0, last_object = 0;
    bool shield = false;
    bool present = false;
    for (unsigned k = 0; k < area->n_input && checks < 6; k++) {
        unsigned i = inputs->phase_cursor++ % area->n_input;
        const InputRule *rule = &sensors[area->input + i];
        if (!story_encounter(rule->kind) || phase_member(rule) || !td_permits(policy, area->mst, i))
            continue;
        uint64_t cycle = atomic_load(&bridge.cycle[i]);
        if ((cycle >> 8) != token || !(cycle & 255))
            continue;
        unsigned n = cycle & 255;
        bool expired = false;
        if (campaign->host) {
            if (n <= story.me.hit[i] || atomic_load(&bridge.positive[i]) != cycle)
                continue;
        } else {
            if (atomic_load(&bridge.passed[i]) == cycle
                || atomic_load(&bridge.native_only[i]) == cycle)
                continue;
            unsigned h = story.peer.hit[i];
            bool grant = h >= n && h - n < 8 && (story.peer.cycles[i] & (1u << (h - n)));
            if (grant && ep_rule(rule) && campaign->step)
                grant = sc_phase(campaign, rule, i, n, owner.readable ? owner.life : 0);
            if (grant && ep_rule(rule) && inputs->ledger.sender
                && inputs->ledger.sender != ep_bind(&owner, campaign, rule->object)) {
                /* A known replacement cannot inherit a prior grant.
                   On a terminal body, a genuinely local success may
                   still pass the independent world_event check. */
                grant = !owner.readable && atomic_load(&bridge.positive[i]) == cycle;
            }
            if (atomic_load(&bridge.positive[i]) == cycle) {
                if (inputs->held[i] != n) {
                    inputs->held[i] = (uint8_t)n;
                    inputs->holding_since[i] = campaign->now;
                    inputs->evidence[i] = (EpEvidence){0};
                    if (!grant && ep_rule(rule) && atomic_load(&bridge.phase[i].waiting) == cycle)
                        inputs->evidence[i].life = ep_bind(&owner, campaign, rule->object);
                }
                expired = !recent(campaign->now, inputs->holding_since[i], EP_FALLBACK);
                if (!grant) {
                    if (!ep_renew(campaign, &owner, rule, i, cycle) && expired)
                        ep_fallback(campaign, rule, i, cycle);
                    continue;
                }
            }
            if (!grant)
                continue;
        }
        if (last_object != rule->object || shield != (rule->kind == BOSS_SHIELD)) {
            last_object = rule->object;
            shield = rule->kind == BOSS_SHIELD;
            present = shield ? world_event_shield(campaign, last_object)
                             : world_event(campaign, last_object);
            checks++;
        }
        if (campaign->host && ep_rule(rule)) {
            if (!ep_keep_pulse(campaign, i, cycle, owner.readable ? owner.life : 0, present))
                continue;
            if (owner.readable)
                inputs->ledger.published = owner.life;
        } else if (!present) {
            if (campaign->host) {
                uint64_t old = cycle;
                atomic_compare_exchange_strong(&bridge.positive[i], &old, 0);
            } else if (expired)
                ep_fallback(campaign, rule, i, cycle);
            continue;
        }
        if (campaign->host) {
            unsigned skip = n - story.me.hit[i];
            uint8_t previous = skip < 8 ? (uint8_t)(story.me.cycles[i] << skip) : 0;
            story.me.cycles[i] = previous | 1;
            story.me.hit[i] = (uint8_t)n;
            if (ep_rule(rule) && campaign->step)
                (void)sc_phase(campaign, rule, i, n, owner.readable ? owner.life : 0);
            story.urgent = true;
        } else
            atomic_store(&bridge.passed[i], cycle);
        trace(campaign, "story.phase", rule->event, rule->slot, n);
        if (ep_rule(rule))
            trace(campaign, "story.phase-key", i, rule->kind, n);
    }
}
