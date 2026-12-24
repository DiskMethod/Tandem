#ifndef TANDEM_RESULT_TALLY_H
#define TANDEM_RESULT_TALLY_H

/* Diagnostic only: unit counts precede pricing. Do not treat a tally as credit, a vote or a reason
 * to hold either game. */
enum { TALLY_START = 1, TALLY_CLEAR, TALLY_RESULTS, TALLY_OTHER, TALLY_FOLLOW, TALLY_CYCLE };

static bool tally_read(const Campaign *campaign, uint16_t id, uint32_t units[16]) {
    TandemRead read = campaign->read;
    uintptr_t manager, ledger, record;
    uint32_t mission, again, check[16];
    if (!read || !campaign->self || !campaign->engine || !campaign->world || campaign->mission != id
        || !valid(record = campaign->self->record) || !GET(record, 0x48, mission) || mission != id
        || !GET(campaign->image, AC6_PROFILES_RVA, manager) || !GET(manager, 0x48, ledger)
        || !valid(ledger) || !field(read, ledger, 0x4c, units, sizeof check)
        || !GET(ledger, 0x4c, check) || memcmp(units, check, sizeof check)
        || !story_ptr(read, manager, 0x48, ledger)
        || !story_ptr(read, campaign->image, AC6_PROFILES_RVA, manager) || !GET(record, 0x48, again)
        || mission != again)
        return false;
    for (unsigned i = 0; i < 16; i++)
        if (units[i] > 4095)
            return false; /* refuse, never clamp */
    return true;
}

static uint64_t tally_four(const uint32_t *p) {
    return p[0] | ((uint64_t)p[1] << 12) | ((uint64_t)p[2] << 24) | ((uint64_t)p[3] << 36);
}

static void tally_trace(const Campaign *campaign, const OutcomeWork *outcome, const OutcomeWire *r,
                        uint8_t edges, unsigned start) {
    if (!campaign->report || !outcome->token || !r->stamp || !contract(r->id) || r->id >= 16384
        || (r->mode != MODE_STORY && r->mode != MODE_REPLAY))
        return;
    const uint8_t edge[] = {0, 0, ESD_CLEAR, ESD_RESULTS, ESD_OTHER, ESD_FOLLOW, ESD_CYCLE};
    if (!start && !(edges & (ESD_CLEAR | ESD_RESULTS | ESD_OTHER | ESD_FOLLOW | ESD_CYCLE)))
        return;
    uint32_t units[16];
    bool readable = campaign->epoch == outcome->epoch && tally_read(campaign, r->id, units);
    for (unsigned k = TALLY_START; k <= TALLY_CYCLE; k++) {
        if (k == TALLY_START ? !start : !(edges & edge[k]))
            continue;
        /* Full per-attempt stamp plus mission, mode and a local edge.
           No pointer, actor id, currency, inventory or save identity. */
        uint64_t tag = ((uint64_t)r->stamp << 21) | ((uint64_t)r->id << 7)
                       | ((uint64_t)(r->mode == MODE_REPLAY) << 6) | k;
        if (!readable) {
            trace(campaign, "story.untallied", tag, 0, 0);
            continue;
        }
        trace(campaign, "story.special", tag, tally_four(units), tally_four(units + 4));
        trace(campaign, "story.bounty", tag, tally_four(units + 8), tally_four(units + 12));
    }
}
#endif
