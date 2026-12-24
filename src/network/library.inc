/* Single worker. No Steam calls, message decoding, cryptographic provider,
   profile inspection or mailbox I/O on an AC6 thread. */
#if defined(TANDEM_LIBRARY_FIXTURE) && !defined(_WIN32)
#include <library_files.h>
#else
#include "recovery/files.h"
#endif

#include "content/missions.h"
static PointFiles library_files;
static bool member_key(uint64_t who, uint8_t out[32]);

static bool library_identity(TlLibrary *library) {
    if (!tl_pinned(library))
        return false;
    if (library->port) {
        if (!api.self)
            return false;
        if (library->local)
            return api.self == library->local;
        uint8_t local[32];
        if (!member_key(api.self, local) || memcmp(local, library->port->member, sizeof local))
            return false;
        library->local = api.self;
        return true;
    }
    if (library->selection.status != TDP_COMPILED)
        return false;
    PointFiles *d = &library_files;
    if (d->ready)
        return api.self && library->local == api.self;
    if (!api.self || !point_open(d) || !point_path(d->read, d->root, L".campaign-display")
        || !point_path(d->write, d->root, L".campaign-local"))
        return false;
    /* A new launcher publishes a new session before AC6 starts. If an
       answer already exists for this session before our first request,
       both files survived an interrupted run. The first serial can repeat. */
    TlResponse prior;
    if (point_read(d->read, &prior, sizeof prior) && prior.magic == TL_MAGIC
        && point_equal(prior.session, d->key))
        return false;
    char text[36] = {0};
    memcpy(text, &d->key, 16);
    if (snprintf(text + 16, sizeof text - 16, "%llu", (unsigned long long)api.self) != 17
        || !point_hash(text, 33, d->owner))
        return false;
    library->local = api.self;
    d->ready = true;
    return true;
}

static bool member_key(uint64_t who, uint8_t out[32]) {
    char text[32];
    return who && snprintf(text, sizeof text, "personal:%llu", (unsigned long long)who) == 26
           && point_hash(text, 26, out);
}

static void library_seek(WingLink *link) {
    TlFlight *admission = &link->library.flight;
    if (!admission->registered || !tl_private(&link->library) || !link->online
        || !link->service.lobby || link->peer.id || admission->error)
        return;
    if (admission->mate && !is_friend(admission->mate)) {
        admission->mate = 0;
        admission->cursor = 0;
        admission->hello = (TlHello){0};
    }
    if (!admission->mate) {
        if (admission->search_at && link->now < admission->search_at)
            return;
        int n = api.Count(api.friends, STEAM_FRIENDS);
        if (n < 0 || n > TC_FRIEND_LIMIT) {
            admission->search_at = link->now + 2200;
            return;
        }
        /* Work is independent of friend visibility or page order. Do
           not hash a large friends list every frame or retain raw IDs. */
        for (unsigned count = 0; count < 48 && admission->cursor < (unsigned)n; count++) {
            uint64_t id = api.Id(api.friends, (int)admission->cursor++, STEAM_FRIENDS);
            uint8_t key[32];
            if (member_key(id, key) && !memcmp(key, admission->card.mate, 32) && is_friend(id)) {
                admission->mate = id;
                break;
            }
        }
        if (!admission->mate && admission->cursor >= (unsigned)n) {
            admission->cursor = 0;
            admission->search_at = link->now + 2500;
        }
    }
    if (admission->mate && !admission->hello.nonce) {
        uint32_t opened = api.Seconds(api.utils);
        if (!opened)
            return;
        admission->hello = (TlHello){.magic = TL_HELLO,
                                     .version = TC_VERSION,
                                     .id = admission->card.id,
                                     .nonce = session_random(),
                                     .room = session_random(),
                                     .opened = opened,
                                     .priority = admission->as_lead};
        if (!tl_hello(&admission->hello)) {
            tl_error(admission, TL_CHANNEL_ERROR);
            return;
        }
        api.Relay(api.network);
    }
}

static bool library_edit(unsigned op) {
    return op == TL_RENAME || op == TL_DELETE || op == TL_SWITCH;
}

static void library_failure(TlLibrary *library, unsigned op, unsigned why, uint64_t now) {
    if (op == TL_SOURCES) {
        library->fetching_sources = false;
        library->error = why;
        return;
    }
    if (op == TL_LIST || op == TL_RELEASE || library_edit(op)) {
        if (library_edit(op))
            library->management = (TlRequest){0};
        library->refresh = false;
        library->error = why;
        library->next = now + 1700;
        if (op == TL_LIST || (library_edit(op) && why == TL_UNAVAILABLE))
            library->loaded = false;
    } else if (op == TL_ENTERED || op == TL_ADVANCE) {
        /* A display update is not a save or permission. Never interrupt
           a live mission simply because the launcher went away. */
        library->next = now + 3000;
        library->error = why;
    } else
        tl_error(&library->flight, why);
}

