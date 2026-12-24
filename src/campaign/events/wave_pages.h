#ifndef TANDEM_STORY_WAVE_PAGES_H
#define TANDEM_STORY_WAVE_PAGES_H

/* The first 192 independent observations stay in StoryFrame. Further
   pages form one complete optional snapshot, never an action queue.
   Lost, stale and reordered snapshots cannot refresh an echo. */
enum { WAVE_FRESH_MS = 340 };

static bool wave_any(const WaveWire *page) {
    for (unsigned i = 0; i < WAVE_WORDS; i++)
        if (page->called[i])
            return true;
    return false;
}

static bool wave_receive(const Campaign *campaign, const void *data, size_t n) {
    const size_t header = offsetof(WaveExtension, pages);
    if (!campaign || !data || n < header || n > sizeof(WaveExtension))
        return false;
    WaveExtension packet = {0};
    memcpy(&packet, data, n);
    const Area *area = story_map(packet.mission);
    const WaveSpan *s = wave_span(area);
    if (!s || !wave_tail(s) || wave_tail(s) > WAVE_EXT || packet.mask >> wave_tail(s)
        || packet.count != __builtin_popcountll(packet.mask)
        || n != header + packet.count * sizeof(WaveWire) || packet.table != STORY_SCHEMA
        || packet.version != STORY_VERSION || !packet.sequence || !packet.stamp || !packet.room
        || packet.room != campaign->room || !packet.host || !packet.wing || !packet.ticket
        || !packet.scene)
        return false;
    unsigned cursor = 0;
    for (unsigned j = 0; j < wave_tail(s); j++)
        if (packet.mask & (UINT64_C(1) << j)) {
            unsigned left = s->length - (j + 1u) * WAVE_PAGE;
            const WaveWire *page = &packet.pages[cursor++];
            if (!wave_any(page) || !wave_page_valid(page, left))
                return false;
        }
    if (!ed_live(campaign) || packet.mission != campaign->mission
        || packet.ticket != story.me.duo.ticket
        || packet.host != (campaign->host ? campaign->epoch : campaign->peer_epoch)
        || packet.wing != (campaign->host ? campaign->peer_epoch : campaign->epoch)
        || packet.scene != campaign->scene || bridge_area(story.input.token) != area)
        return true;
    WaveOverflow *extra = &story.input.waves.extra;
    uint64_t observed = ed_observed_at(campaign, packet.stamp, WAVE_FRESH_MS);
    if (!observed || packet.stamp <= extra->source
        || (extra->sequence && (int32_t)(packet.sequence - extra->sequence) <= 0))
        return true;
    extra->received = observed;
    extra->source = packet.stamp;
    extra->sequence = packet.sequence;
    /* This is a complete snapshot. An omitted page clears its previous
       evidence immediately. It never inherits the new packet's freshness. */
    cursor = 0;
    for (unsigned j = 0; j < wave_tail(s); j++)
        extra->remote[j] =
            (packet.mask & (UINT64_C(1) << j)) ? packet.pages[cursor++] : (WaveWire){0};
    return true;
}

static void wave_extend(const Campaign *campaign, const StoryFrame *frame) {
    if (!WAVE_EXT || !frame->live)
        return;
    const WaveSpan *span = wave_span(story_map(frame->live));
    unsigned count = wave_tail(span);
    if (!count || count > WAVE_EXT || !campaign->send || !ed_live(campaign)
        || frame->live != campaign->mission || !frame->seq || !frame->duo.ticket)
        return;
    WaveExtension packet = {.room = campaign->room,
                            .host = campaign->host ? campaign->epoch : campaign->peer_epoch,
                            .wing = campaign->host ? campaign->peer_epoch : campaign->epoch,
                            .ticket = frame->duo.ticket,
                            .stamp = campaign->now,
                            .table = STORY_SCHEMA,
                            .scene = campaign->scene,
                            .sequence = frame->seq,
                            .mission = frame->live,
                            .version = STORY_VERSION};
    WaveOverflow *extra = &story.input.waves.extra;
    for (unsigned j = 0; j < count; j++)
        if (wave_any(extra->local + j)) {
            packet.mask |= UINT64_C(1) << j;
            packet.pages[packet.count++] = extra->local[j];
        }
    /* No idle traffic. Withdraw a previously sent tail over the remaining
       receive lease; a lost withdrawal cannot prolong that lease. */
    if (!packet.count && !recent(campaign->now, extra->last_nonempty, WAVE_FRESH_MS))
        return;
    if (campaign->send(WAVE_PACKET, &packet,
                       offsetof(WaveExtension, pages) + packet.count * sizeof(WaveWire), false)
        && packet.count)
        extra->last_nonempty = campaign->now;
}

typedef struct {
    const WaveWire *wire;
    uint32_t seq;
} WavePeer;

static inline WavePeer wave_remote(const StoryFrame *peer, const WaveOverflow *extra, unsigned page,
                                   bool fresh, bool wider) {
    static const WaveWire quiet = {0};
    if (!fresh || (page && !wider))
        return (WavePeer){&quiet, 0};
    return page ? (WavePeer){extra->remote + page - 1, extra->sequence}
                : (WavePeer){&peer->waves, peer->seq};
}
#endif
