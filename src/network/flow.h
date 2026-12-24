#ifndef TANDEM_CAMPAIGN_FLOW_H
#define TANDEM_CAMPAIGN_FLOW_H
/*
 * Private duo above Steam's authenticated, message-oriented transport.
 * No lobby advertisement, direct address, public game matchmaking, or
 * Steam ID in game frames. Friends select one another in the game. Only
 * the selected, authenticated peer may send game frames. Nonces identify openings, not users.
 */
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stddef.h>

enum {
    TC_VERSION = 0x54433132,
    TC_HELLO = 0,
    TC_LEAVE = 1,
    TC_FRAME = 2,
    TC_HOLD = 3,
    TC_MARK = 4,
    TC_MARK_ACK = 8,
    TC_COMMANDS = 128,
    TC_LIMIT = 16384,
    TC_SMALL = 1000,
    TC_CHANNEL = 0x54414336,
    TC_LATE = 1000,
    TC_REOPEN = 5200
};

typedef struct {
    uint32_t version;
    uint16_t kind;
    uint8_t host, reliable;
    uint64_t sender, echo, serial, epoch;
    uint64_t sample_ms;
    int32_t mission;
    uint32_t scene;
    uint16_t bytes, flags;
    uint32_t term;
} TcHead;

_Static_assert(sizeof(TcHead) == 64 && offsetof(TcHead, sender) == 8, "campaign header");

typedef struct {
    TcHead h;
    uint8_t data[TC_LIMIT];
} TcPacket;

typedef struct {
    uint64_t local, remote, room, last_seen, next, latest[TC_COMMANDS];
    uint64_t generation, peer_time, peer_seen, first, latest_scene;
    uint64_t cohorts[4]; /* received datagrams, not actor state */
    int32_t mission;
    uint32_t scene;
    bool host, accepted, hello, ended, conflict, incompatible;
} TcFlow;

/* A motion frame or a command batch can contain different actors
   from another frame of exactly the same kind and sample time.
   Position, ACS, charge and driver consumers each check the actor's
   own serial. Retain same-attempt siblings when a later batch arrives
   first. No second processing of a vote, event, attack or pilot pose. */
enum {
    TC_MOTION = 32,
    TC_STRESS = 34,
    TC_CHARGE = 36,
    TC_DRIVE = 42,
    TC_ROSTER = 45,
    TC_DELIVERY = 46,
    TC_DIRECTORY = 47,
    TC_RECOVER = 48
};

static inline unsigned tc_cohort(unsigned kind) {
    switch (kind) {
        case TC_MOTION:
            return 1;
        case TC_STRESS:
            return 2;
        case TC_CHARGE:
            return 3;
        case TC_DRIVE:
            return 4;
        default:
            return 0;
    }
}

static inline bool tc_open(TcFlow *flow, uint64_t token, bool host, uint64_t now) {
    if (!flow || !token || !now)
        return false;
    *flow = (TcFlow){.local = token, .host = host, .first = now, .mission = -1};
    return true;
}

static inline bool tc_alive(const TcFlow *flow, uint64_t now) {
    return flow->accepted && !flow->ended && flow->last_seen && now >= flow->last_seen
           && now - flow->last_seen < TC_LATE;
}

/* A newer sample already received puts a lower bound on the time
   spent by this one in a different queue. Both differences are local
   to one clock. Never subtract uptime on one PC from the other's. */
static inline uint32_t tc_age(const TcFlow *flow, uint64_t sample, uint64_t now) {
    if (!sample || !flow->peer_seen || flow->peer_time < sample || now < flow->peer_seen)
        return 0;
    uint64_t lag = flow->peer_time - sample, elapsed = now - flow->peer_seen;
    if (lag >= UINT32_MAX || elapsed >= UINT32_MAX - lag)
        return UINT32_MAX;
    return (uint32_t)(lag + elapsed);
}

static inline bool tc_len(uint16_t kind, size_t len, bool reliable) {
    if (kind >= TC_COMMANDS || len > (reliable ? TC_LIMIT : TC_SMALL))
        return false;
    return kind <= TC_LEAVE ? len == 0 : len != 0;
}

static inline bool tc_prepare(TcFlow *flow, TcHead *out, uint16_t kind, size_t len, bool reliable,
                              uint64_t epoch, int32_t mission, uint32_t scene, uint64_t now) {
    if (!flow || !out || flow->ended || !tc_len(kind, len, reliable) || !flow->local || !epoch
        || !now || (kind > TC_LEAVE && !tc_alive(flow, now)) || flow->next == UINT64_MAX)
        return false;
    *out = (TcHead){.version = TC_VERSION,
                    .kind = kind,
                    .host = (uint8_t)flow->host,
                    .reliable = (uint8_t)reliable,
                    .sender = flow->local,
                    .echo = flow->remote,
                    .serial = ++flow->next,
                    .epoch = epoch,
                    .sample_ms = now,
                    .mission = mission,
                    .scene = scene,
                    .bytes = (uint16_t)len};
    return true;
}

