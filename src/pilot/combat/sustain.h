#ifndef TANDEM_SUSTAIN_H
#define TANDEM_SUSTAIN_H

/* Only persistent movement rows independently identified on both 384-row
   graphs. A matching ordinal, short state code or speed by itself is NOT
   an authorization. Never reconstruct launch, landing, recoil, melee,
   impact, collapse, weapons or part lanes from a periodic reference. */
static bool sustain_gait(unsigned row, unsigned code) {
    unsigned id = code & 65535u, type = code >> 16;
    switch (row) {
        case 1:
            return id == 2 && !type;
        case 25:
            return id == 26 && type == 14;
        case 80:
        case 81:
            return id == row + 1 && type == 125;
        case 89:
            return id == 90 && type == 138;
        case 163:
        case 164:
        case 177:
        case 178:
            return id == row + 5 && type == 7;
        case 170:
        case 171:
        case 175:
        case 176:
            return id == row + 5 && type == 37;
        case 195:
            return id == 200 && type == 6;
        case 221:
        case 222:
            return id == row + 12 && type == 130;
        case 227:
            return id == 239 && !type;
        default:
            return false;
    }
}

static bool sustain_reference(const Campaign *campaign, CGestures *gestures, CAction *copy) {
    uint32_t ordinal = gestures->gait.ordinal;
    if (!gestures->watching || !campaign->down || campaign->peer_down || !campaign->synced
        || !ordinal || gestures->rx[0] != ordinal || gestures->retired[0] >= ordinal
        || gestures->restored == ordinal) {
        gestures->drift = 0;
        return false;
    }
    uint64_t newest = 0, sample = gestures->last_sample;
    for (unsigned j = 0; j < gestures->count; j++) {
        const CQueued *q = &gestures->waiting[j];
        for (unsigned k = 0; k < q->pulse.n; k++) {
            const CAction *e = q->pulse.change + k;
            if (e->group != CG_BODY)
                continue;
            if (e->ordinal > ordinal) {
                gestures->drift = 0;
                return false;
            }
            if (!q->periodic || e->ordinal != ordinal || e->state != gestures->gait.state
                || e->label != gestures->gait.label || q->due > campaign->now
                || campaign->now - q->due > 110 || campaign->now < q->at
                || campaign->now - q->at > 360 || q->at < gestures->view_from || q->sample <= sample
                || q->due <= gestures->last_probe || q->due <= newest)
                continue;
            *copy = *e;
            newest = q->due;
            sample = q->sample;
        }
    }
    if (!newest)
        return false;
    if (gestures->last_probe && newest - gestures->last_probe > 750)
        gestures->drift = 0;
    gestures->last_probe = newest;
    gestures->last_sample = sample;
    return true;
}

static int sustain_row(const Campaign *campaign, CGestures *gestures, const CActor *ac,
                       const CAction *e) {
    NativeActionRow local = {0};
    TandemActionView id = {0};
    TandemRead read = campaign->read;
    uint32_t here, expected;
    if (!graph(campaign, ac, CG_BODY, 0, 0, &id, &local) || local.rows != 384 || local.pending != -1
        || local.pulse || !GET(id.data, 0x100 + 0xa0 * (unsigned)local.row, here)
        || !sustain_gait((unsigned)local.row, here)) {
        gestures->drift = 0;
        return -1;
    }
    ++gestures->examined;
    if (!gestures->frozen && label(local.rows, (unsigned)local.row, here) == e->label) {
        gestures->drift = 0;
        return -1;
    }
    int row = resolve(campaign, ac, e);
    if (row < 0 || !GET(id.data, 0x100 + 0xa0 * (unsigned)row, expected)
        || !sustain_gait((unsigned)row, expected) || label(384, (unsigned)row, expected) != e->label
        || (row == local.row && (!gestures->frozen || row == 1))) {
        gestures->drift = 0;
        return -1;
    }
    ++gestures->diverged;
    /* Two independently timed references, not two passes over one
       packet. A missed receipt stays retired. At most one renewal for
       this continuously held state even when the engine ignores it. */
    if (!gestures->drift || campaign->now < gestures->drift
        || campaign->now - gestures->drift > 780) {
        gestures->drift = campaign->now;
        return -1;
    }
    if (campaign->now - gestures->drift < 175)
        return -1;
    NativeActionRow after = {0};
    TandemActionView seen = {0};
    if (!graph(campaign, ac, CG_BODY, 0, 0, &seen, &after) || memcmp(&seen, &id, sizeof id)
        || after.row != local.row || after.pending != -1 || after.pulse
        || !tandem_action_owner(campaign->image, read, ac->act, ac->actor, 0x37ff2d8))
        return -1;
    return row;
}
#endif
