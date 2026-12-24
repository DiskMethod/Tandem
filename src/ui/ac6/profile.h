#ifndef TANDEM_AC6_PROFILE_H
#define TANDEM_AC6_PROFILE_H
#include "ui/ac6/retail.h"
#include "content/gameplay.h"

/* SaveLoad2 copies its settings into a job. Never move a live file,
   retarget an existing job, or present an old directory as the new one.
   The only mutable setting is an inline, non-.sl2 filename extension.
   This code is menu-thread only; disk observation is the launcher's job. */
enum {
    AC_SAVE_SERVICE = 0x4f30620,
    AC_SAVE_FLOW = 0x4e140b0,
    AC_GAME_DATA = 0x4e03a08,
    AC_EXT = 0xd8,
    AC_STRING_SET = 0x2ef8360,
    AC_DIRECTORY_SUBMIT = 0xb910c0,
    AC_DIRECTORY_POLL = 0xddb8f0,
    AC_FILE_CREATE = 0xb91800,
    AC_FILE_POLL = 0xb8e6b0,
    AC_CLEAR_DIRECTORY = 0x495cc0,
    AC_CLEAR_SUMMARY = 0x47bfe0,
    AC_RUN_COMMAND = 0xd3f680,
    AC_STOCK_NEW = 0x39f1bc8,
    AC_STOCK_CONTINUE = 0x39f1b98,
    AC_OWNER_TITLE = 0x39f1808
};

enum { AC_PROFILE_DRAIN = 100, AC_PROFILE_IDLE_LIMIT = 9000, AC_FOYER = 10000 };

static const char foyer_suffix[] = TD_TITLE_EXT; /* pinned with the launch profile */
_Static_assert(sizeof foyer_suffix <= 8, "foyer must stay inline");

typedef struct {
    void *(*assign)(uintptr_t, const uint16_t *, uint64_t);
    uint8_t (*create)(uint8_t);
    void (*clear_directory)(uintptr_t);
    void (*clear_summary)(void);
    uint32_t (*created)(float);
    uint8_t (*load)(void);
    void *(*directory)(uint32_t *, uint32_t *);
    void (*dispatch)(uintptr_t, AcItem *, uint8_t);
} AcProfileApi;

static AcProfileApi profile_api;

typedef struct {
    uintptr_t svc, config, flow, data, index, summary;
} AcOwner;

typedef struct {
    AcOwner owner;
    AcActivation q;
    uint64_t since, quiet;
    uint32_t result, phase;
    /* AC6's own short, per-read result structure. */
    _Alignas(16) uint32_t context[32];
} AcProfileJob;

static AcProfileJob profile_job;
static unsigned routed_slot;

static bool profile_suffix(unsigned slot, uint16_t text[8]) {
    if (slot > AC_FOYER)
        return false;
    const char *s = slot == AC_FOYER ? foyer_suffix : slot ? ".tc0000" : ".sl2";
    for (unsigned i = 0; i < 8; i++) {
        text[i] = (uint8_t)*s;
        if (*s)
            s++;
    }
    if (slot && slot != AC_FOYER)
        for (unsigned i = 0; i < 4; i++) {
            text[6 - i] += (uint16_t)(slot % 10);
            slot /= 10;
        }
    return true;
}

static bool profile_routed(const AcOwner *p, unsigned slot) {
    TandemRead read = game.read;
    AcWide prefix, suffix;
    uint16_t text[8];
    return profile_suffix(slot, text) && GET(p->config, 8, prefix) && prefix.capacity == 7
           && prefix.length == 3
           && !memcmp(prefix.contents.small, (uint16_t[]){'A', 'C', '6', 0}, 8)
           && GET(p->config, AC_EXT, suffix) && valid(suffix.allocator) && suffix.capacity == 7
           && suffix.length
                  == (slot == AC_FOYER ? sizeof foyer_suffix - 1
                      : slot           ? 7u
                                       : 4u)
           && !memcmp(suffix.contents.small, text, (suffix.length + 1u) * 2);
}

