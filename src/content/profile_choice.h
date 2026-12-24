#ifndef TANDEM_PROFILE_CHOICE_H
#define TANDEM_PROFILE_CHOICE_H
#include "content/profile.h"

/* All facts here are local inputs, before the first campaign invitation.
   Never derive the active stamp from either pilot's invitation or a save.
   The pre-existing compiled-only route is explicit; a managed selection
   without proof cannot silently become a retail profile. */
typedef enum {
    TDP_COMPILED,
    TDP_WAIT,
    TDP_AMBIGUOUS,
    TDP_SAVE_CONFLICT,
    TDP_MODE,
    TDP_CHANGED,
    TDP_MISSING_RULES,
    TDP_MATCH,
    TDP_UNAVAILABLE,
    TDP_VERSION
} TDProfileStatus;

typedef struct {
    TDProfileStatus status;
    TDContentStamp trusted;
} TDSelection;

typedef struct {
    uint8_t gameplay[32];
    bool complete, foyer, offline, expected_engine, expected_module;
} TDObservation;

static inline bool tdp_present(const uint8_t stamp[32]) {
    return memcmp(stamp, (uint8_t[32]){0}, 32) != 0;
}

static inline TDSelection tdp_review(const uint8_t selected[32], const TDObservation *observed,
                                     const TDContentStamp *catalog) {
    if (!selected || !tdp_present(selected))
        return (TDSelection){.status = TDP_AMBIGUOUS};
    if (!observed)
        return (TDSelection){.status = TDP_UNAVAILABLE};
    if (!observed->complete)
        return (TDSelection){.status = TDP_WAIT};
    if (!observed->foyer)
        return (TDSelection){.status = TDP_SAVE_CONFLICT};
    if (!observed->offline)
        return (TDSelection){.status = TDP_MODE};
    if (!observed->expected_engine || !observed->expected_module)
        return (TDSelection){.status = TDP_VERSION};
    if (memcmp(selected, observed->gameplay, 32))
        return (TDSelection){.status = TDP_CHANGED};
    if (!catalog || !tdp_present(catalog->registry) || memcmp(selected, catalog->gameplay, 32))
        return (TDSelection){.status = TDP_MISSING_RULES};
    return (TDSelection){TDP_MATCH, *catalog};
}

static inline TDContentStamp tdp_stamp(const TDSelection *v) {
    if (!v)
        return (TDContentStamp){0};
    if (v->status == TDP_COMPILED)
        return td_content_stamp();
    return v->status == TDP_MATCH ? v->trusted : (TDContentStamp){0};
}

static inline bool tdp_ready(const TDSelection *v) {
    if (!v)
        return false;
    return v->status == TDP_COMPILED
           || (v->status == TDP_MATCH && tdp_present(v->trusted.gameplay)
               && tdp_present(v->trusted.registry));
}

static inline enum TDCompatibility tdp_compare(const TDSelection *v, const TDContentStamp *other) {
    if (!tdp_ready(v) || !other)
        return TD_DIFFERENT_GAME;
    const TDContentStamp expected = tdp_stamp(v);
    if (memcmp(expected.gameplay, other->gameplay, 32))
        return TD_DIFFERENT_GAME;
    if (memcmp(expected.registry, other->registry, 32))
        return TD_DIFFERENT_TABLES;
    return TD_COMPATIBLE;
}
#endif
