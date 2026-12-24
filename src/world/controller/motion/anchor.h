#ifndef TANDEM_STATION_ANCHOR_H
#define TANDEM_STATION_ANCHOR_H

/* The target constructor's own model marker, NOT the actor root,
   a visual guarantee or the game's shield hit test. Never use the native
   75%-of-height fallback as evidence of an animated marker. The query is
   bounded to the same range and output size as the retail call. Nothing
   here is read from or sent to another pilot. */
typedef struct {
    uintptr_t entry;
    int32_t count;
    uint32_t pad;
} OAMatch;

typedef OAMatch *(*OAMarker)(uintptr_t, OAMatch *, float *, const int32_t *, const int32_t *,
                             unsigned);
_Static_assert(sizeof(OAMatch) == 16 && offsetof(OAMatch, count) == 8, "model result");

static unsigned oa_marker(const Campaign *campaign, const WRef *actor_ref, const TDActor *role,
                          int32_t xyz[3]) {
    TandemRead read = campaign->read;
    WHead h;
    uintptr_t fn, source, model, present, again;
    if (!campaign->engine || !campaign->world || campaign->image != w_image || actor_ref->ac
        || !GET(actor_ref->actor, 0, h) || h.table != w_image + ENEMY_TYPE
        || h.id != actor_ref->handle || !GET(h.table, 0x5b0, fn) || fn != w_image + 0x735450
        || !GET(h.table, 0x558, source) || source != w_image + 0x947df0
        || !GET(actor_ref->actor, 0x58, present) || !present
        || !GET(actor_ref->actor, 0x41c0, model) || !valid(model) || !w_keep(actor_ref, read))
        return 1;
    _Alignas(16) float matrix[12] = {0};
    _Alignas(16) OAMatch one = {0};
    const int32_t first = role->anchor_first, last = role->anchor_last;
    if (((OAMarker)fn)(actor_ref->actor, &one, matrix, &first, &last, 1) != &one || one.count != 1
        || !valid(one.entry))
        return 2;
    if (!GET(actor_ref->actor, 0x41c0, again) || again != model || !w_keep(actor_ref, read))
        return 3;
    for (unsigned j = 0; j < 3; j++) {
        double v = matrix[4 * j + 3] - campaign->center[j];
        if (!(fabs(v) < 200000.))
            return 4;
        xyz[j] = (int32_t)llround(v * 1000.);
    }
    return 0;
}

static void oa_marker_report(const Campaign *campaign, unsigned i, const WRef *actor_ref,
                             unsigned index) {
    if (!campaign->report || i >= W_MAX)
        return;
    const TDActor *role = td_actor(campaign->mission, w_slots[i]);
    if (!role || !role->anchor_first || role->definition != actor_ref->definition)
        return;
    int32_t xyz[3];
    unsigned why = oa_marker(campaign, actor_ref, role, xyz);
    campaign->report("oa.anchor", i, index, why);
    if (!why)
        campaign->report("oa.point", xyz[0], xyz[1], xyz[2]);
}
#endif