static void library_reply(TlLibrary *library, const TlRequest *request, const TlResponse *response,
                          uint64_t now) {
    TlFlight *admission = &library->flight;
    if (library->cancel && request->op != TL_LIST && request->op != TL_RELEASE
        && !library_edit(request->op))
        return;
    if (response->code) {
        library_failure(library, request->op, response->code, now);
        return;
    }
    if (request->op == TL_SOURCES) {
        library->fetching_sources = false;
        if (!tl_catalog(response)) {
            library->error = TL_UNAVAILABLE;
            return;
        }
        library->error = 0;
        library->sources = *response;
        return;
    }
    if (request->op == TL_LIST || request->op == TL_RELEASE || library_edit(request->op)) {
        if (!tl_catalog(response)) {
            library_failure(library, request->op, TL_UNAVAILABLE, now);
            return;
        }
        library->shelf = *response;
        if (request->op == TL_SWITCH) {
            library->quit_requested = request->mission && (response->flags & TL_SWITCHING);
            library->quit_ticket = library->quit_requested ? ++library->ticket : 0;
        }
        if (library_edit(request->op))
            library->management = (TlRequest){0};
        library->loaded = true;
        library->refresh = false;
        library->error = 0;
        library->page = response->page;
        return;
    }
    if (request->op == TL_PRIOR && !point_empty(request->proof)) {
        const TlSignal *proposal = admission->reviewed ? &admission->mine : &admission->theirs;
        if (!admission->mode || !point_equal(proposal->id, request->id)
            || !point_equal(proposal->origin, request->proof))
            return;
        const TlCard *from = &response->selected;
        if (!tl_card(from) || !(from->flags & TL_CAN_COPY) || !point_equal(from->id, request->proof)
            || memcmp(from->mate, request->mate, 32) || point_empty(response->history[0])) {
            tl_error(admission, TL_NO_ORIGINAL);
            return;
        }
        admission->source = *from;
        admission->proof = response->history[0];
        if (admission->reviewed) {
            admission->mine.flags |= TL_HISTORY;
            admission->mine.history[0] = admission->proof;
            admission->pulse = 0;
        }
        return;
    }
    if (!admission->mode || !point_equal(request->id, admission->mine.id))
        return;
    if (request->op == TL_PRIOR) {
        memcpy(admission->mine.history, response->history, sizeof response->history);
        admission->mine.flags |= TL_HISTORY;
        admission->pulse = 0;
        return;
    }
    const TlCard *card = &response->selected;
    if (!tl_card(card) || tl_gameplay(card) != TD_GAMEPLAY || !point_equal(card->id, request->id)
        || (request->op == TL_CREATE && !point_equal(card->origin, admission->mine.origin))
        || memcmp(card->name, admission->mine.name, TL_NAME)
        || (admission->card.slot
            && (admission->card.slot != card->slot || memcmp(admission->card.mate, card->mate, 32)))
        || (card->flags & (TL_MISSING | TL_FOREIGN))) {
        library_failure(library, request->op, TL_BAD_LOAD, now);
        return;
    }
    switch (request->op) {
        case TL_CREATE:
        case TL_LINK:
        case TL_SELECT:
            if (request->op != TL_SELECT && memcmp(request->mate, card->mate, 32)) {
                tl_error(admission, TL_WRONG);
                return;
            }
            unsigned label = admission->card.flags & TL_REPEATED;
            admission->card = *card;
            admission->card.flags |= label;
            /* The launcher has just checked this slot. Recovery and any
               ambiguous destination keep the original paired title path. */
            if (request->op == TL_SELECT && !admission->mine.recover
                && (card->flags & TL_GARAGE_READY))
                admission->solo = true;
            admission->registered = true;
            admission->mine.flags |= TL_RECORDED;
            admission->pulse = 0;
            break;
        case TL_BOUND:
            if (!(card->flags & TL_INITIALIZED)
                || !!(card->flags & TL_STARTED) != !!request->page) {
                tl_error(admission, TL_BAD_LOAD);
                return;
            }
            admission->card = *card;
            admission->verified = true;
            admission->mine.flags |= TL_READY | (request->page ? TL_OCCUPIED : 0);
            admission->pulse = 0;
            break;
        case TL_ENTERED:
        case TL_ADVANCE:
            admission->entered = true;
            admission->card = *card;
            library->recorded = request->book;
            library->last = request->mission;
            library->recorded_place = request->page;
            library->error = 0;
            library->next = 0;
            break;
    }
}