enum TcResult { TC_IGNORE, TC_CONNECTED, TC_REFRESH, TC_RESET, TC_GOODBYE, TC_CONTENT };

static inline enum TcResult tc_take(TcFlow *flow, const TcHead *header, size_t wire_size,
                                    uint64_t now) {
    if (!flow || !header || !flow->local || flow->ended || !now || wire_size < sizeof(*header))
        return TC_IGNORE;
    if (header->version != TC_VERSION) {
        if ((header->version >> 8) == (TC_VERSION >> 8))
            flow->incompatible = true;
        return TC_IGNORE;
    }
    if (header->host > 1 || header->reliable > 1 || header->flags || header->term || !header->sender
        || !header->serial || !header->epoch || !header->sample_ms || header->sender == flow->local
        || header->bytes != wire_size - sizeof(*header)
        || !tc_len(header->kind, header->bytes, header->reliable) || header->mission < -1
        || header->mission > 10000000)
        return TC_IGNORE;
    if (header->host == flow->host) {
        if (!flow->accepted && !flow->remote && header->kind == TC_HELLO
            && (!header->echo || header->echo == flow->local))
            flow->conflict = true;
        return TC_IGNORE;
    }
    if (header->echo && header->echo != flow->local)
        return TC_IGNORE;
    bool replaced = false;
    if (flow->remote != header->sender) {
        if (header->kind != TC_HELLO)
            return TC_IGNORE;
        if (flow->remote) {
            if (flow->last_seen && (now < flow->last_seen || now - flow->last_seen < TC_REOPEN))
                return TC_IGNORE;
            replaced = true;
        }
        flow->remote = header->sender;
        flow->accepted = false;
        flow->generation = 0;
        flow->latest_scene = 0;
        flow->room = 0;
        flow->peer_time = flow->peer_seen = 0;
        memset(flow->latest, 0, sizeof(flow->latest));
        memset(flow->cohorts, 0, sizeof(flow->cohorts));
    }
    unsigned lane = tc_cohort(header->kind);
    uint64_t latest = flow->latest[header->kind];
    if (header->serial <= latest) {
        uint64_t back = latest - header->serial;
        if (!lane || !back || back >= 64 || header->reliable || flow->host || !tc_alive(flow, now)
            || header->echo != flow->local || header->epoch != flow->generation
            || header->scene != flow->scene || header->mission != flow->mission
            || header->sample_ms > flow->peer_time || tc_age(flow, header->sample_ms, now) > 125)
            return TC_IGNORE;
        uint64_t mask = UINT64_C(1) << back;
        if (flow->cohorts[lane - 1] & mask)
            return TC_IGNORE;
        flow->cohorts[lane - 1] |= mask;
        /* Never change the peer clock, newest scene or liveness from
           an old sibling. The world receiver rechecks the entire row. */
        return TC_CONTENT;
    }
    if (!header->echo) {
        if (header->kind != TC_HELLO || flow->accepted)
            return TC_IGNORE;
        flow->latest[header->kind] = header->serial;
        flow->hello = true;
        flow->conflict = false;
        flow->incompatible = false;
        return replaced ? TC_RESET : TC_REFRESH;
    }
    if (!flow->accepted && header->kind != TC_HELLO)
        return TC_IGNORE;
    if (header->epoch < flow->generation)
        return TC_IGNORE;
    if (lane) {
        uint64_t jump = header->serial - latest;
        uint64_t prior = flow->cohorts[lane - 1];
        flow->cohorts[lane - 1] = jump >= 64 ? 1 : ((prior << jump) | 1);
    }
    flow->latest[header->kind] = header->serial;
    if (header->kind == TC_LEAVE) {
        flow->ended = true;
        flow->accepted = false;
        return TC_GOODBYE;
    }
    bool first = !flow->accepted;
    flow->accepted = true;
    flow->hello = true;
    flow->conflict = flow->incompatible = false;
    flow->last_seen = now;
    /* Joint room changes if either consenting endpoint opens a new
       flight. This value only namespaces diagnostics and in-memory state. */
    uint64_t a = flow->host ? flow->local : flow->remote,
             b = flow->host ? flow->remote : flow->local;
    flow->room = a ^ ((b << 17) | (b >> 47));
    if (!flow->room)
        flow->room = 1;
    if (header->serial > flow->latest_scene) {
        flow->latest_scene = header->serial;
        flow->generation = header->epoch;
        flow->mission = header->mission;
        flow->scene = header->scene;
        if (header->sample_ms > flow->peer_time) {
            flow->peer_time = header->sample_ms;
            flow->peer_seen = now;
        }
    }
    if (header->kind == TC_HELLO)
        return first ? TC_CONNECTED : TC_REFRESH;
    /* Do not rewind a generation because an earlier channel finally
       arrived. Reliable messages are ordered within a message kind. */
    if (header->epoch != flow->generation
        || (!header->reliable && flow->peer_time > header->sample_ms
            && flow->peer_time - header->sample_ms > 400))
        return TC_IGNORE;
    return TC_CONTENT;
}
#endif
