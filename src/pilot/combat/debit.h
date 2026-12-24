#ifndef TANDEM_DEBIT_H
#define TANDEM_DEBIT_H

/* AP can drop without a hit callback. Accept only a negative delta from the owning pilot's local
 * damage path. */
enum {
    CR_CHECK = 0x740cf0,
    CR_CHECK_SLOT = 0x38a9a90,
    CR_AP_STEP = 0x829720,
    CR_CONSUMER = 0x829764
};

static struct {
    uint32_t (*check)(uintptr_t, uint8_t);
    void (*change)(uintptr_t, int32_t, uint8_t, uint8_t);
    atomic_uint route[4], refused, closed, latched, mirror, native;
    uint64_t report_at;
} debit;

static unsigned debit_route(uintptr_t rva) {
    switch (rva) {
        case 0x877e11:
            return 1; /* contact price, including world/linked result paths */
        case 0x874ded:
            return 2; /* secondary damage resolution */
        case 0x869a5a:
            return 3; /* bounded damage tick */
        case 0x86b51a:
            return 4; /* Ordinary effect delta, not forced damage. */
        default:
            return 0;
    }
}

static __attribute__((used, noinline)) uint32_t debit_check(uintptr_t actor, uint8_t mode,
                                                            int32_t change, uintptr_t stack) {
    uint32_t stock = debit.check(actor, mode);
    if ((uint8_t)stock || change >= 0 || mode > 1 || !lease_open())
        return stock;
    CRPair v;
    if (!take(&v) || !v.campaign || !actor)
        return stock;
    unsigned side = actor == v.ac[0].actor ? 0u : 1u;
    const CRPilot *p = v.ac + side;
    if (!p->actor || actor != p->actor)
        return stock;
    TandemRead read = v.read;
    uintptr_t caller, source;
    if (!GET(stack, 0, caller) || caller != v.image + CR_CONSUMER || !GET(stack, 0x30, source))
        return stock;
    unsigned path = debit_route(source - v.image);
    if (!path)
        return stock;
    atomic_fetch_add_explicit(&debit.route[path - 1], 1, memory_order_relaxed);
    uint8_t policy, state;
    Vital live;
    if (!current(&v, p) || !GET(actor, 0x366, state) || (state & 0x27)
        || !vital_read(v.image, read, actor, AC6_PLAYER_TYPE, &live) || live.current <= 0
        || live.maximum != p->vital.maximum || !GET(p->data, 0x384, policy)) {
        atomic_fetch_add(&debit.refused, 1);
        return stock;
    }
    if (!side && !v.down)
        ci_note(v.stamp, path, (uint32_t)live.current, 0u - (uint32_t)change, 0, (LaunchImpact){0});
    /* The regular contact owner already borrowed a floor for this
       call. Never charge that hit twice. Ignore nonlethal chips. */
    if (change > -live.current)
        return stock;
    if (policy & 0x1f) {
        atomic_fetch_add(&debit.native, 1);
        return stock;
    }
    if (assembly_protected(v.image, read, actor)) {
        atomic_fetch_add(&debit.refused, 1);
        return stock;
    }
    CRPair fresh;
    int32_t ap;
    if (!take(&fresh) || fresh.stamp != v.stamp || !fresh.campaign || fresh.ac[side].actor != actor
        || fresh.ac[side].handle != p->handle || !current(&fresh, p) || !GET(p->data, 0x278, ap)
        || ap != live.current || !GET(p->data, 0x384, policy) || (policy & 0x1f)) {
        atomic_fetch_add(&debit.refused, 1);
        return stock;
    }
    if (side ? fresh.partner_down : (fresh.down || knockout_id() == v.stamp)) {
        atomic_fetch_add(&debit.closed, 1);
        return 1;
    }
    /* Debit through the native service once, retaining all bookkeeping.
       The nested, nonlethal debit comes from Tandem, not an allowed
       producer. Its normal pilot veto still runs; it cannot recurse.
       A zero request at 1 AP would not be a new owner proof on its own:
       the strictly negative lethal change above is essential. */
    if (live.current > 1)
        debit.change(p->data, 1 - live.current, mode, 0);
    if (!current(&fresh, p) || !GET(p->data, 0x278, ap) || ap != 1) {
        atomic_fetch_add(&debit.refused, 1);
        /* No duplicate if a local effect changed AP during the call. */
        return current(&fresh, p) && GET(p->data, 0x278, ap) && ap == live.current ? stock : 1;
    }
    if (!side) {
        if (record_ko(v.stamp, path, live.current, 0u - (uint32_t)change))
            atomic_fetch_add(&debit.latched, 1);
    } else
        atomic_fetch_add(&debit.mirror, 1);
    return 1;
}
#ifdef _WIN32
/* Win64 leaf on Tandem's own side. At the verified call the game keeps
   the signed AP delta in ESI and a 0x28-byte frame before its caller.
   Read-only arguments; no stack, code or saved-register writes. */
static __attribute__((naked, noinline)) uint32_t debit_entry(uintptr_t actor
                                                             __attribute__((unused)),
                                                             uint8_t mode __attribute__((unused))) {
    __asm__("movl %esi, %r8d\n"
            "movq %rsp, %r9\n"
            "jmp debit_check");
}
#else
static uint32_t debit_entry(uintptr_t actor, uint8_t mode) {
    return debit.check(actor, mode);
}
#endif
static void debit_report(const Campaign *campaign) {
    if (!campaign->report || cr_fresh(campaign->now, debit.report_at, 1800))
        return;
    debit.report_at = campaign->now;
    unsigned n[4];
    for (unsigned j = 0; j < 4; j++)
        n[j] = atomic_exchange(&debit.route[j], 0);
    unsigned home = atomic_exchange(&debit.latched, 0), replica = atomic_exchange(&debit.mirror, 0);
    unsigned cold = atomic_exchange(&debit.refused, 0), closed = atomic_exchange(&debit.closed, 0);
    unsigned native = atomic_exchange(&debit.native, 0);
    if (n[0] || n[1] || n[2] || n[3] || home || replica || cold || closed || native) {
        campaign->report("pilot.debit", n[0], n[1], n[2] + n[3]);
        campaign->report("pilot.debit-ko", home, replica, closed);
        if (cold || native)
            campaign->report("pilot.debit-skip", cold, native, campaign->mission);
    }
}
#endif