static bool library_enqueue(WingLink *link, unsigned op) {
    TlLibrary *library = &link->library;
    TlFlight *admission = &library->flight;
    PointFiles *d = &library_files;
    if (library->io.op || (!library->port && !d->ready) || !api.self || api.self != library->local)
        return false;
    TlRequest request = {.magic = TL_MAGIC,
                         .session = library->port ? library->port->session : d->key,
                         .op = op,
                         .serial = ++library->serial};
    memcpy(request.owner, library->port ? library->port->local : d->owner, sizeof request.owner);
    const TlSignal *proposal = admission->reviewed ? &admission->mine : &admission->theirs;
    if (op == TL_SOURCES)
        request.page = library->source_page;
    else if (op == TL_LIST)
        request.page = library->page;
    else if (library_edit(op)) {
        if (library->management.op != op || admission->mode || !library->title
            || (op != TL_SWITCH && point_empty(library->management.id)))
            return false;
        request.id = library->management.id;
        request.page = library->management.page;
        request.mission = library->management.mission;
        memcpy(request.mate, library->management.mate, 32);
        memcpy(request.name, library->management.name, sizeof request.name);
    } else {
        request.id = op == TL_PRIOR ? proposal->id : admission->mine.id;
        if (point_empty(request.id))
            return false;
    }
    if (op == TL_CREATE || op == TL_PRIOR || op == TL_LINK) {
        if (!admission->mate || link->peer.id != admission->mate
            || (!admission->reviewed && !(op == TL_PRIOR && !point_empty(proposal->origin)))
            || !is_friend(admission->mate)
            || (!library->port && !point_account(d, api.self, admission->mate))
            || !member_key(admission->mate, request.mate)) {
            tl_error(admission, TL_WRONG);
            return false;
        }
        if (!library->port)
            memcpy(request.partner, d->partner, 32);
        memcpy(request.name, admission->mine.name, TL_NAME);
        friendly_label(request.wing, sizeof request.wing, link->peer.name);
        if (op == TL_LINK)
            request.proof = admission->proof;
        else if (op == TL_CREATE || op == TL_PRIOR)
            request.proof = proposal->origin;
    }
    if (op == TL_BOUND)
        request.page = admission->profile_status == AC_OCCUPIED;
    if (op == TL_ENTERED || op == TL_ADVANCE) {
        request.book = library->progress;
        request.mission = library->mission;
        if (!library->port)
            request.page = library->place;
    }
    library->io = request;
    library->queued = link->now;
    library->sent = 0;
    library->read = 0;
    return true;
}

static void library_io(TlLibrary *library, uint64_t now) {
    if (!library->io.op)
        return;
    PointFiles *d = &library_files;
    if (now - library->queued > (library->io.op == TL_LINK ? 60000u : 16000u)) {
        library_failure(library, library->io.op, TL_UNAVAILABLE, now);
        library->io = (TlRequest){0};
        return;
    }
    if (!library->sent) {
        if (library->port ? tl_submit(library->port, &library->io)
                          : mailbox_write(d, &library->io, sizeof library->io, library->io.serial))
            library->sent = now;
        return;
    }
    if (ts_fresh(now, library->read, 32))
        return;
    library->read = now;
    TlResponse response;
    if (!(library->port ? tl_collect(library->port, &response)
                        : point_read(d->read, &response, sizeof response))
        || response.magic != TL_MAGIC || !point_equal(response.session, library->io.session)
        || response.serial != library->io.serial || response.code > TL_NO_ORIGINAL)
        return;
    library_reply(library, &library->io, &response, now);
    library->io = (TlRequest){0};
}

static void library_reset(WingLink *link) {
    TlLibrary *library = &link->library;
    TlFlight *admission = &library->flight;
    TsSession *session = &link->service.session;
    if (link->peer.id)
        wing_leave(link);
    else {
        if (link->online && session->joining.request)
            session_send(session->joining.pilot.id, TS_WITHDRAW, session->joining.room,
                         session->joining.request, 0);
        if (link->online && session->review.request)
            session_send(session->review.pilot.id, TS_NO, session->review.room,
                         session->review.request, 0);
        session_reset(link);
    }
    /* The worker can have selected the ID before the UI learns that fact.
       Its release operation is idempotent and checks the *same* ID. */
    if (admission->registered || (library->port && !point_empty(admission->mine.id)))
        library_enqueue(link, TL_RELEASE);
    *admission = (TlFlight){0};
    library->cancel = library->waiting = false;
    library->observed = 0;
    library->mission = library->last = 0;
    library->place = library->recorded_place = TL_PLACE_UNKNOWN;
    library->progress = library->recorded = (PointBook){0};
    tl_request_list(library, 0);
}

