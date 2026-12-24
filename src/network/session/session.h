#ifndef TANDEM_SESSION_H
#define TANDEM_SESSION_H
/* Platform-independent campaign membership. A discovery record is not a
   member, a join request isn't a grant, and a grant isn't gameplay ready.
   The two-seat simulation consumes admitted members through duo.h only. */
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

enum {
    TS_SEATS = 8,
    TS_LABEL = 96,
    TS_AD_SECONDS = 90,
    TS_REVIEW_MS = 90000,
    TS_SILENCE_MS = 10000,
    TS_BIND_MS = 15000,
    TS_RETRY_MS = 950,
    TS_INVITE_MS = 120000
};

typedef struct {
    uint64_t id;
    char name[TS_LABEL];
} TsPilot;

enum TsStatus { TS_NONE, TS_RESERVED, TS_CONNECTED };

typedef struct {
    TsPilot pilot;
    uint64_t requested, grant, admitted;
    enum TsStatus state;
} TsMember;

typedef struct {
    uint64_t id, owner;
    unsigned count, capacity;
    TsMember members[TS_SEATS];
} TsRoom;

typedef struct {
    TsPilot pilot;
    uint64_t room, request, started, heard, sent;
} TsApplication;

typedef struct {
    uint64_t host, room, received, remaining;
    unsigned gameplay;
} TsInvitation;

typedef struct {
    uint64_t pilot, request, at;
} TsRefusal;

typedef struct {
    TsRoom room;
    TsApplication review, joining;
    TsInvitation invitation;
    TsRefusal refused[8];
    unsigned next;
} TsSession;

static inline bool ts_fresh(uint64_t now, uint64_t then, uint64_t limit) {
    return then && then <= now && now - then < limit;
}

static inline bool ts_invitation_current(const TsInvitation *inv, uint64_t now) {
    return inv->host && inv->room && inv->remaining <= TS_INVITE_MS
           && ts_fresh(now, inv->received, inv->remaining);
}

static inline const TsMember *ts_member(const TsRoom *room, uint64_t id) {
    if (id)
        for (unsigned i = 0; i < room->count && i < TS_SEATS; i++)
            if (room->members[i].pilot.id == id)
                return &room->members[i];
    return NULL;
}

static inline bool ts_open(const TsRoom *room) {
    return room->id && room->owner && room->count && room->count < room->capacity
           && room->capacity <= TS_SEATS;
}

static inline bool ts_host(TsSession *session, TsPilot host, unsigned capacity, uint64_t id,
                           uint64_t now) {
    if (!host.id || !id || !now || capacity < 2 || capacity > TS_SEATS || session->room.id
        || session->joining.request)
        return false;
    *session = (TsSession){.room = {.id = id, .owner = host.id, .capacity = capacity, .count = 1}};
    session->room.members[0] = (TsMember){.pilot = host, .state = TS_CONNECTED, .admitted = now};
    return true;
}

static inline bool ts_join(TsSession *session, TsPilot owner, uint64_t self, uint64_t room,
                           uint64_t request, uint64_t now) {
    if (!owner.id || !self || owner.id == self || !room || !request || room == request || !now
        || session->room.id || session->joining.request)
        return false;
    session->joining =
        (TsApplication){.pilot = owner, .room = room, .request = request, .started = now};
    session->invitation = (TsInvitation){0};
    return true;
}

static inline bool ts_waiting(const TsApplication *a, uint64_t now) {
    return a->request && ts_fresh(now, a->started, TS_REVIEW_MS)
           && ts_fresh(now, a->heard ? a->heard : a->started, TS_SILENCE_MS);
}

static inline bool ts_matches(const TsApplication *a, uint64_t from, uint64_t room,
                              uint64_t request) {
    return request && request == a->request && a->pilot.id == from && a->room == room;
}

static inline void ts_forget_request(TsSession *session, uint64_t now) {
    const TsApplication *a = &session->review;
    if (a->request)
        session->refused[session->next++ % 8] = (TsRefusal){a->pilot.id, a->request, now};
    session->review = (TsApplication){0};
}

enum TsDecision { TS_INVALID, TS_PENDING, TS_BUSY, TS_REFUSED, TS_GRANTED };

/* Authenticated transport supplies the actual sender. An early retry
   refreshes only liveness, not the decision clock or a different ticket. */
static inline enum TsDecision ts_consider(TsSession *session, TsPilot applicant, uint64_t id,
                                          uint64_t ticket, uint64_t now) {
    TsRoom *room = &session->room;
    if (!id || id != room->id || !applicant.id || !ticket || ticket == id
        || applicant.id == room->owner || !now)
        return TS_INVALID;
    const TsMember *member = ts_member(room, applicant.id);
    if (member && member->requested == ticket && member->state == TS_RESERVED
        && ts_fresh(now, member->admitted, TS_BIND_MS))
        return TS_GRANTED;
    for (unsigned i = 0; i < 8; i++)
        if (session->refused[i].request == ticket && session->refused[i].pilot == applicant.id
            && ts_fresh(now, session->refused[i].at, TS_REVIEW_MS))
            return TS_REFUSED;
    if (member || !ts_open(room))
        return TS_BUSY;
    TsApplication *a = &session->review;
    if (a->request) {
        if (!ts_matches(a, applicant.id, id, ticket))
            return TS_BUSY;
        if (!ts_waiting(a, now)) {
            ts_forget_request(session, now);
            return TS_REFUSED;
        }
        a->heard = now;
    } else
        *a = (TsApplication){
            .pilot = applicant, .room = id, .request = ticket, .started = now, .heard = now};
    return TS_PENDING;
}

