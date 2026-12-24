#ifndef STATION_CONTACT_COVERAGE_TICK_H
#define STATION_CONTACT_COVERAGE_TICK_H

/* A slot can be cleared and then revalidated during a single actor pass.
   Publish the final decision only. Stamp it with the original source
   observation, not when the transport or role lease happened to wake. */
static void wc_offer(unsigned i, uint64_t handle) {
    if (!handle && !ws.protection[i])
        return;
    (void)w_resident(i);
    ws.protection[i] = handle;
    ws.coverage.changed[i / 64] |= UINT64_C(1) << (i % 64);
}

/* Streaming can turn a positive AP sample into a neutral placement
   update while a second shot is already in flight. Don't discard the
   previous same-body receipt merely for that neutral sample. This
   cannot grant a new receipt, change its timestamp, or restore one
   after a room/sweep or endpoint handoff. Hidden and terminal signals
   are never neutral. */
static bool wc_in_transit(const Campaign *campaign, unsigned i, const WLive *live,
                          const WFrame *frame) {
    const WTrack *track = w_track(i);
    return !campaign->host && !campaign->duel && campaign->engine && !frame->flags && frame->health
           && track->ref.actor && !track->ref.ac && !track->terminal && !track->inert && track->life
           && track->seen == ws.sweep && track->last_frame && track->bound_to == frame->lifetime
           && frame->key == w_slots[i] && track->authority >= track->bound && !(live->blocked & 1)
           && live->seat.actor == track->ref.actor && live->seat.status == 4 && w_playing(live)
           && frame->placement == live->spawn && frame->maximum == (uint32_t)live->ap.maximum
           && frame->base == (uint32_t)live->ap.base && ws.protection[i] == track->ref.handle
           && w_recent(campaign->now, track->authority, W_AUTH_MS)
           && wc_matches(i, track->ref.handle);
}

static void wc_commit(const Campaign *campaign, unsigned i, unsigned revision) {
    const WTrack *track = w_track(i);
    uint64_t handle = ws.protection[i];
    if (!handle || handle != track->ref.handle || track->seen != ws.sweep || track->terminal
        || track->inert || !w_recent(campaign->now, track->authority, W_AUTH_MS))
        handle = 0;
    ws.protection[i] = handle;
    wc_write(i, handle, handle ? track->authority : 0, revision);
}

static void wc_begin(void) {
    unsigned rev = atomic_load(&w_revision);
    if (ws.coverage.revision == rev)
        return;
    /* A resumed session must supply new evidence, even if the same
       local body still exists when the broad lease comes back. */
    memset(ws.protection, 0, sizeof ws.protection);
    memset(&ws.coverage, 0, sizeof ws.coverage);
    ws.coverage.revision = rev;
}

static void wc_publish(const Campaign *campaign) {
    unsigned rev = ws.coverage.revision;
    if (!atomic_load(&w_live_lease) || rev != atomic_load(&w_revision))
        return;
    if (ws.coverage.sweep != ws.sweep) {
        /* A census can remove a body without another network message.
           No per-frame map walk. Unseen rows lose authority here. */
        for (unsigned n = 0; n < ws.used; n++) {
            unsigned i = ws.source[n];
            if (ws.protection[i] || atomic_load(w_protected + i))
                wc_commit(campaign, i, rev);
        }
        ws.coverage.sweep = ws.sweep;
        memset(ws.coverage.changed, 0, sizeof ws.coverage.changed);
        return;
    }
    for (unsigned k = 0; k < W_COUNT(ws.coverage.changed); k++) {
        uint64_t bits = ws.coverage.changed[k];
        if (!bits)
            continue;
        ws.coverage.changed[k] = 0;
        while (bits) {
            unsigned i = 64 * k + (unsigned)__builtin_ctzll(bits);
            bits &= bits - 1;
            wc_commit(campaign, i, rev);
        }
    }
}
#endif
