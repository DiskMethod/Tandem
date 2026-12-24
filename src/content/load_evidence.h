#ifndef TANDEM_CONTENT_EVIDENCE_H
#define TANDEM_CONTENT_EVIDENCE_H
#include "content/profile_choice.h"

/* An asset observation is a sorted list of *winners* from the local
   provider, not a package list from either pilot, config or save.
   No file operations or game calls in this module. Profile and observation
   must be collected independently: a profile-only integration passes NULL
   as the latter. Call from a worker at profile publication, not per frame. */
enum { TDV_PATH_MAX = 240, TDV_MAX = 65536 };

typedef struct {
    char key[TDV_PATH_MAX + 1]; /* canonical virtual game path */
    uint8_t digest[32];
} TDAsset;

typedef struct {
    const TDAsset *files; /* immutable over the whole check */
    size_t count;
} TDInventory;

typedef struct {
    TDInventory assets;
    uint8_t engine[32], native[32];
    uint64_t first, last; /* local generation before and after collecting this view */
    bool complete, foyer, offline;
} TDView;

typedef struct {
    TDInventory assets; /* reviewed effective non-stock files */
    TDContentStamp content;
} TDRules;

typedef struct {
    uint8_t engine[32], native[32]; /* independent local release pins */
    TDInventory identical;          /* proven base files, NOT directory exemptions */
    const TDRules *rules;
    size_t count;
} TDRelease;

/* Normalization and type classification happen at the provider. Reject
   malformed/aliased keys here too; no path lowercasing on a game thread. */
static inline bool tdv_key(const char key[TDV_PATH_MAX + 1]) {
    size_t field = 0;
    for (size_t i = 0; i <= TDV_PATH_MAX; i++) {
        char c = key[i];
        if (!c || c == '/') {
            if (!field || key[i - 1] == '.')
                return false;
            if (!c)
                return true;
            field = 0;
        } else {
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'
                  || (field && (c == '.' || c == '-'))))
                return false;
            field++;
        }
    }
    return false;
}

static inline bool tdv_valid(TDInventory inventory) {
    if (inventory.count > TDV_MAX || (inventory.count && !inventory.files))
        return false;
    for (size_t i = 0; i < inventory.count; i++) {
        const TDAsset *a = inventory.files + i;
        if (!tdv_key(a->key) || !tdp_present(a->digest) || (i && strcmp(a[-1].key, a->key) >= 0))
            return false;
    }
    return true;
}

static inline bool tdv_same(const TDAsset *a, const TDAsset *b) {
    return !strcmp(a->key, b->key) && !memcmp(a->digest, b->digest, 32);
}

static inline bool tdv_equals(TDInventory left, TDInventory right) {
    if (left.count != right.count)
        return false;
    for (size_t i = 0; i < left.count; i++)
        if (!tdv_same(left.files + i, right.files + i))
            return false;
    return true;
}

static inline bool tdv_matches(TDInventory view, TDInventory baseline, TDInventory rules) {
    size_t j = 0, k = 0;
    for (size_t i = 0; i < view.count; i++) {
        const TDAsset *file = view.files + i;
        while (j < baseline.count && strcmp(baseline.files[j].key, file->key) < 0)
            j++;
        if (j < baseline.count && tdv_same(file, baseline.files + j))
            continue;
        if (k >= rules.count || !tdv_same(file, rules.files + k))
            return false;
        k++;
    }
    return k == rules.count;
}

static inline TDSelection tdv_reconcile(const TDRelease *release, const TDView *selected,
                                        const TDView *observed) {
    if (!release || !selected || !tdp_present(release->native) || !tdp_present(release->engine)
        || !tdv_valid(release->identical) || (release->count && !release->rules)
        || release->count > 1024)
        return (TDSelection){.status = TDP_AMBIGUOUS};
    const TDView *both[2] = {selected, observed};
    for (unsigned i = 0; i < 2; i++) {
        const TDView *v = both[i];
        if (!v)
            return (TDSelection){.status = TDP_UNAVAILABLE};
        if (!v->complete || !v->first)
            return (TDSelection){.status = TDP_WAIT};
        if (v->first != v->last)
            return (TDSelection){.status = TDP_CHANGED};
        if (!v->foyer)
            return (TDSelection){.status = TDP_SAVE_CONFLICT};
        if (!v->offline)
            return (TDSelection){.status = TDP_MODE};
        if (memcmp(release->native, v->native, 32) || memcmp(release->engine, v->engine, 32))
            return (TDSelection){.status = TDP_VERSION};
        if (!tdv_valid(v->assets))
            return (TDSelection){.status = TDP_AMBIGUOUS};
    }
    if (selected == observed
        || (selected->assets.count && selected->assets.files == observed->assets.files))
        return (TDSelection){.status = TDP_UNAVAILABLE}; /* obvious self-comparison */
    if (!tdv_equals(selected->assets, observed->assets))
        return (TDSelection){.status = TDP_CHANGED};
    const TDContentStamp *one = NULL;
    for (size_t i = 0; i < release->count; i++) {
        const TDRules *entry = release->rules + i;
        if (!tdv_valid(entry->assets))
            return (TDSelection){.status = TDP_AMBIGUOUS};
        if (!tdv_matches(selected->assets, release->identical, entry->assets))
            continue;
        if (one)
            return (TDSelection){.status = TDP_AMBIGUOUS};
        one = &entry->content;
    }
    if (!one || !tdp_present(one->gameplay) || !tdp_present(one->registry))
        return (TDSelection){.status = TDP_MISSING_RULES};
    /* The binding is derived from the exact local data, not a gameplay
       ID supplied by a third party. No comparison of a stamp to itself. */
    return (TDSelection){.status = TDP_MATCH, .trusted = *one};
}
#endif
