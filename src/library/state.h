#ifndef TANDEM_LIBRARY_STATE_H
#define TANDEM_LIBRARY_STATE_H
#include "library/protocol.h"
#include "content/profile_choice.h"
#include "library/port.h"
#include "ui/ac6/commands.h"

/* One worker owns this model. Native menu and save operations see only
   AcFrame/AcFeedback. The game sees no platform IDs. */
enum {
    TL_CHANNEL_ERROR = 16,
    TL_CANCELED,
    TL_DISAGREE,
    TL_PROOF_ERROR,
    TL_GAME_ERROR,
    TL_DISCONNECTED,
    TL_BAD_LOAD,
    TL_TABLES
};

typedef struct {
    TDSelection selection; /* private copy pinned for this flight */
    TlHello hello, remote;
    TlSignal mine, theirs;
    TlCard card, source;
    PointID proof;
    AcActivation job;
    uint64_t requested, room, mate, knock, peer_at, pulse, admitted;
    uint64_t sent_at, search_at, exposed, playing_since, other_version;
    unsigned cursor, profile_status, error;
    unsigned mode;
    bool as_lead, prepared, reviewed, registered, verified, issued, entered;
    bool solo, rejoin, detached;
    bool approval, active;
} TlFlight;

typedef struct {
    bool enabled, loaded, refresh, title, garage_menu, can_play, cancel, waiting;
    bool resumed, quit_requested;
    uint64_t quit_ticket;
    TlTransition change;
    uint32_t page, error;
    uint64_t next, local, serial, activated, ticket;
    TDSelection selection;
    TlPort *port;
    TlResponse shelf, sources;
    bool fetching_sources;
    unsigned source_page;
    TlRequest io, management;
    uint64_t queued, sent, read;
    TlFlight flight;
    PointBook progress, recorded;
    unsigned mission, last, place, recorded_place;
    uint64_t observed;
} TlLibrary;

static inline bool tl_pinned(const TlLibrary *library) {
    if (!library || !tdp_ready(&library->selection))
        return false;
    if (library->port) {
        if (library->selection.status != TDP_MATCH
            || tdp_compare(&library->selection, &library->port->trusted) != TD_COMPATIBLE)
            return false;
    } else if (library->selection.status != TDP_COMPILED)
        return false;
    if (!library->flight.mode)
        return true;
    const TDSelection *at_entry = &library->flight.selection;
    TDContentStamp selected = tdp_stamp(at_entry);
    return at_entry->status == library->selection.status && tdp_ready(at_entry)
           && tdp_compare(&library->selection, &selected) == TD_COMPATIBLE;
}

static inline bool tl_match(const TlFlight *admission) {
    return tl_same_choice(&admission->mine, &admission->theirs)
           && tdp_compare(&admission->selection, &admission->mine.content) == TD_COMPATIBLE
           && tdp_compare(&admission->selection, &admission->theirs.content) == TD_COMPATIBLE;
}

static inline bool tl_browse(TlLibrary *library) {
    if (!tdp_ready(&library->selection) || library->flight.mode)
        return false;
    library->flight = (TlFlight){.mode = TL_BROWSE, .selection = library->selection};
    return true;
}

static inline bool tl_private(const TlLibrary *library) {
    const TlFlight *admission = &library->flight;
    return library->enabled && admission->mode == TL_RESUME && !admission->solo && !admission->error
           && !admission->detached && !library->cancel;
}

static inline bool tl_agreed(const TlFlight *admission, uint64_t room) {
    return room && admission->room == room && admission->verified && !admission->error
           && !admission->solo && (admission->mine.flags & TL_PAIRED)
           && (admission->theirs.flags & TL_PAIRED) && tl_match(admission)
           && !(admission->theirs.flags & TL_REJECT);
}

/* Setup permits title/recovery messages. Story admission additionally
   requires each pilot to have entered the selected campaign in AC6. */
static inline bool tl_crew_present(const TlFlight *admission, uint64_t room) {
    return tl_agreed(admission, room) && admission->active && (admission->mine.flags & TL_PLAYING)
           && (admission->theirs.flags & TL_PLAYING);
}

static inline void tl_entered(TlFlight *admission, uint64_t now) {
    admission->active = true;
    admission->pulse = 0;
    admission->playing_since = now;
    if (!admission->solo)
        admission->mine.flags |= TL_PLAYING;
}

/* A visible cancel confirmation, Steam overlay or disabled title is
   NOT a final launch vote. Keep the transport alive during a decision.
   Once announced the vote is monotone for the life of this room. */
static inline void tl_launch_vote(TlLibrary *library, uint64_t room, bool story_ready) {
    TlFlight *admission = &library->flight;
    if (!tl_pinned(library) || !library->waiting || !library->title || !library->can_play
        || library->cancel || admission->mine.armed || !tl_agreed(admission, room)
        || admission->issued || !admission->admitted || !story_ready || admission->mine.recover
        || admission->theirs.recover)
        return;
    admission->mine.armed = 1;
    admission->pulse = 0;
}