static bool profile_owner(AcOwner *p) {
    TandemRead read = game.read;
    return GET(game.base, AC_SAVE_SERVICE, p->svc) && valid(p->svc) && GET(p->svc, 0, p->config)
           && valid(p->config) && matches(p->svc, 8, p->config)
           && GET(game.base, AC_SAVE_FLOW, p->flow) && valid(p->flow)
           && GET(game.base, AC_GAME_DATA, p->data) && valid(p->data)
           && GET(p->data, 0xb8, p->index) && valid(p->index) && GET(p->data, 0xb0, p->summary)
           && valid(p->summary) && matches(game.base, AC_SAVE_SERVICE, p->svc)
           && matches(game.base, AC_SAVE_FLOW, p->flow);
}

static bool profile_idle(const AcOwner *p) {
    TandemRead read = game.read;
    uint32_t active, mask, profile;
    return GET(p->flow, 0xcb4, mask) && !(mask & 0x1fffu) && GET(p->flow, 0xcbc, profile)
           && profile == UINT32_MAX && GET(p->flow, 0xcc4, active) && !active
           && matches(p->svc, 0x10, 0) && matches(p->svc, 0x18, 0) && matches(p->svc, 0x28, 0);
}

static void profile_status(AcProfileJob *j, unsigned result) {
    j->result = result;
    atomic_store(&ac_meter.activation, ac_result(j->q.ticket, result));
}

static bool same_profile(const AcProfileJob *j) {
    AcOwner p;
    return profile_owner(&p) && !memcmp(&p, &j->owner, sizeof p) && routed_slot == j->q.slot
           && profile_routed(&p, routed_slot);
}

/* The title performs its own system-file check before the command
   list exists. After returning from a played slot that check belongs
   to the launcher's title profile again. Only the actual TitleTopDialog
   can call here. Never infer this from a loading gap alone, never write
   a vanilla suffix, never alter game settings or answer a prompt. */
static bool profile_foyer(uintptr_t title, uint64_t ticket) {
    const AcProfileJob *j = &profile_job;
    AcOwner p;
    uint16_t text[8];
    if (!ticket || j->q.ticket != ticket || j->phase || j->result != AC_SENT || !routed_slot
        || routed_slot != j->q.slot || !profile_api.assign
        || !matches(title, 0, game.base + AC_OWNER_TITLE) || !local_game() || !profile_owner(&p)
        || p.svc != j->owner.svc || p.config != j->owner.config || !profile_routed(&p, routed_slot)
        || !profile_suffix(AC_FOYER, text) || !game.writable(p.config + AC_EXT, sizeof(AcWide))
        || !profile_idle(&p))
        return false;
    profile_api.assign(p.config + AC_EXT, text, sizeof foyer_suffix - 1);
    if (!profile_routed(&p, AC_FOYER))
        return false;
    routed_slot = AC_FOYER;
    return true;
}

/* Once submitted, finish the native poll even if the pilot dismisses
   the list. Completing I/O is never permission to issue a play command. */
static void profile_poll(void) {
    AcProfileJob *j = &profile_job;
    if (!j->phase)
        return;
    TandemRead read = game.read;
    uint32_t active;
    uint8_t ordinal;
    bool create = j->phase == AC_CREATE;
    if (!same_profile(j) || !GET(j->owner.flow, 0xcc4, active)
        || !GET(j->owner.flow, 0xcc8, ordinal) || active != (create ? 1u : 2u)
        || ordinal != (create ? 11 : 9) || matches(j->owner.svc, 0x28, 0)) {
        j->phase = 0;
        profile_status(j, AC_UNAVAILABLE);
        return;
    }
    if (create) {
        uint32_t state = profile_api.created(0.0f);
        if (state == 1)
            return;
        j->phase = 0;
        if (state != 0) {
            profile_status(j, AC_NO_PROFILE);
            return;
        }
    } else {
        uint32_t state[2] = {0};
        profile_api.directory(state, j->context);
        if (state[0] == 1)
            return;
        j->phase = 0;
        /* Missing/incompatible/corrupt are not synonyms for empty. */
        if (state[0] != 2 || j->context[1] != 2) {
            profile_status(j, j->context[1] == 1 ? AC_NO_PROFILE : AC_INVALID_PROFILE);
            return;
        }
    }
    uint8_t occupied;
    if (!same_profile(j) || !GET(j->owner.index, 8, occupied) || occupied > 1
        || (create && occupied)) {
        profile_status(j, AC_INVALID_PROFILE);
        return;
    }
    profile_status(j, occupied ? AC_OCCUPIED : AC_VACANT);
}