static inline bool ts_reserve(TsRoom *room, TsPilot who, uint64_t ticket, uint64_t grant,
                              uint64_t now) {
    if (!ts_open(room) || !ticket || !grant || !now || grant == ticket || grant == room->id
        || !who.id || !who.name[0] || ts_member(room, who.id))
        return false;
    room->members[room->count++] = (TsMember){
        .pilot = who, .requested = ticket, .grant = grant, .admitted = now, .state = TS_RESERVED};
    return true;
}

static inline bool ts_accept(TsSession *session, uint64_t who, uint64_t request, uint64_t grant,
                             uint64_t now) {
    TsApplication *a = &session->review;
    if (!ts_matches(a, who, session->room.id, request) || !ts_waiting(a, now)
        || !ts_reserve(&session->room, a->pilot, request, grant, now))
        return false;
    *a = (TsApplication){0};
    return true;
}

static inline bool ts_admit(TsSession *session, TsPilot me, uint64_t owner, uint64_t id,
                            uint64_t request, uint64_t grant, unsigned cap, uint64_t now) {
    const TsApplication *j = &session->joining;
    if (!ts_matches(j, owner, id, request) || !ts_waiting(j, now) || !me.id || me.id == owner
        || cap < 2 || cap > TS_SEATS || !grant || grant == id || grant == request
        || session->room.id)
        return false;
    TsRoom room = {.id = id, .owner = owner, .capacity = cap, .count = 1};
    room.members[0] = (TsMember){.pilot = j->pilot, .state = TS_CONNECTED, .admitted = now};
    if (!ts_reserve(&room, me, request, grant, now))
        return false;
    session->room = room;
    session->joining = (TsApplication){0};
    return true;
}

static inline bool ts_confirm(TsRoom *room, uint64_t pilot, uint64_t grant) {
    for (unsigned i = 0; i < room->count; i++) {
        TsMember *member = room->members + i;
        if (member->pilot.id == pilot && grant && member->grant == grant) {
            member->state = TS_CONNECTED;
            return true;
        }
    }
    return false;
}

static inline bool ts_remove(TsRoom *room, uint64_t id) {
    if (id == room->owner)
        return false;
    for (unsigned i = 0; i < room->count; i++)
        if (room->members[i].pilot.id == id) {
            memmove(room->members + i, room->members + i + 1,
                    (room->count - i - 1) * sizeof(TsMember));
            room->members[--room->count] = (TsMember){0};
            return true;
        }
    return false;
}

/* UI handoff: copy the specific displayed subject, not a page number.
   No Steam object, in-game pointer or network call on a menu thread. */
enum TsOp {
    TS_NOOP,
    TS_CREATE,
    TS_CLOSE,
    TS_BROWSE,
    TS_REQUEST,
    TS_CANCEL,
    TS_ACCEPT,
    TS_DECLINE,
    TS_INVITE,
    TS_SEND_INVITE
};

typedef struct {
    unsigned op;
    uint64_t peer, token;
} TsIntent;

/* A closing route is not a party. No gameplay state, campaign authority
   or active membership survives the user's explicit leave. */
typedef struct {
    uint64_t peer, local, remote, start, sent;
    bool reply, ack;
} TsDeparture;

enum TsEvent {
    TS_IDLE,
    TS_CLOSED,
    TS_DENIED,
    TS_REVIEWING,
    TS_MOVED,
    TS_EXPIRED,
    TS_UNAVAILABLE,
    TS_INVITED,
    TS_SENT,
    TS_INVITE_ERROR,
    TS_HIDDEN,
    TS_DISCONNECTED,
    TS_VERSION
};

typedef struct {
    TsSession session;
    TsIntent intent;
    TsDeparture departing;
    uint64_t owner, posted, heartbeat, attempt, notice_at, invited_at, features_at, polled;
    unsigned notice, departed, received_close, receipts;
    bool enabled, lobby, overlay, invite, refresh;
} TsService;

/* Keep the last published ID until Steam acknowledges removal. Its
   presence alone is not proof a friend can still see this campaign. */
static inline bool ts_listed(const TsService *service, uint64_t now) {
    return service->posted && service->posted == service->session.room.id
           && ts_fresh(now, service->heartbeat, TS_AD_SECONDS * 1000u);
}

static inline bool ts_post(TsService *service, unsigned op, uint64_t peer, uint64_t token) {
    if (!service->enabled || !op || op > TS_SEND_INVITE || service->intent.op)
        return false;
    service->intent = (TsIntent){op, peer, token};
    return true;
}

static inline void ts_notice(TsService *service, unsigned kind, uint64_t now) {
    service->notice = kind;
    service->notice_at = now;
}
#endif