static inline bool tl_launching(const TlFlight *admission) {
    return !admission->error
           && (admission->issued || admission->job.action == AC_PROCEED
               || (admission->mine.armed && admission->theirs.armed));
}

static inline void tl_error(TlFlight *admission, unsigned why) {
    if (!admission->error)
        admission->error = why;
    /* A rejected source preview must also release the host. Echo just the
       proposed choice. Do not echo votes or accept on behalf of the guest. */
    if (admission->mode == TL_BROWSE && !admission->reviewed && point_empty(admission->mine.id)
        && tl_valid_signal(&admission->theirs)) {
        admission->mine = (TlSignal){.magic = TL_SIGNAL,
                                     .content = tdp_stamp(&admission->selection),
                                     .id = admission->theirs.id,
                                     .origin = admission->theirs.origin,
                                     .mode = admission->theirs.mode};
        memcpy(admission->mine.name, admission->theirs.name, TL_NAME);
    }
    admission->mine.flags |= TL_REJECT;
    admission->pulse = 0;
}

static inline void tl_request_list(TlLibrary *library, unsigned page) {
    library->page = page;
    library->refresh = true;
    library->next = 0;
    library->error = 0;
}

/* Title actions are local only. Bind them to a row on this page, not
   to a mutable cursor, name or slot number supplied by the other PC. */
static inline bool tl_manage(TlLibrary *library, unsigned op, const TlCard *card,
                             const char *name) {
    if (!library->enabled || !library->title || !library->loaded || library->refresh
        || library->cancel || library->flight.mode || library->io.op || library->management.op
        || !tl_pinned(library) || !card || !tl_card(card) || (card->flags & TL_FOREIGN)
        || (op != TL_DELETE && op != TL_RENAME)
        || (op == TL_RENAME && ((card->flags & TL_UNFINISHED) || !name || !tl_name(name))))
        return false;
    for (unsigned i = 0; i < library->shelf.count && i < TL_PAGE; ++i) {
        const TlCard *listed = &library->shelf.cards[i];
        if (listed->slot != card->slot || !point_equal(listed->id, card->id)
            || memcmp(listed->name, card->name, TL_NAME) || listed->flags != card->flags)
            continue;
        library->management = (TlRequest){.op = op, .id = card->id, .page = library->shelf.page};
        if (op == TL_RENAME)
            memcpy(library->management.name, name, TL_NAME);
        tl_request_list(library, library->shelf.page);
        return true;
    }
    return false;
}

/* Only the local title can ask the launcher for another gameplay package.
   Never switch in place, or accept a path, save slot or launch command. */
static inline bool tl_switch(TlLibrary *library, const TlTransition *choice) {
    if (!library->enabled || !library->title || !library->loaded || library->refresh
        || library->port || library->flight.mode || library->cancel || library->io.op
        || library->management.op || !tl_pinned(library) || choice->op > TL_JOIN_AGAIN
        || !tl_installed(&library->shelf, choice->target)
        || (choice->op && choice->target == TD_GAMEPLAY)
        || (!choice->op && !(library->shelf.flags & TL_SWITCHING)))
        return false;
    TlRequest request = {
        .op = TL_SWITCH, .page = choice->target, .mission = choice->op, .id = choice->id};
    memcpy(request.name, choice->name, TL_NAME);
    memcpy(request.mate, choice->mate, 32);
    library->change = *choice;
    library->management = request;
    tl_request_list(library, 0);
    return true;
}

static inline bool tl_choose(TlLibrary *library, const TlCard *card, bool lead) {
    if (!tdp_ready(&library->selection) || library->flight.mode || !tl_card(card)
        || tl_gameplay(card) != TD_GAMEPLAY || (card->flags & (TL_MISSING | TL_FOREIGN)))
        return false;
    TlFlight *admission = &library->flight;
    *admission = (TlFlight){.selection = library->selection,
                            .mode = TL_RESUME,
                            .card = *card,
                            .as_lead = lead,
                            .reviewed = true};
    admission->mine = (TlSignal){.magic = TL_SIGNAL,
                                 .content = tdp_stamp(&admission->selection),
                                 .id = card->id,
                                 .mode = TL_RESUME,
                                 .flags = TL_YES};
    memcpy(admission->mine.name, card->name, TL_NAME);
    return true;
}

/* The only re-entry from a running game is the same bound pilot in
   the garage. It never requests a different profile or a new sortie. */