static void profile_begin(AcProfileJob *j, uint64_t now) {
    AcOwner p;
    if (!profile_api.assign || !profile_owner(&p) || !profile_routed(&p, routed_slot)) {
        profile_status(j, AC_UNAVAILABLE);
        return;
    }
    if (!profile_idle(&p)) {
        j->quiet = 0;
        if (now - j->since >= AC_PROFILE_IDLE_LIMIT)
            profile_status(j, AC_BUSY);
        return;
    }
    if (!j->quiet || memcmp(&j->owner, &p, sizeof p)) {
        j->owner = p;
        j->quiet = now;
        return;
    }
    if (now - j->quiet < AC_PROFILE_DRAIN)
        return;
    uint16_t suffix[8];
    if (!j->q.slot || !profile_suffix(j->q.slot, suffix)
        || !game.writable(p.config + AC_EXT, sizeof(AcWide)) || !profile_idle(&p)) {
        profile_status(j, AC_UNAVAILABLE);
        return;
    }
    if (routed_slot != j->q.slot) {
        profile_api.assign(p.config + AC_EXT, suffix, 7);
        if (!profile_routed(&p, j->q.slot)) {
            profile_status(j, AC_UNAVAILABLE);
            return;
        }
        routed_slot = j->q.slot;
    }
    if (!same_profile(j) || !profile_idle(&p)) {
        profile_status(j, AC_BUSY);
        return;
    }
    if (j->q.action == AC_CREATE) {
        /* Only a locally reserved and unused destination is eligible. Leave the pilot's audio,
         * graphics and controller settings alone. */
        if (!profile_api.create(0)) {
            profile_status(j, AC_NO_PROFILE);
            return;
        }
    } else if (!profile_api.load()) {
        profile_status(j, AC_NO_PROFILE);
        return;
    }
    /* The system reader applies the records it finds. On a freshly
       created file the directory record can be absent: it is NOT a
       write of "empty" over the previously loaded occupancy bit.
       Reset the cached directory before every consume, just as on
       first boot. No write to disk and no reset of controller settings. */
    profile_api.clear_directory(p.index);
    profile_api.clear_summary();
    j->phase = j->q.action;
}

/* The title view can predate a valid Continue row. Recheck the current owner and deep-copy the
 * selected action for the active title dialog. */
static bool profile_row(uintptr_t view, const AcVector *stock, bool resume) {
    TandemRead read = game.read;
    uintptr_t picked = 0, other = 0;
    uint32_t wanted = resume ? 600010 : 600012;
    for (unsigned i = 0; i < rows(stock); i++) {
        uintptr_t row = stock->begin + i * ITEM_SIZE;
        uint32_t key;
        if (!GET(row, 0x10, key))
            return false;
        if (key == wanted)
            picked = row;
        if (key == 600012)
            other = row;
    }
    bool synth = !picked && resume;
    if (synth)
        picked = other;
    if (!picked || !matches(picked, 0, game.base + ITEM_TYPE))
        return false;
    AcVector one = {.allocator = stock->allocator};
    game.reserve(&one, 1);
    game.push(&one, (const AcItem *)picked);
    uintptr_t item = one.begin, closure = item + 0xf8, owner;
    bool ok =
        rows(&one) == 1 && matches(item, 0, game.base + ITEM_TYPE) && matches(item, 0x130, closure)
        && matches(closure, 0, game.base + (resume && !synth ? AC_STOCK_CONTINUE : AC_STOCK_NEW))
        && GET(closure, 8, owner) && valid(owner) && matches(owner, 0, game.base + AC_OWNER_TITLE);
    if (ok && synth) {
        uintptr_t vt = game.base + AC_STOCK_CONTINUE;
        ok = game.writable(item, ITEM_SIZE);
        if (ok) {
            memcpy((void *)(item + 0x10), &wanted, sizeof wanted);
            memcpy((void *)closure, &vt, sizeof vt);
        }
    }
    if (ok)
        profile_api.dispatch(view, (AcItem *)item, 1);
    if (one.begin)
        game.release(&one);
    return ok;
}

