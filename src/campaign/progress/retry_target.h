#ifndef TANDEM_DUO_RETRY_TARGET_H
#define TANDEM_DUO_RETRY_TARGET_H
#include "content/overhauls/common/layout.h"
#include "content/tables/campaign/retry_starts.inc"
_Static_assert(sizeof retry_starts / sizeof *retry_starts == CONTRACTS,
               "campaign retry destinations");

/* Included by the story backend after the retail readers. Local only;
   these identities and map records are never sent to a peer. */
typedef struct {
    uintptr_t flow, profiles, record;
    uint32_t cell, marker;
} RetryTarget;

/* AC6 can clear the old checkpoint before resolving its destination. Validate the physical cell
 * first. An archive member number is not a runtime index. */
static uint32_t verified_cell(const Campaign *campaign, uint16_t id, uint16_t mst, uint32_t decimal,
                              uint8_t variant) {
    TandemRead read = campaign->read;
    uintptr_t repo, file, resource, data;
    uint32_t slots, bytes, count;
    uint16_t rows, format;

    enum {
        DIR = 0x91 * 0x48,
        ENTRIES = TD_MISSIONS,
        BYTES = TD_MISSION_BYTES,
        PAD = (BYTES + 15) & ~15
    };

    if (!GET(campaign->image, 0x4e27300, repo) || !GET(repo, DIR + 0x80, slots) || !slots
        || slots > 8 || !GET(repo, DIR + 0x88, file) || !GET(file, 0x80, resource)
        || !GET(resource, 0x80, data) || !valid(data) || !GET(data - 16, 0, bytes) || bytes < BYTES
        || bytes > PAD || !GET(data - 16, 4, count) || count != ENTRIES || !GET(data, 10, rows)
        || rows != count || !GET(data, 0x2d, format) || format != 0x0785)
        return 0;
    unsigned lo = 0, hi = count;
    while (lo < hi) {
        unsigned mid = (lo + hi - 1) / 2;
        uint32_t entry[2];
        if (!GET(data, PAD + mid * 8, entry))
            return 0;
        if (entry[0] < id)
            lo = mid + 1;
        else if (entry[0] > id)
            hi = mid;
        else {
            uint32_t key, number;
            uint64_t offset;
            uint16_t script;
            uint8_t type, alt;
            if (entry[1] >= count || !GET(data, 64 + 24 * entry[1], key) || key != id
                || !GET(data, 72 + 24 * entry[1], offset)
                || offset != 64 + 24 * count + 352 * entry[1] || offset + 352 > bytes
                || !GET(data, offset + 4, script) || script != mst || !GET(data, offset + 8, number)
                || number != decimal || !GET(data, offset + 20, type) || type
                || !GET(data, offset + 21, alt) || alt != variant
                || !story_ptr(read, resource, 0x80, data) || !story_ptr(read, file, 0x80, resource)
                || !story_ptr(read, repo, DIR + 0x88, file)
                || !story_ptr(read, campaign->image, 0x4e27300, repo))
                return 0;
            return (number / 1000000u << 24) | (number / 10000u % 100 << 16)
                   | (number / 100u % 100 << 8) | (number % 100);
        }
    }
    return 0;
}

static uint32_t restart_cell(const Campaign *campaign, uint16_t id) {
    const Contract *x = contract(id);
    if (!x || retry_starts[x - contracts].mission != id)
        return 0;
    return verified_cell(campaign, id, areas[x->area].mst,
                         retry_starts[x - contracts].prefix * 10000u, x->alt);
}

/* Recheck the local player, profile state and current owner at both readiness and invocation. A
 * pending selection invalidates a previously valid destination. */
static bool retry_target(const Campaign *campaign, uint16_t id, uint16_t marker, uint32_t cell,
                         RetryTarget *result) {
    TandemRead read = campaign->read;
    const Area *area = story_map(id);
    uintptr_t holder, head, node, buffer;
    int32_t queued, live;
    uint8_t end;
    Vital pilot;
    RetryTarget t = {.record = campaign->self->record};
    if (!area || !result || campaign->self->mission != id || !GET(t.record, 0x48, live)
        || live != id
        || !vital_read(campaign->image, read, campaign->self->actor, AC6_PLAYER_TYPE, &pilot)
        || !pilot.current || !GET(campaign->image, AC6_FLOW_RVA, t.flow)
        || !GET(t.flow, AC6_SELECTION, queued) || queued > 0 || !GET(t.flow, 0xe98, buffer)
        || (buffer && !valid(buffer)) || !GET(campaign->image, AC6_PROFILES_RVA, t.profiles)
        || !GET(t.profiles, 0x80, holder) || !GET(holder, 8, head) || !GET(head, 8, node)
        || !GET(node, 0x19, end) || end > 1 || !story_ptr(read, holder, 8, head)
        || !story_ptr(read, t.profiles, 0x80, holder))
        return false;
    if (marker) {
        t.cell = cell;
        t.marker = story_map_base(area) + marker;
    } else
        t.cell = restart_cell(campaign, id);
    if (!t.cell || t.cell == UINT32_MAX
        || !story_ptr(read, campaign->image, AC6_PROFILES_RVA, t.profiles)
        || !story_ptr(read, campaign->image, AC6_FLOW_RVA, t.flow) || !GET(t.record, 0x48, live)
        || live != id)
        return false;
    *result = t;
    return true;
}

static bool same_retry_target(const RetryTarget *a, const RetryTarget *b) {
    return a->flow == b->flow && a->profiles == b->profiles && a->record == b->record
           && a->marker == b->marker && a->cell == b->cell;
}

/* Diagnostic only. AC6 can already have consumed a request. Never issue
   another one or reuse a character pointer on the strength of this read. */
static unsigned retry_queue(const Campaign *campaign, const RetryTarget *t, uint16_t id) {
    TandemRead read = campaign->read;
    uint8_t pending;
    uint32_t cell, marker, mission;
    if (!story_ptr(read, campaign->image, AC6_FLOW_RVA, t->flow) || !GET(t->flow, 0x10, pending)
        || pending != 1 || !GET(t->flow, 0x14, cell) || !GET(t->flow, AC6_SELECTION, mission)
        || !GET(t->flow, 0xb4, marker) || !story_ptr(read, campaign->image, AC6_FLOW_RVA, t->flow))
        return 0;
    return cell == t->cell && marker == t->marker && mission == id ? 1 : 2;
}
#endif