static void library_start(WingLink *link) {
    TlLibrary *library = &link->library;
    TlFlight *admission = &library->flight;
    if (!library->title || !library->can_play || !link->service.lobby || !link->online)
        return;
    if ((admission->mode == TL_NEW || admission->mode == TL_ADOPT) && !admission->requested) {
        if ((point_empty(admission->mine.id)
             && BCryptGenRandom(NULL, (PUCHAR)&admission->mine.id, sizeof admission->mine.id,
                                BCRYPT_USE_SYSTEM_PREFERRED_RNG)
                    < 0)
            || point_empty(admission->mine.id)) {
            tl_error(admission, TL_UNAVAILABLE);
            return;
        }
        if (!ts_post(&link->service, TS_CREATE, 0, 0))
            tl_error(admission, TL_CHANNEL_ERROR);
        admission->requested = link->now;
    }
}

static void library_profile(WingLink *link) {
    TlLibrary *library = &link->library;
    TlFlight *admission = &library->flight;
    if (!library->can_play || !library->title || admission->issued || !admission->prepared
        || !admission->registered || admission->error)
        return;
    if ((admission->card.flags & TL_FOREIGN) || (!admission->solo && !tl_match(admission)))
        return;
    if (!admission->job.ticket) {
        admission->job =
            (AcActivation){.ticket = ++library->ticket,
                           .slot = admission->card.slot,
                           .action = (admission->card.flags & TL_EMPTY) ? AC_CREATE : AC_CHECK};
    }
    if (library->activated >> 8 == admission->job.ticket) {
        admission->profile_status = (unsigned)(library->activated & 255u);
        if (admission->profile_status >= AC_NO_PROFILE) {
            tl_error(admission, TL_GAME_ERROR);
            return;
        }
        if (admission->profile_status == AC_SENT) {
            admission->issued = true;
            admission->sent_at = link->now;
            return;
        }
        if (admission->profile_status == AC_VACANT && (admission->card.flags & TL_STARTED)) {
            tl_error(admission, TL_BAD_LOAD);
            return;
        }
        if (admission->profile_status == AC_OCCUPIED && (admission->card.flags & TL_EMPTY)) {
            tl_error(admission, TL_BAD_LOAD);
            return;
        }
        if (!admission->verified
            && (admission->profile_status == AC_VACANT || admission->profile_status == AC_OCCUPIED))
            library_enqueue(link, TL_BOUND);
    }
    if (!admission->verified || !library->waiting)
        return;
    if (admission->solo) {
        if ((admission->card.flags & TL_STARTED)
            && (admission->card.clears || admission->card.cycle > 1)
            && admission->profile_status == AC_OCCUPIED)
            admission->job.action = AC_PROCEED;
        return;
    }
    if (!tl_agreed(admission, link->flow.room) || !tc_alive(&link->flow, link->now)
        || !ts_fresh(link->now, admission->peer_at, 1800) || !admission->admitted)
        return;
    if (admission->mine.recover || admission->theirs.recover)
        return;
    /* A peer who is already at the garage can invite the original
       pilot back, not pull them into a running mission. */
    if ((admission->theirs.flags & TL_PLAYING) && !admission->theirs.armed
        && (link->flow.mission != AC6_GARAGE_MISSION || admission->profile_status != AC_OCCUPIED))
        return;
    if (!(admission->theirs.flags & TL_PLAYING)
        && !(admission->mine.armed && admission->theirs.armed))
        return;
    admission->job.action = AC_PROCEED;
}

