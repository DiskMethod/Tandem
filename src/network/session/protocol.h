#ifndef TANDEM_SESSION_PROTOCOL_H
#define TANDEM_SESSION_PROTOCOL_H
#include "network/session/session.h"
#include "network/flow.h"
#include "content/gameplay.h"
#include <stdio.h>

/* Separate Steam key, not status/connect and not an AC6 lobby. Session
   references are opaque public locators, not proof of membership. Only
   Steam's authenticated account and a local decision authorize a pilot. */
#define TS_PRESENCE "tandem_ac6_session_v1"
#define TS_INVITE_PREFIX "tandem-invite-v1:"

enum { TS_REFRESH_MS = 25000, TS_CHANNEL = 0x54415331, TS_MAGIC = 0x31534154 };

typedef struct {
    uint64_t room;
    uint32_t version, at;
    unsigned pilots, capacity, gameplay;
} TsListing;

static inline bool ts_text(char out[64], const TsListing *d) {
    if (!d->room || !d->version || !d->at || !d->pilots || d->pilots >= d->capacity
        || d->capacity > TS_SEATS || d->gameplay >= TD_GAMEPLAYS)
        return false;
    return snprintf(out, 64, "%08x:%016llx:%08x:%u:%u:%u", d->version, (unsigned long long)d->room,
                    d->at, d->pilots, d->capacity, d->gameplay)
           == 40;
}

static inline bool ts_hex(const char *s, unsigned len, uint64_t *v) {
    uint64_t x = 0;
    for (unsigned j = 0; j < len; j++) {
        unsigned c = (unsigned char)s[j];
        if (c >= '0' && c <= '9')
            c -= '0';
        else if (c >= 'a' && c <= 'f')
            c = c - 'a' + 10;
        else
            return false;
        x = (x << 4) | c;
    }
    *v = x;
    return true;
}

/* Strict bounded grammar. Use Steam server time only to suppress a stale
   listing. It never times gameplay, determines friendship or grants entry. */
static inline bool ts_parse(const char *s, uint32_t now, unsigned ttl, TsListing *out) {
    if (!s || !out || !now || !ttl)
        return false;
    for (unsigned j = 0; j < 40; j++)
        if (!s[j])
            return false;
    uint64_t version, room, at;
    if (s[40] || s[38] != ':' || s[39] < '0' || s[39] >= '0' + TD_GAMEPLAYS || s[8] != ':'
        || s[25] != ':' || s[34] != ':' || s[36] != ':' || !ts_hex(s, 8, &version)
        || !ts_hex(s + 9, 16, &room) || !ts_hex(s + 26, 8, &at) || !version || !room || !at
        || at > now + UINT64_C(10) || now >= at + ttl || s[35] < '1' || s[35] >= s[37]
        || s[37] > '0' + TS_SEATS)
        return false;
    *out = (TsListing){room,
                       (uint32_t)version,
                       (uint32_t)at,
                       (unsigned)(s[35] - '0'),
                       (unsigned)(s[37] - '0'),
                       (unsigned)(s[39] - '0')};
    return true;
}

enum TsVerb {
    TS_ASK = 1,
    TS_ACK,
    TS_YES,
    TS_NO,
    TS_FULL,
    TS_GONE,
    TS_WITHDRAW,
    TS_BYE,
    TS_RECEIPT
};

/* No platform IDs, names, save details, mission or game content on
   the admission channel. Never process its data as a gameplay packet. */
typedef struct {
    uint32_t magic, protocol;
    uint64_t room, request, grant;
    uint8_t verb, capacity, reserved[6];
} TsWire;

_Static_assert(sizeof(TsWire) == 40 && offsetof(TsWire, verb) == 32, "admission layout");

static inline bool ts_wire_valid(const TsWire *p) {
    if (!p || p->magic != TS_MAGIC || p->protocol != TC_VERSION || !p->room || !p->request
        || p->room == p->request || p->verb < TS_ASK || p->verb > TS_RECEIPT
        || memcmp(p->reserved, (uint8_t[6]){0}, sizeof p->reserved))
        return false;
    return p->verb == TS_YES ? p->grant && p->grant != p->room && p->grant != p->request
                                   && p->capacity >= 2 && p->capacity <= TS_SEATS
                             : !p->grant && !p->capacity;
}
#endif