/* Restart is the game's own Quit Game command, not process termination.
   A refused dispatch leaves the real Quit Game row available at the title.
   Never synthesize an exit, answer a prompt or replay a consumed ticket. */
static void profile_restart(uintptr_t view, const AcVector *stock, AcActivation q) {
    AcProfileJob *j = &profile_job;
    if (!q.ticket || q.ticket >= (UINT64_C(1) << 56) || q.slot || j->phase
        || q.ticket <= j->q.ticket || !local_game() || !enabled(view))
        return;
    *j = (AcProfileJob){.q = q};
    profile_status(j, AC_BAD_ROW);
    AcOwner owner;
    TandemRead read = game.read;
    unsigned n = rows(stock);
    if (!n || !profile_api.dispatch || !profile_owner(&owner) || !profile_idle(&owner)
        || !profile_routed(&owner, routed_slot))
        return;
    uintptr_t row = stock->begin + (n - 1) * ITEM_SIZE;
    uint32_t key;
    if (!GET(row, 0x10, key) || key != 600020 || !matches(row, 0, game.base + ITEM_TYPE))
        return;
    AcVector temp = {.allocator = stock->allocator};
    game.reserve(&temp, 1);
    game.push(&temp, (const AcItem *)row);
    uintptr_t item = temp.begin, closure = item + 0xf8, dialog;
    if (rows(&temp) == 1 && matches(item, 0, game.base + ITEM_TYPE) && matches(item, 0x130, closure)
        && GET(closure, 8, dialog) && valid(dialog)
        && matches(dialog, 0, game.base + AC_OWNER_TITLE) && profile_idle(&owner)) {
        profile_status(j, AC_SENT);
        profile_api.dispatch(view, (AcItem *)item, 1);
    }
    if (temp.begin)
        game.release(&temp);
}

static void profile_step(uintptr_t view, const AcVector *stock, AcActivation q) {
    if (q.action == AC_RESTART) {
        profile_restart(view, stock, q);
        return;
    }
    AcProfileJob *j = &profile_job;
    if (!q.ticket || q.ticket >= (UINT64_C(1) << 56) || !q.slot || q.slot > 9999
        || q.action < AC_CHECK || q.action > AC_PROCEED || !enabled(view) || !local_game())
        return;
    uint64_t now = game.clock();
    if (j->q.ticket != q.ticket) {
        if (j->phase || q.action == AC_PROCEED || q.ticket < j->q.ticket)
            return;
        *j = (AcProfileJob){.q = q, .since = now};
        profile_status(j, AC_PREPARING);
    }
    if (j->q.slot != q.slot || j->phase)
        return;
    if (j->result == AC_PREPARING && j->q.action == q.action) {
        profile_begin(j, now);
        return;
    }
    if (q.action != AC_PROCEED || (j->result != AC_VACANT && j->result != AC_OCCUPIED))
        return;
    TandemRead read = game.read;
    uint8_t occupied;
    if (!same_profile(j) || !GET(j->owner.index, 8, occupied)
        || occupied != (j->result == AC_OCCUPIED)) {
        profile_status(j, AC_REFUSE_NEW);
        return;
    }
    if (!profile_idle(&j->owner))
        return;
    /* Publish before entering stock code: the dialog may pop synchronously. */
    profile_status(j, AC_SENT);
    if (!profile_row(view, stock, occupied != 0))
        profile_status(j, AC_BAD_ROW);
}
#endif