static void library_pair(WingLink *link) {
    TlLibrary *library = &link->library;
    TlFlight *admission = &library->flight;
    if (link->peer.id && tc_alive(&link->flow, link->now) && link->flow.room) {
        if (!admission->room) {
            TsBinding pair;
            if (!ts_duo(&link->service.session.room, api.self, &pair)
                || pair.peer.id != link->peer.id
                || (admission->mode == TL_RESUME && admission->mate != link->peer.id)
                || (admission->mode == TL_BROWSE && link->flow.host)
                || ((admission->mode == TL_NEW || admission->mode == TL_ADOPT)
                    && !link->flow.host)) {
                tl_error(admission, TL_WRONG);
                return;
            }
            admission->room = link->flow.room;
            admission->mate = link->peer.id;
            admission->pulse = 0;
        }
        if (admission->mate != link->peer.id || admission->room != link->flow.room) {
            tl_error(admission, TL_WRONG);
            return;
        }
        /* Inspect each pilot's own source before collecting consent.
           No slot is reserved until both approved progress stamps agree. */
        const TlSignal *offer = admission->reviewed ? &admission->mine : &admission->theirs;
        if (!admission->error && !point_empty(offer->origin) && point_empty(admission->proof)) {
            if (!td_accepts_original(TD_GAMEPLAY) || offer->mode != TL_NEW)
                tl_error(admission, TL_NO_ORIGINAL);
            else
                library_enqueue(link, TL_PRIOR);
        }
        tl_barrier(admission, link->now);
        if (!admission->error && admission->reviewed && tl_match(admission)) {
            if (admission->mine.mode == TL_ADOPT && !(admission->mine.flags & TL_HISTORY))
                library_enqueue(link, TL_PRIOR);
            if (admission->approval && !admission->registered && admission->mine.mode != TL_RESUME)
                library_enqueue(link, admission->mine.mode == TL_ADOPT ? TL_LINK : TL_CREATE);
        }
        /* Announce entry at setup cadence until both players are in,
           including a short burst after the first play receipt. One
           lost datagram shouldn't make the garage look unpaired. */
        bool settled = tl_crew_present(admission, link->flow.room) && admission->admitted
                       && !ts_fresh(link->now, admission->admitted, 3000)
                       && !ts_fresh(link->now, admission->playing_since, 1800);
        if ((admission->reviewed || (admission->error && admission->mine.flags == TL_REJECT))
            && tl_valid_signal(&admission->mine)
            && !ts_fresh(link->now, admission->pulse, settled ? 1450 : 165)) {
            /* Names are local labels once a campaign exists. Only the
               original setup proposal needs to share a chosen name. */
            TlSignal outgoing = admission->mine;
            if (outgoing.mode == TL_RESUME)
                memcpy(outgoing.name, (char[TL_NAME]){"CAMPAIGN"}, TL_NAME);
            if (wing_send(link, TL_PACKET, &outgoing, sizeof outgoing, false))
                admission->pulse = link->now;
        }
    } else if (admission->room && !admission->active
               && (!link->peer.id || link->flow.ended
                   || (admission->peer_at && link->now - admission->peer_at > 16000)))
        tl_error(admission, TL_DISCONNECTED);
}

void wing_library(WingLink *link, bool lobby) {
    TlLibrary *library = &link->library;
    if (!library->enabled || !api.self || !tdp_ready(&library->selection))
        return;
    if (!library->port && !library_files.ready && link->now < library->next)
        return;
    if (!library_identity(library)) {
        library->error = TL_UNAVAILABLE;
        library->next = link->now + 1150;
        return;
    }
    library_io(library, link->now);
    if (library->cancel) {
        if (!library->io.op)
            library_reset(link);
        return;
    }
    if (library->fetching_sources && !library->flight.mode) {
        if (!library->io.op && !library_enqueue(link, TL_SOURCES))
            library_failure(library, TL_SOURCES, TL_UNAVAILABLE, link->now);
        return;
    }
    if (library->management.op) {
        unsigned op = library->management.op;
        if (!library->io.op && !library_enqueue(link, op))
            library_failure(library, op, TL_UNAVAILABLE, link->now);
        return;
    }
    if (library->refresh || !library->loaded) {
        if (link->now >= library->next && !library->io.op)
            library_enqueue(link, TL_LIST);
        return;
    }
    TlFlight *admission = &library->flight;
    if (!admission->mode)
        return;
    if (!admission->error) {
        if (lobby)
            library_start(link);
        if (admission->mode == TL_RESUME && !admission->registered)
            library_enqueue(link, TL_SELECT);
        if (admission->solo)
            admission->prepared = true;
        else if (lobby)
            library_seek(link);
    }
    if (!admission->solo)
        library_pair(link);
    if (admission->error)
        return;
    library_profile(link);
    if (admission->active && !library->io.op && link->now >= library->next) {
        if (!admission->entered)
            library_enqueue(link, TL_ENTERED);
        else if ((!library->port && library->place && library->place != library->recorded_place)
                 || (library->progress.cycle
                     && (memcmp(&library->progress, &library->recorded, sizeof library->progress)
                         || library->mission != library->last)))
            library_enqueue(link, TL_ADVANCE);
    }
}
