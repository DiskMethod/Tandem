#ifndef TANDEM_CAMPAIGN_PERMIT_H
#define TANDEM_CAMPAIGN_PERMIT_H
#include "pilot/weapons/salvo.h"
#include "content/profile.h"
#include "assembly/assembly.h"
#include "world/world.h"

/* Resolve behavior and projectile in the participant's own repository. Physical archive order is
 * not a runtime index. Never accept a projectile definition from a peer. */
static inline uintptr_t cs_row(TandemRead read, uintptr_t repo, unsigned table, unsigned expected,
                               unsigned stride, int32_t id, uint32_t *actual) {
    uintptr_t dir = repo + 0x48 * table, file, res, data, again;
    uint32_t nf, bytes, count;
    uint16_t rows, format;
    if (!valid(repo) || table < 0x19 || table > 0x1c || id < 0 || !expected || expected > 4096
        || !GET(dir, 0x80, nf) || !nf || nf > 8 || !GET(dir, 0x88, file) || !GET(file, 0x80, res)
        || !GET(res, 0x80, data) || !valid(data) || !GET(data - 16, 0, bytes)
        || !GET(data - 16, 4, count) || !count || count > UINT16_MAX || !GET(data, 10, rows)
        || !GET(data, 0x2d, format) || format != 0x785 || bytes < 64 + rows * (24 + stride)
        || bytes > 8388608)
        return 0;
    /* A duplicate numeric key contributes a physical row, but not a
       second entry to AC6's sorted lookup index. Retail and Armoury
       both have two such holes in the NPC projectile index. */
    if (rows != count
        && !(table == 0x1a && rows == TD_NPC_BULLETS && count + TD_BULLET_GAPS == rows))
        return 0;
    if (rows != expected) {
        /* Only report a coherent, still attached directory. Never use the
           wrong layout for a row or relax a projectile authorization. */
        uint32_t confirmed;
        if (GET(data - 16, 4, confirmed) && confirmed == count && GET(res, 0x80, again)
            && again == data && GET(dir, 0x88, again) && again == file)
            *actual = rows;
        return 0;
    }
    *actual = rows;
    unsigned off = (bytes + 15u) & ~15u, lo = 0, hi = count;
    while (lo < hi) {
        unsigned mid = (lo + hi - 1u) / 2;
        uint32_t pair[2];
        if (!GET(data, off + mid * 8, pair))
            break;
        if (pair[0] < (uint32_t)id)
            lo = mid + 1;
        else if (pair[0] > (uint32_t)id)
            hi = mid;
        else {
            uint32_t check;
            uint64_t at;
            if (pair[1] >= rows || !GET(data, 64 + 24 * pair[1], check) || check != pair[0]
                || !GET(data, 72 + 24 * pair[1], at) || at != 64 + 24 * rows + stride * pair[1]
                || at + stride > bytes || !GET(res, 0x80, again) || again != data
                || !GET(dir, 0x88, again) || again != file)
                return 0;
            return data + at;
        }
    }
    return 0;
}

static inline uintptr_t cs_param(const Campaign *campaign, uintptr_t repo, bool npc,
                                 bool projectile, int32_t id) {
    unsigned stride = projectile ? 888u : 208u, first = projectile ? 0x19u : 0x1bu;
    unsigned rows = td_expected_rows(npc, projectile);
    uint32_t preferred = 0, other = 0;
    uintptr_t p = cs_row(campaign->read, repo, first + npc, rows, stride, id, &preferred);
    if (!p)
        p = cs_row(campaign->read, repo, first + !npc, rows, stride, id, &other);
    if (campaign->content) {
        enum TDSource domain =
            (enum TDSource)((projectile ? TD_PLAYER_SHOTS : TD_PLAYER_ACTIONS) + (unsigned)npc);
        if (preferred == rows || other == rows) {
            if (campaign->content->row[domain].seen)
                campaign_evidence(campaign, domain, 0, rows, rows);
        } else if (preferred && other) {
            unsigned opposite = td_expected_rows(!npc, projectile);
            campaign_evidence(campaign, domain, 0, rows, preferred == opposite ? other : preferred);
        }
    }
    return p;
}

static inline bool cs_loadout(const Campaign *campaign, bool remote, const CShot *shot) {
    if (assembly_expansion(campaign, remote, shot->behavior))
        return true;
    if (shot->slot >= 4 && shot->hand >= 4)
        return false;
    unsigned index = shot->slot < 4 ? shot->slot : (unsigned)shot->hand;
    if (index >= 4 || shot->hand < 0 || shot->hand >= 4 || ((shot->hand ^ index) & 1))
        return false;
    /* The assembly module validates a changed arm selector against its
       actual live bay. A stowed weapon alone is not a firing credential. */
    return assembly_behavior(campaign, remote, index, shot->behavior);
}

static inline bool cs_permit(const Campaign *campaign, const CShot *shot, bool remote,
                             LaunchPermit *out, uintptr_t *owner, uint64_t *handle) {
    if (!cs_valid(shot) || !campaign->engine || !campaign->pin || !campaign->guest
        || !campaign->synced)
        return false;
    bool npc = shot->actor != CS_PILOT;
    TandemRead read = campaign->read;
    uintptr_t repo, current;
    if (!GET(campaign->image, 0x4e27300, repo) || !repo || repo != campaign->pin->repository
        || (npc && remote == campaign->host) || (!npc && !cs_loadout(campaign, remote, shot)))
        return false;
    for (unsigned variant = 0; variant <= (unsigned)npc; variant++) {
        bool use_npc = npc && !variant;
        uintptr_t b = cs_param(campaign, repo, use_npc, false, shot->behavior);
        int32_t derived;
        uint8_t kind;
        uint32_t check;
        if (!b || !GET(b, 13, kind) || kind != 1 || !GET(b, 16, derived) || derived < 1
            || derived >= 1000000000 || cs_tag(shot->behavior, derived) != shot->match)
            continue;
        uintptr_t row = cs_param(campaign, repo, use_npc, true, derived);
        if (!row || !GET(row, 4, check) || check >= 1000000000u
            || !GET(campaign->image, 0x4e27300, current) || current != repo)
            continue;
        LaunchPermit result = {.behavior = shot->behavior,
                               .projectile = derived,
                               .dummy = shot->dummy,
                               .attack = -1,
                               .which = 0,
                               .alternate = -1,
                               .node = shot->node,
                               .lock = shot->hand,
                               .port = shot->port,
                               .hand = shot->slot};
        if (npc) {
            if (!world_projectile(campaign, shot->actor, &result, owner, handle))
                continue;
        } else {
            *owner = remote ? campaign->guest->actor : campaign->self->actor;
            *handle = remote ? campaign->guest->handle : campaign->pin->local_handle;
        }
        if (GET(*owner, 8, current) && current == *handle && (uint32_t)current != UINT32_MAX) {
            *out = result;
            return true;
        }
    }
    return false;
}
#endif
