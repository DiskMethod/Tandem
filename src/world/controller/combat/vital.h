#ifndef TANDEM_STATION_VITAL_H
#define TANDEM_STATION_VITAL_H

/* Only for an authorized replica contact. Both selectors clamp to current AP. An explicit zero
 * still permits a debit. Restore the exact selector after the synchronous impact; never relax a
 * positive minimum or apply another hit. */
enum AVShape { AV_NONE, AV_FREE, AV_EXACT, AV_RATIO };

static atomic_uint av_exact, av_ratio, av_changed;

static inline bool av_identity(const WRef *actor_ref, TandemRead read) {
    uint64_t handle;
    uintptr_t p;
    return GET(actor_ref->actor, 8, handle) && handle == actor_ref->handle
           && GET(actor_ref->slot, 0, p) && p == actor_ref->actor && GET(actor_ref->actor, 0x10, p)
           && p == actor_ref->slot && GET(actor_ref->actor, 0x320, p) && p == actor_ref->modules
           && GET(p, 0, p) && p == actor_ref->data
           && w_owned(w_image, read, p, VITAL_TYPE, actor_ref->actor);
}

/* Only the exact positive-zero encoding. A malformed simultaneous pair of
   modes, negative zero, denormal, NaN, sub-unit floor or failed read is not
   a free selector. Observe the mode on either side of the selected field. */
static inline enum AVShape av_open(TandemRead read, uintptr_t data, unsigned veto) {
    uint8_t a, b;
    uint32_t value;
    if (!GET(data, 0x384, a) || (a & veto) || (a & 12) == 12)
        return AV_NONE;
    if ((a & 12) && (!GET(data, (a & 8) ? 0x2c8 : 0x2c4, value) || value))
        return AV_NONE;
    if (!GET(data, 0x384, b) || a != b)
        return AV_NONE;
    return (a & 8) ? AV_RATIO : (a & 4) ? AV_EXACT : AV_FREE;
}

static inline enum AVShape av_borrow(const WContact *contact) {
    const WRef *actor_ref = &contact->ref;
    TandemRead read = contact->read;
    Vital life;
    if (!av_identity(actor_ref, read) || !GET(actor_ref->data, 0x278, life) || life.current <= 0
        || life.current > life.maximum || life.maximum > 10000000
        || life.current != contact->before.ap.current || life.maximum != contact->before.ap.maximum
        || life.base != contact->before.ap.base)
        return AV_NONE;
    enum AVShape kind = av_open(read, actor_ref->data, 0);
    if (!kind || (kind == AV_RATIO && !w_path.ratio) || actor_ref->map >= W_MAPS
        || actor_ref->index >= w_maps[actor_ref->map].count
        || contact->revision != atomic_load(&w_revision)
        || !wc_matches(w_maps[actor_ref->map].first + actor_ref->index, actor_ref->handle))
        return AV_NONE;
    if (kind == AV_RATIO)
        w_path.ratio(actor_ref->data, 1.f);
    else
        w_path.floor(actor_ref->actor, life.current);
    return kind;
}

static inline void av_return(const WContact *contact, enum AVShape kind) {
    if (!kind)
        return;
    const WRef *actor_ref = &contact->ref;
    TandemRead read = contact->read;
    bool ratio = kind == AV_RATIO;
    uint8_t a, b;
    uint32_t value;
    /* Local cleanup is tied to the body, not to network liveness. A room
       cancellation during the sink must not strand a temporary floor.
       No write to a replacement, or over a script's different selector. */
    if (!av_identity(actor_ref, read) || !GET(actor_ref->data, 0x384, a)
        || (a & 12) != (ratio ? 8 : 4) || !GET(actor_ref->data, ratio ? 0x2c8 : 0x2c4, value)
        || value != (ratio ? 0x3f800000u : (uint32_t)contact->before.ap.current)
        || !GET(actor_ref->data, 0x384, b) || (b & 12) != (a & 12)) {
        atomic_fetch_add(&av_changed, 1);
        return;
    }
    if (ratio) {
        w_path.ratio(actor_ref->data, 0.f);
        atomic_fetch_add(&av_ratio, 1);
    } else {
        w_path.floor(actor_ref->actor, kind == AV_EXACT ? 0 : -1);
        if (kind == AV_EXACT)
            atomic_fetch_add(&av_exact, 1);
    }
    atomic_fetch_add_explicit(&w_floor_events, 1, memory_order_relaxed);
}
#endif