static inline bool tl_pair_from_garage(TlLibrary *library) {
    TlFlight *admission = &library->flight;
    if (!tl_pinned(library) || !admission->verified || !admission->entered || !admission->active
        || !admission->issued || !tl_card(&admission->card)
        || (admission->card.flags & (TL_FOREIGN | TL_MISSING | TL_UNFINISHED))
        || !(admission->card.flags & TL_STARTED) || library->cancel || library->io.op == TL_RELEASE)
        return false;
    TlCard card = admission->card;
    bool lead = admission->as_lead;
    *admission = (TlFlight){.selection = library->selection,
                            .mode = TL_RESUME,
                            .reviewed = true,
                            .prepared = true,
                            .registered = true,
                            .verified = true,
                            .issued = true,
                            .active = true,
                            .entered = true,
                            .as_lead = lead,
                            .rejoin = true,
                            .card = card};
    admission->mine = (TlSignal){.magic = TL_SIGNAL,
                                 .content = tdp_stamp(&admission->selection),
                                 .id = card.id,
                                 .mode = TL_RESUME,
                                 .flags = TL_YES | TL_RECORDED | TL_READY | TL_OCCUPIED};
    memcpy(admission->mine.name, card.name, TL_NAME);
    return true;
}

/* The campaign observer isn't necessarily live before the first pair.
   A mounted AC6 garage menu is independent evidence for the same map. */
static inline bool tl_garage_visible(const TlLibrary *library, bool garage_map, bool story_menu) {
    return garage_map && !library->title
           && (library->garage_menu || story_menu || library->place == TL_AT_GARAGE);
}

/* Start one private search after AC6 really reached the garage. Never
   recreate its nonce on each tick or turn a deliberate Leave into Join. */
static inline bool tl_auto_pair(TlLibrary *library, bool in_garage, bool has_peer) {
    const TlFlight *a = &library->flight;
    if (!library->enabled || !in_garage || library->title || has_peer || a->detached
        || (!a->solo && !a->room) || a->error || a->mine.recover || a->theirs.recover)
        return false;
    return tl_pair_from_garage(library);
}

static inline bool tl_offer(TlLibrary *library, unsigned mode, const char name[TL_NAME]) {
    if (!tdp_ready(&library->selection) || library->flight.mode
        || (mode != TL_NEW && mode != TL_ADOPT) || !tl_name(name)
        || (mode == TL_ADOPT && !(library->shelf.flags & TL_LEGACY)))
        return false;
    TlFlight *admission = &library->flight;
    *admission = (TlFlight){.selection = library->selection, .mode = mode, .reviewed = true};
    admission->mine = (TlSignal){.magic = TL_SIGNAL,
                                 .content = tdp_stamp(&admission->selection),
                                 .mode = mode,
                                 .flags = TL_YES};
    memcpy(admission->mine.name, name, TL_NAME);
    return true;
}

static inline bool tl_reopen(TlLibrary *library, const TlCard *card) {
    if (!tdp_ready(&library->selection) || library->flight.mode || !tl_card(card)
        || tl_gameplay(card) != TD_GAMEPLAY || !(card->flags & TL_UNFINISHED)
        || (card->flags & (TL_MISSING | TL_FOREIGN)))
        return false;
    unsigned mode = (card->flags & TL_LEGACY) ? TL_ADOPT : TL_NEW;
    TlFlight *admission = &library->flight;
    *admission =
        (TlFlight){.selection = library->selection, .mode = mode, .reviewed = true, .card = *card};
    admission->mine = (TlSignal){.magic = TL_SIGNAL,
                                 .content = tdp_stamp(&admission->selection),
                                 .mode = mode,
                                 .id = card->id,
                                 .flags = TL_YES};
    admission->mine.origin = card->origin;
    memcpy(admission->mine.name, card->name, TL_NAME);
    return true;
}

static inline bool tl_can_link(const TlLibrary *library) {
    if (library->shelf.flags & TL_LEGACY)
        return true;
    for (unsigned i = 0; i < library->shelf.count; i++) {
        const TlCard *card = library->shelf.cards + i;
        if ((card->flags & (TL_LEGACY | TL_UNFINISHED | TL_FOREIGN)) == (TL_LEGACY | TL_UNFINISHED)
            && point_equal(card->id, library->flight.theirs.id))
            return true;
    }
    return false;
}

