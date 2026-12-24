#ifndef TANDEM_STEAM_H
#define TANDEM_STEAM_H
#include "network/flow.h"
#include "network/meeting.h"
#include "network/session/session.h"
#include "library/state.h"

/* Keep the common case inline. The Steam sanity limit is deliberately
   separate: the first page is not the entire selectable roster. */
enum { TC_FRIENDS = 128, TC_FRIEND_LIMIT = 8192, TC_FRIEND_PAGE = 5 };

typedef struct {
    uint64_t id;
    char name[96];
    bool playing, online;
    unsigned gameplay;
    uint8_t member[32]; /* local key for re-finding an open host across a restart */
    uint64_t opening;   /* current compatible public or explicitly invited session */
} WingFriend;

typedef struct {
    uint64_t plain, bytes, packed;
} WingTraffic;

typedef struct {
    TcFlow flow;
    WingFriend roster[TC_FRIENDS], peer;
    const WingFriend *overflow;
    const uint16_t *by_name; /* All-friends position -> identity-checked roster index. */
    unsigned count, playing, hosting;
    TsService service;
    TlLibrary library;
    uint64_t previous;
    bool (*match_previous)(uint64_t);
    bool available, online, scanning;
    uint32_t rejected, failed, received, sent;
    uint64_t now, choose, last_ping, checked, last_list;
    uint64_t epoch;
    int32_t mission;
    uint32_t scene;
    uint64_t latency, our_echo, peer_echo;
    TcClock clock;
    WingTraffic sent_bytes, received_bytes;
} WingLink;

/* A completed scan has one contiguous AC6 prefix [0,playing). A row is
   borrowed until the next scan; always retain ID, never the pointer. */
static inline const WingFriend *wing_friend(const WingLink *link, unsigned i) {
    if (!link || i >= link->count || i >= TC_FRIEND_LIMIT)
        return NULL;
    if (i < TC_FRIENDS)
        return &link->roster[i];
    return link->overflow ? &link->overflow[i - TC_FRIENDS] : NULL;
}

/* Single owner; the renderer sees an immutable copy of labels, never IDs. */
typedef void (*WingRead)(const TcHead *header, const void *data);
uint64_t wing_owner(void);

/* Both pilots must still pick each other. Give just one of them a local
   shortcut to correct two identical roles, so two simultaneous clicks
   cannot keep inverting both roles. Never change an accepted flight. */
static inline bool wing_same_role(const WingLink *link) {
    const TcFlow *flow = &link->flow;
    return link->online && link->peer.id && flow->conflict && !flow->incompatible && !flow->accepted
           && !flow->remote && !flow->ended && !flow->hello;
}

static inline bool wing_can_switch(const WingLink *link) {
    uint64_t owner = wing_owner();
    return wing_same_role(link) && owner && owner < link->peer.id;
}

bool wing_switch(WingLink *link, uint64_t expected, bool old_host);
bool wing_find(WingLink *link, uint64_t now, bool visible);
void wing_sessions(WingLink *link, bool lobby);
void wing_library(WingLink *link, bool lobby);
bool wing_connect(WingLink *link, unsigned index, uint64_t expected, bool host);
bool wing_overlay(void);
void wing_leave(WingLink *link);
void wing_pump(WingLink *link, WingRead deliver);
bool wing_send_at(WingLink *link, uint16_t kind, const void *data, size_t size, bool reliable,
                  uint64_t sample);
bool wing_send(WingLink *link, uint16_t kind, const void *data, size_t size, bool reliable);
#endif
