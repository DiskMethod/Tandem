#ifndef TANDEM_STORY_RETIRE_READER_H
#define TANDEM_STORY_RETIRE_READER_H

/* Observe an accepted retirement result, not a mouse press, a confirmation, a disappearing menu or
 * a map unload. */
static const struct {
    uint32_t at;
    uint64_t word;
} retire_abi[] = {{0xd56dd0, 0x8b4820ec83485340ULL},  {0xb002a0, 0x245c894828ec8348ULL},
                  {0xb059a0, 0x50ec834857565340ULL},  {0xb05860, 0xec83485641575640ULL},
                  {0x15aae30, 0x83485710245c8948ULL}, {0xb8ecf0, 0x8b042853b9058b48ULL}};

static bool retire_image(TandemRead read, uintptr_t image) {
    for (unsigned i = 0; i < sizeof retire_abi / sizeof *retire_abi; i++) {
        uint64_t v;
        if (!GET(image, retire_abi[i].at, v) || v != retire_abi[i].word)
            return false;
    }
    return true;
}

static void retire_disarm(void) {
    atomic_store(&control.retire, 0);
    atomic_store(&control.retire_until, 0);
    atomic_store(&control.request, 0);
}

static void retire_result(uint64_t token, uint64_t value) {
    if (value == 2 && token && token == atomic_load(&control.retire)
        && callback_now() < atomic_load(&control.retire_until))
        atomic_store(&control.retired, token);
}

static uintptr_t local_retire(uintptr_t action, uintptr_t out) {
    uintptr_t image = atomic_load(&bridge.image);
    TandemRead read = atomic_load(&bridge.read);
    uint64_t token = atomic_load(&control.retire), code;
    bool watch =
        token && atomic_load(&installed) && read && valid(action) && is_node(action, 0x390c2b0)
        && callback_now() < atomic_load(&control.retire_until) && control_local(read, image);
    typedef uintptr_t (*Commit)(uintptr_t, uintptr_t);
    uintptr_t actual = ((Commit)(image + 0xd56dd0))(action, out);
    if (watch && actual == out && GET(out, 0, code))
        retire_result(token, code);
    return actual;
}
#ifdef STORY_TEST
static bool retire_here(uintptr_t image);
#else
static bool retire_here(uintptr_t image) {
    return ((uint8_t (*)(void))(image + 0xb002a0))() != 0;
}
#endif
/* The original action clears the retry store BEFORE resolving its
   destination. A different profile target, a forced map or a broken
   directory must not reach it. Check the pilot, world and table owners
   as for a full retry, but require the dedicated garage row as well. */
static bool retire_target(const Campaign *campaign, uint16_t id, uint8_t mode, RetryTarget *t) {
    TandemRead read = campaign->read;
    int32_t home, forced;
    uint8_t pending;
    uintptr_t profile;
    if (!retry_ready_at(campaign, id, mode, 0, 0, true, t) || !can_return(campaign)
        || !GET(t->flow, 0x10, pending) || pending || !GET(t->flow, 0x24, forced) || forced > 0
        || !GET(t->profiles, 0x88, home) || home != AC6_GARAGE_MISSION
        || !GET(t->profiles, 8, profile) || (profile && !valid(profile))
        || verified_cell(campaign, AC6_GARAGE_MISSION, 600, 100000, 0) != 0xa0000
        || !story_ptr(read, campaign->image, AC6_FLOW_RVA, t->flow)
        || !story_ptr(read, campaign->image, AC6_PROFILES_RVA, t->profiles))
        return false;
    t->cell = 0xa0000;
    return true;
}
#endif