static inline bool tl_sign(TlLibrary *library) {
    TlFlight *admission = &library->flight;
    if (admission->mode != TL_BROWSE || admission->reviewed || !admission->room
        || !tl_valid_signal(&admission->theirs) || admission->theirs.mode == TL_RESUME
        || admission->error || (admission->theirs.flags & TL_REJECT)
        || tdp_compare(&admission->selection, &admission->theirs.content) != TD_COMPATIBLE
        || (!point_empty(admission->theirs.origin)
            && (!td_accepts_original(TD_GAMEPLAY)
                || !point_equal(admission->source.id, admission->theirs.origin)
                || !(admission->source.flags & TL_CAN_COPY) || point_empty(admission->proof)))
        || (admission->theirs.mode == TL_ADOPT && !tl_can_link(library)))
        return false;
    admission->mine = (TlSignal){.magic = TL_SIGNAL,
                                 .content = tdp_stamp(&admission->selection),
                                 .id = admission->theirs.id,
                                 .mode = admission->theirs.mode,
                                 .flags = TL_YES};
    if (!point_empty(admission->theirs.origin)) {
        admission->mine.origin = admission->theirs.origin;
        admission->mine.history[0] = admission->proof;
        admission->mine.flags |= TL_HISTORY;
    }
    memcpy(admission->mine.name, admission->theirs.name, TL_NAME);
    admission->reviewed = true;
    admission->pulse = 0;
    return true;
}

/* Called only for a valid transport epoch and its already-authenticated
   pair. A host invitation cannot constitute a guest's signature. */
static inline bool tl_receive(TlFlight *admission, uint64_t room, uint64_t from, const void *data,
                              size_t n, uint64_t now) {
    if (!room || !admission->mode || admission->room != room || from != admission->mate || !data
        || n != sizeof(TlSignal))
        return false;
    TlSignal s;
    memcpy(&s, data, n);
    if (!tl_valid_signal(&s))
        return false;
    if ((admission->mode == TL_BROWSE && s.mode == TL_RESUME)
        || (!point_empty(admission->mine.id) && !tl_same_choice(&s, &admission->mine))
        || (!point_empty(admission->theirs.id) && !tl_same_choice(&s, &admission->theirs))) {
        tl_error(admission, TL_DISAGREE);
        return false;
    }
    enum TDCompatibility match = tdp_compare(&admission->selection, &s.content);
    if (match != TD_COMPATIBLE) {
        /* Report this to BOTH pilots, even while the guest is browsing.
           Only echo the validated choice, never votes, history or readiness.
           Do not turn an invitation into acceptance to send a rejection. */
        if (!admission->error) {
            admission->mine = (TlSignal){.magic = TL_SIGNAL,
                                         .content = tdp_stamp(&admission->selection),
                                         .id = s.id,
                                         .origin = s.origin,
                                         .mode = s.mode};
            memcpy(admission->mine.name, s.name, TL_NAME);
            tl_error(admission, match == TD_DIFFERENT_GAME ? TL_DIFFERENT : TL_TABLES);
        }
        return false;
    }
    if (s.flags & TL_REJECT) {
        tl_error(admission, TL_CANCELED);
        return true;
    }
    if ((admission->theirs.flags & ~s.flags) || s.armed < admission->theirs.armed
        || s.recover < admission->theirs.recover
        || ((admission->theirs.flags & TL_HISTORY)
            && memcmp(s.history, admission->theirs.history, sizeof s.history)))
        return false;
    admission->theirs = s;
    admission->peer_at = now;
    return true;
}

/* Separate both approvals, both durable cards, both native checks,
   and both readiness receipts. None follows just from room membership. */
static inline void tl_barrier(TlFlight *admission, uint64_t now) {
    if (admission->error || admission->solo || !admission->reviewed || !admission->room
        || !tl_match(admission) || !(admission->theirs.flags & TL_YES))
        return;
    if (!point_empty(admission->mine.origin)) {
        if (!(admission->mine.flags & TL_HISTORY) || !(admission->theirs.flags & TL_HISTORY))
            return;
        if (!td_accepts_original(TD_GAMEPLAY) || point_empty(admission->mine.history[0])
            || !point_equal(admission->mine.history[0], admission->theirs.history[0])) {
            tl_error(admission, TL_BAD_LOAD);
            return;
        }
    }
    if (admission->mine.mode == TL_ADOPT) {
        if (!(admission->mine.flags & TL_HISTORY) || !(admission->theirs.flags & TL_HISTORY))
            return;
        if (!tl_prior_joint(admission->mine.history, admission->theirs.history,
                            &admission->proof)) {
            tl_error(admission, TL_PROOF_ERROR);
            return;
        }
    }
    admission->approval = true;
    if (!admission->registered || !(admission->theirs.flags & TL_RECORDED))
        return;
    admission->prepared = true;
    if (!admission->verified || !(admission->theirs.flags & TL_READY))
        return;
    if ((admission->mine.flags ^ admission->theirs.flags) & TL_OCCUPIED) {
        tl_error(admission, TL_BAD_LOAD);
        return;
    }
    if (!(admission->mine.flags & TL_PAIRED)) {
        admission->mine.flags |= TL_PAIRED;
        if (admission->active)
            admission->mine.flags |= TL_PLAYING;
        admission->pulse = 0;
    }
    if ((admission->theirs.flags & TL_PAIRED) && !admission->admitted)
        admission->admitted = now;
}
#endif
