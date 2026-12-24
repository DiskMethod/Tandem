#ifndef TANDEM_MARKERS_H
#define TANDEM_MARKERS_H
#include "runtime/context.h"
#include "network/flow.h"

/* Report IDs use the fixed Steam endpoint bit, not campaign leadership.
   A local enqueue is not a receipt. A reply means the other game saw the
   mark, not that the disk has been flushed. No wall-clock sync required. */
enum { MARK_WINDOW = 5000, MARK_SLOTS = 16 };

typedef struct {
    uint64_t room, at;
    uint32_t id;
} MarkReceipt;

typedef struct {
    uint32_t sequence;
    MarkReceipt pending[MARK_SLOTS];
} MarkLog;

static inline void mark_tick(MarkLog *log, const Campaign *campaign) {
    for (unsigned i = 0; i < MARK_SLOTS; i++) {
        MarkReceipt *r = &log->pending[i];
        if (!r->id)
            continue;
        if (r->room == campaign->room && campaign->now >= r->at
            && campaign->now - r->at < MARK_WINDOW)
            continue;
        campaign->report("mark.unconfirmed", r->id, campaign->mission, 0);
        if (r->room == campaign->room && (r->id & 0x7fffffffu) == log->sequence)
            campaign->notice("Local report marked. No reply from wingmate.", 2600);
        *r = (MarkReceipt){0};
    }
}

static inline uint32_t mark_now(MarkLog *log, const Campaign *campaign, bool opener) {
    if (++log->sequence >= 0x80000000u)
        log->sequence = 1;
    uint32_t id = log->sequence | (opener ? 0x80000000u : 0u);
    campaign->report("player.mark", id, campaign->mission, campaign->synced);
    if (campaign->linked && campaign->room && campaign->send(TC_MARK, &id, sizeof(id), true)) {
        log->pending[id % MARK_SLOTS] = (MarkReceipt){campaign->room, campaign->now, id};
        campaign->notice("Report marked. Waiting for wingmate.", 1600);
    } else
        campaign->notice("Local report marked.", 1800);
    return id;
}

static inline bool mark_receive(MarkLog *log, const Campaign *campaign, const TcHead *header,
                                const void *data) {
    if (!campaign->linked || !campaign->room || !header->reliable || header->bytes != 4 || !data)
        return false;
    uint32_t id;
    memcpy(&id, data, sizeof(id));
    if (!(id & 0x7fffffffu))
        return false;
    if (header->kind == TC_MARK) {
        if ((id >> 31) != header->host)
            return false;
        campaign->report("partner.mark", id, campaign->mission, campaign->synced);
        campaign->send(TC_MARK_ACK, &id, sizeof(id), true);
        return true;
    }
    if (header->kind != TC_MARK_ACK || (id >> 31) == header->host)
        return false;
    MarkReceipt *r = &log->pending[id % MARK_SLOTS];
    if (id != r->id || r->room != campaign->room || campaign->now < r->at
        || campaign->now - r->at >= MARK_WINDOW)
        return true;
    campaign->report("mark.received", id, campaign->now - r->at, campaign->mission);
    *r = (MarkReceipt){0};
    if ((id & 0x7fffffffu) == log->sequence)
        campaign->notice("Wingmate received your mark.", 2300);
    return true;
}
#endif
