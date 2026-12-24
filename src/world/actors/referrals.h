#ifndef TANDEM_REFERRALS_H
#define TANDEM_REFERRALS_H

/* Referred damage links a controller to a separate recipient. The game prices the parent hit and
 * passes a borrowed result to the child. Never price or apply that hit twice. */
enum { W_REFER_CALLER = 0x86fe7a };

typedef struct {
    uint16_t source, target, mst, controller, component, bar;
} WReferral;

#if TD_GAMEPLAY == 1
#include "content/overhauls/armoury/referrals.inc"
#elif TD_GAMEPLAY == 2
#include "content/overhauls/inferno/referrals.inc"
#else
#include "content/tables/world/referrals.inc"
#endif

typedef struct {
    WRef endpoint;
    const WReferral *rule;
    uintptr_t original, source;
    uint64_t expires;
    uint32_t revision;
    int32_t ap, impact, assist;
    bool seen;
} WForward;

static _Thread_local WForward *w_forward;
static atomic_uint w_referred[W_COUNT(w_referrals)][6];

static void w_referral_note(const WReferral *r, unsigned offset) {
    atomic_fetch_add_explicit(&w_referred[r - w_referrals][offset], 1, memory_order_relaxed);
}

static void w_referral_report(const Campaign *campaign) {
    if (!campaign->report || !campaign->host)
        return;
    for (unsigned j = 0; j < W_COUNT(w_referrals); j++) {
        unsigned total[6];
        for (unsigned k = 0; k < 6; k++)
            total[k] = atomic_exchange(&w_referred[j][k], 0);
        /* Each row is bounded to one reporting window. No handles, hit
           records, per-player identifiers or memory addresses. */
        if (total[0] || total[1] || total[2]) {
            campaign->report("npc.referral", w_referrals[j].target, total[0], total[1]);
            campaign->report("npc.referral-ap", w_referrals[j].target, total[2], total[3]);
        }
        if (total[4] || total[5])
            campaign->report("npc.referral-skip", w_referrals[j].target, total[4], total[5]);
    }
}

static bool w_unreferred(TandemRead read, uintptr_t hit) {
    uint8_t flag;
    return GET(hit, 0x288, flag) && !flag && GET(hit, 0x294, flag) && !(flag & 8);
}

static const WReferral *w_referral(const WLease *local, const Campaign *campaign, const WArea *area,
                                   unsigned index, uint64_t link, WRef *out) {
    if (w_forward || (uint32_t)link == UINT32_MAX)
        return NULL;
    const WRoute *route = w_route(local->mission);
    for (unsigned j = 0; route && j < W_COUNT(w_referrals); j++) {
        const WReferral *r = w_referrals + j;
        if (r->source != index || r->mst != route->mst)
            continue;
        const WProxy *proxy = w_proxy(r->target);
        WLive live;
        if (!proxy || proxy->mst != r->mst || proxy->entity != r->component || proxy->bar != r->bar
            || w_probe_endpoint(campaign, area, proxy, out, &live) != WE_OK || out->handle != link
            || !w_playing(&live) || (live.blocked & 1)
            || atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire)) {
            w_referral_note(r, 4);
            return NULL;
        }
        bool found = wc_matches(r->target, link);
        atomic_flag_clear_explicit(&w_guard, memory_order_release);
        if (found && w_area_same(campaign->image, campaign->read, &local->maps, area))
            return r;
        w_referral_note(r, 4);
        return NULL;
    }
    return NULL;
}

static bool w_read_cost(TandemRead read, uintptr_t hit, WForward *p) {
    return GET(hit, 0x248, p->ap) && GET(hit, 0x25c, p->impact) && GET(hit, 0x260, p->assist);
}

static bool w_inherited(TandemRead read, uintptr_t caller, const WRef *endpoint, uintptr_t source,
                        uintptr_t hit, unsigned revision) {
    WForward *p = w_forward;
    uint8_t flags;
    uintptr_t origin;
    WForward handed;
    if (!p || p->seen || p->source != source || p->original == hit || p->revision != revision
        || caller != w_image + W_REFER_CALLER || w_clock() >= p->expires
        || !w_same_ref(&p->endpoint, endpoint) || !GET(hit, 0x294, flags) || !(flags & 8)
        || !GET(hit, 0x1e8, origin) || origin != source || !w_read_cost(read, hit, &handed)
        || handed.ap != p->ap || handed.impact != p->impact || handed.assist != p->assist)
        return false;
    return true;
}
#endif
