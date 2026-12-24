/* Steam's in-game flat interface. The game owns the client and callbacks.
   Never initialize a second Steam client or claim the game's lobby.
   A namespaced presence field and a separate admission channel connect
   consenting Steam friends. Only approved participants enter gameplay. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include "network/transport.h"
#include "network/packed.h"
#include "network/session/protocol.h"
#include "network/session/duo.h"

enum { STEAM_FRIENDS = 4, APP_ID = 1888160 };

typedef struct {
    uint32_t kind, size;
    uint8_t value[128];
} SteamPeer;

typedef struct {
    uint64_t game;
    uint32_t ipv4;
    uint16_t game_port, query;
    uint64_t lobby;
} FriendGame;

typedef struct {
    const void *data;
    int32_t size;
    uint32_t connection;
    SteamPeer identity;
} SteamMessage;

_Static_assert(sizeof(SteamPeer) == 136 && offsetof(SteamMessage, identity) == 16
                   && sizeof(FriendGame) == 24,
               "Steam flat API layout");

typedef struct {
    HMODULE lib;
    void *user, *utils, *friends, *messages, *network;
    void *(*User)(void), *(*Utils)(void), *(*Friends)(void), *(*Messages)(void), *(*Network)(void);
    void (*Register)(void *, int);
    int (*Active)(void);
    void (*Reclaim)(void);
    uint32_t (*App)(void *);
    uint64_t (*Self)(void *);
    bool (*Online)(void *);
    bool (*Friend)(void *, uint64_t, int);
    int (*Count)(void *, int);
    int (*State)(void *, uint64_t);
    uint64_t (*Id)(void *, int, int);
    bool (*Game)(void *, uint64_t, FriendGame *);
    const char *(*Name)(void *, uint64_t);
    const char *(*LocalName)(void *);
    const char *(*Presence)(void *, uint64_t, const char *);
    bool (*Publish)(void *, const char *, const char *);
    uint32_t (*Seconds)(void *);
    bool (*Overlay)(void *);
    void (*Dialog)(void *, const char *);
    bool (*Invite)(void *, uint64_t, const char *);
    void (*Relay)(void *);
    void (*Clear)(SteamPeer *);
    void (*Set)(SteamPeer *, uint64_t);
    uint64_t (*Get)(const SteamPeer *);
    bool (*Accept)(void *, const SteamPeer *);
    bool (*Close)(void *, const SteamPeer *, int);
    int (*Receive)(void *, int, SteamMessage **, int);
    int (*Send)(void *, const SteamPeer *, const void *, uint32_t, int, int);
    void (*Release)(SteamMessage *);
    SteamPeer selected;
    uint64_t self;
} Steam;

static Steam api;

/* AC6 owns the callback pump. Only enqueue bounded events. Neither a
   transport notification nor an overlay invitation can approve a pilot. */
enum { GAME_OVERLAY = 331, JOIN_FRIEND = 337, REQUEST_CHANNEL = 1251, TS_INBOX = 12 };

typedef struct {
    uint64_t from;
    char connect[256];
} FriendJoin;

_Static_assert(sizeof(FriendJoin) == 264, "join callback");
static SRWLOCK session_lock = SRWLOCK_INIT;

static struct {
    SteamPeer peers[TS_INBOX];
    unsigned count;
    FriendJoin invited;
} mailbox;

static volatile LONG admitting;
typedef struct Listener Listener;
typedef void (*PostCallback)(Listener *, const void *);

typedef struct {
    PostCallback run, complete;
    int (*size)(Listener *);
} ListenerTable;

struct Listener {
    const ListenerTable *table;
    uint8_t flags, pad[3];
    int kind;
};

_Static_assert(sizeof(Listener) == 16 && offsetof(Listener, kind) == 12, "Steam callback layout");
static volatile LONG overlay;

bool wing_overlay(void) {
    return InterlockedCompareExchange(&overlay, 0, 0) != 0;
}

static void callback(Listener *l, const void *p) {
    if (!l || !p)
        return;
    if (l->kind == GAME_OVERLAY) {
        InterlockedExchange(&overlay, !!*(const uint8_t *)p);
        return;
    }
    if (!TryAcquireSRWLockExclusive(&session_lock))
        return;
    if (l->kind == JOIN_FRIEND) {
        const FriendJoin *invite = p;
        if (!memcmp(invite->connect, TS_INVITE_PREFIX, sizeof(TS_INVITE_PREFIX) - 1))
            memcpy(&mailbox.invited, p, sizeof(FriendJoin));
    } else if (l->kind == REQUEST_CHANNEL && InterlockedCompareExchange(&admitting, 0, 0)
               && mailbox.count < TS_INBOX)
        memcpy(mailbox.peers + mailbox.count++, p, sizeof(SteamPeer));
    ReleaseSRWLockExclusive(&session_lock);
}

/* The pinned SteamFriends017 listener reports a one-byte payload. */
static int callback_size(Listener *l) {
    return l->kind == GAME_OVERLAY  ? 1
           : l->kind == JOIN_FRIEND ? (int)sizeof(FriendJoin)
                                    : (int)sizeof(SteamPeer);
}

static void track_overlay(void) {
    static const ListenerTable events = {callback, callback, callback_size};
    static Listener observer = {.table = &events, .kind = GAME_OVERLAY};
    static Listener invite = {.table = &events, .kind = JOIN_FRIEND};
    static Listener admission = {.table = &events, .kind = REQUEST_CHANNEL};
    static bool loaded;
    if (!loaded && api.Register) {
        api.Register(&observer, GAME_OVERLAY);
        api.Register(&invite, JOIN_FRIEND);
        api.Register(&admission, REQUEST_CHANNEL);
        loaded = true;
    }
}

uint64_t wing_owner(void) {
    return api.self;
}

static bool interfaces(void) {
    HMODULE lib = GetModuleHandleW(L"steam_api64.dll");
    if (!lib)
        return false;
    if (api.lib != lib) {
        Steam s = {0};
#define SYM(member, name)                                       \
    do {                                                        \
        FARPROC method = GetProcAddress(lib, "SteamAPI_" name); \
        if (!method)                                            \
            return false;                                       \
        memcpy(&s.member, &method, sizeof(method));             \
    } while (0)
        SYM(Register, "RegisterCallback");
        SYM(Active, "GetHSteamUser");
        SYM(Reclaim, "ReleaseCurrentThreadMemory");
        SYM(User, "SteamUser_v021");
        SYM(Utils, "SteamUtils_v010");
        SYM(Friends, "SteamFriends_v017");
        SYM(Messages, "SteamNetworkingMessages_SteamAPI_v002");
        SYM(Network, "SteamNetworkingUtils_SteamAPI_v004");
        SYM(App, "ISteamUtils_GetAppID");
        SYM(Self, "ISteamUser_GetSteamID");
        SYM(Online, "ISteamUser_BLoggedOn");
        SYM(Count, "ISteamFriends_GetFriendCount");
        SYM(Friend, "ISteamFriends_HasFriend");
        SYM(Id, "ISteamFriends_GetFriendByIndex");
        SYM(Name, "ISteamFriends_GetFriendPersonaName");
        SYM(Game, "ISteamFriends_GetFriendGamePlayed");
        SYM(State, "ISteamFriends_GetFriendPersonaState");
        SYM(LocalName, "ISteamFriends_GetPersonaName");
        SYM(Presence, "ISteamFriends_GetFriendRichPresence");
        SYM(Publish, "ISteamFriends_SetRichPresence");
        SYM(Seconds, "ISteamUtils_GetServerRealTime");
        SYM(Overlay, "ISteamUtils_IsOverlayEnabled");
        SYM(Dialog, "ISteamFriends_ActivateGameOverlayInviteDialogConnectString");
        SYM(Invite, "ISteamFriends_InviteUserToGame");
        SYM(Relay, "ISteamNetworkingUtils_InitRelayNetworkAccess");
        SYM(Clear, "SteamNetworkingIdentity_Clear");
        SYM(Set, "SteamNetworkingIdentity_SetSteamID64");
        SYM(Get, "SteamNetworkingIdentity_GetSteamID64");
        SYM(Accept, "ISteamNetworkingMessages_AcceptSessionWithUser");
        SYM(Close, "ISteamNetworkingMessages_CloseChannelWithUser");
        SYM(Send, "ISteamNetworkingMessages_SendMessageToUser");
        SYM(Receive, "ISteamNetworkingMessages_ReceiveMessagesOnChannel");
        SYM(Release, "SteamNetworkingMessage_t_Release");
#undef SYM
        s.lib = lib;
        api = s;
    }
    if (!api.Active())
        return false;
    api.utils = api.Utils();
    if (!api.utils || api.App(api.utils) != APP_ID)
        return false;
    api.friends = api.Friends();
    api.user = api.User();
    api.network = api.Network();
    api.messages = api.Messages();
    if (!api.friends || !api.user || !api.messages || !api.network)
        return false;
    uint64_t local = api.Self(api.user);
    if (!local || (api.self && api.self != local))
        return false;
    api.self = local;
    track_overlay();
    return true;
}

static void friendly_label(char *dest, size_t length, const char *source) {
    size_t n = 0;
    if (source)
        while (n + 1 < length && source[n]) {
            uint8_t c = (uint8_t)source[n];
            dest[n] = (c < 32 || c == 127) ? ' ' : (char)c;
            n++;
        }
    if (source && n && source[n]) {
        while (n && ((uint8_t)source[n] & 0xc0) == 0x80)
            --n;
    }
    if (!n) {
        memcpy(dest, "Steam friend", 13);
        return;
    }
    dest[n] = 0;
}

static bool is_friend(uint64_t id) {
    return id != 0 && id != api.self && api.Friend(api.friends, id, STEAM_FRIENDS);
}

#if defined(_WIN32) || defined(TANDEM_LIBRARY_FIXTURE)
static bool member_key(uint64_t who, uint8_t out[32]);
#endif

static uint64_t session_listing(const WingLink *link, uint64_t friend_id, bool playing,
                                uint32_t stamp, unsigned *gameplay) {
    const TsInvitation *inv = &link->service.session.invitation;
    TsListing info;
    if (playing && api.Presence
        && ts_parse(api.Presence(api.friends, friend_id, TS_PRESENCE), stamp, TS_AD_SECONDS, &info)
        && info.version == TC_VERSION && info.capacity == TS_DUO) {
        *gameplay = info.gameplay;
        return info.room;
    }
    if (inv->host == friend_id && ts_invitation_current(inv, link->now)) {
        *gameplay = inv->gameplay;
        return inv->room;
    }
    return 0;
}

#include "network/roster.inc"

bool wing_find(WingLink *link, uint64_t now, bool visible) {
    link->now = now;
    if (api.lib && (GetModuleHandleW(L"steam_api64.dll") != api.lib || !api.Active())) {
        roster_clear(link);
        link->available = link->online = false;
        return false;
    }
    if (!link->checked || now - link->checked >= 1000) {
        if (link->available && api.Reclaim)
            api.Reclaim();
        link->checked = now;
        link->available = interfaces();
        link->online = link->available && api.Online(api.user);
        if (link->online && link->peer.id && !is_friend(link->peer.id))
            wing_leave(link);
    }
    if (!link->online) {
        roster_clear(link);
        return false;
    }
    if (!visible || link->peer.id)
        link->scanning = false;
    else if (link->scanning || !link->last_list || now - link->last_list > 2400)
        friends(link);
    return true;
}

static bool open_pair(WingLink *link, bool host) {
    uint64_t token = 0;
    if (BCryptGenRandom(NULL, (PUCHAR)&token, sizeof(token), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0
        || token == link->flow.local || !tc_open(&link->flow, token, host, link->now))
        return false;
    link->choose = link->now;
    link->last_ping = 0;
    link->latency = link->peer_echo = link->our_echo = 0;
    link->clock = (TcClock){0};
    return true;
}

bool wing_switch(WingLink *link, uint64_t expected, bool old_host) {
    if (!wing_can_switch(link) || link->flow.host != old_host || expected != link->peer.id
        || api.Get(&api.selected) != expected || !is_friend(expected))
        return false;
    return open_pair(link, !old_host);
}

bool wing_connect(WingLink *link, unsigned index, uint64_t expected, bool host) {
    const WingFriend *row = wing_friend(link, index);
    if (link->library.enabled || link->service.session.room.id
        || link->service.session.joining.request || !link->online || link->peer.id || !row
        || !expected || row->id != expected || !is_friend(expected))
        return false;
    if (!open_pair(link, host))
        return false;
    api.Clear(&api.selected);
    api.Set(&api.selected, expected);
    if (api.Get(&api.selected) != expected) {
        link->flow = (TcFlow){0};
        return false;
    }
    link->peer = *row;
    link->scanning = false;
    api.Relay(api.network);
    return true;
}

bool wing_send(WingLink *link, uint16_t type, const void *p, size_t n, bool reliable) {
    return wing_send_at(link, type, p, n, reliable, link->now);
}

static void account_message(WingTraffic *traffic, size_t plain, size_t sent) {
    traffic->plain += plain;
    traffic->bytes += sent;
    traffic->packed += sent < plain;
}

bool wing_send_at(WingLink *link, uint16_t type, const void *p, size_t n, bool reliable,
                  uint64_t sample) {
    if (link->library.enabled && type > TC_HOLD && type != TL_PACKET
        && (!tl_agreed(&link->library.flight, link->flow.room) || link->library.cancel))
        return false;
    if (!link->online || !link->peer.id || !api.messages || (n && !p) || !tc_len(type, n, reliable))
        return false;
    TcPacket msg;
    if (!tc_prepare(&link->flow, &msg.h, type, n, reliable, link->epoch, link->mission, link->scene,
                    link->now))
        return false;
    if (!sample || sample > link->now)
        return false;
    msg.h.sample_ms = sample;
    tc_encode(&msg, p);
    /* NoNagle; don't queue a backlog of obsolete movement. Only reliable
       state changes need delivery ordering. HELLO reopens lost routes. */
    int flags = reliable ? 9 : 1;
    if (type == TC_HELLO)
        flags |= 32;
    int result = api.Send(api.messages, &api.selected, &msg,
                          (uint32_t)(sizeof(msg.h) + msg.h.bytes), flags, TC_CHANNEL);
    if (result != 1) {
        ++link->failed;
        return false;
    }
    account_message(&link->sent_bytes, sizeof(msg.h) + n, sizeof(msg.h) + msg.h.bytes);
    ++link->sent;
    return true;
}

#include "network/sessions.inc"

void wing_leave(WingLink *link) {
    if (link->peer.id && link->available && api.messages) {
        if (!session_depart(link)) {
            if (!link->flow.ended)
                wing_send(link, TC_LEAVE, NULL, 0, true);
            api.Close(api.messages, &api.selected, TC_CHANNEL);
        }
    }
    session_reset(link);
    link->flow = (TcFlow){.mission = -1};
    link->peer = (WingFriend){0};
    link->last_ping = 0;
    roster_clear(link);
    link->latency = link->our_echo = link->peer_echo = 0;
    link->clock = (TcClock){0};
}

static void incoming(WingLink *link, const SteamMessage *m, WingRead deliver) {
    if (!m->data || m->size < (int)sizeof(TcHead) || m->size > (int)sizeof(TcPacket)
        || api.Get(&m->identity) != link->peer.id) {
        ++link->rejected;
        return;
    }
    TcHead header;
    memcpy(&header, m->data, sizeof(header));
    /* A different two-seat transport handshake is a new admission,
       even after a prolonged loss. An old HELLO cannot replace a grant. */
    if (link->service.session.room.id
        && (header.sender != link->flow.remote || header.echo != link->flow.local)) {
        ++link->rejected;
        return;
    }
    const uint8_t *body = (const uint8_t *)m->data + sizeof(header);
    size_t size = (size_t)m->size;
    /* Decode only for this selected friend, before tc_take can advance
       the serial, attempt or echo. A malformed sparse packet has no
       effect on synchronization. Never retain the platform allocation. */
    _Alignas(16) uint8_t payload[TC_LIMIT];
    if (header.version == TC_VERSION && header.flags) {
        if (!tc_decode(&header, body, size - sizeof(header), payload)) {
            ++link->rejected;
            return;
        }
        size = sizeof(header) + header.bytes;
        body = payload;
    }
    enum TcResult result = tc_take(&link->flow, &header, size, link->now);
    if (result == TC_IGNORE) {
        ++link->rejected;
        return;
    }
    account_message(&link->received_bytes, size, (size_t)m->size);
    ++link->received;
    if (result == TC_GOODBYE || result == TC_CONNECTED || result == TC_RESET)
        link->last_ping = 0;
    if (result == TC_CONTENT) {
        if (header.kind == TL_PACKET && link->library.enabled) {
            if (!tl_receive(&link->library.flight, link->flow.room, link->peer.id, body,
                            header.bytes, link->now))
                ++link->rejected;
        } else if (header.kind == TC_HOLD || header.kind == TC_FRAME) {
            if (header.bytes != sizeof(uint64_t))
                return;
            uint64_t stamp;
            memcpy(&stamp, body, 8);
            if (header.kind == TC_HOLD) {
                if (stamp != header.sample_ms)
                    return;
                if (!link->peer_echo || link->now - link->peer_echo > 125) {
                    link->peer_echo = link->now;
                    wing_send(link, TC_FRAME, &stamp, 8, false);
                }
            } else if (stamp && stamp <= link->now && link->now - stamp < 5000) {
                tc_answer(&link->clock, link->flow.room, stamp, header.sample_ms, link->now);
                if (link->clock.measured)
                    link->latency = (link->clock.rtt_q8 + 128) / 256;
            }
        } else if (deliver) {
            /* The Steam allocation need not satisfy the alignment of a C
               payload. Copy into aligned storage, never retain Steam buffers. */
            if (body != payload)
                memcpy(payload, body, header.bytes);
            deliver(&header, payload);
        }
    }
}

void wing_pump(WingLink *link, WingRead deliver) {
    if (!link->online || !link->peer.id || !link->epoch || link->flow.ended)
        return;
    bool alive = tc_alive(&link->flow, link->now);
    if (link->peer.id
        && (!link->last_ping || link->now - link->last_ping >= (alive ? 950u : 420u))) {
        if (!alive)
            api.Accept(api.messages, &api.selected);
        wing_send(link, TC_HELLO, NULL, 0, false);
        link->last_ping = link->now;
    }
    /* Bounded work per turn; status and sync use only Tandem's channel. */
    SteamMessage *list[32];
    for (unsigned batch = 0; batch < 3; batch++) {
        int n = api.Receive(api.messages, TC_CHANNEL, list, 32);
        if (n < 1 || n > 32)
            break;
        for (int j = 0; j < n; j++)
            if (list[j]) {
                if (!link->flow.ended)
                    incoming(link, list[j], deliver);
                api.Release(list[j]);
            }
        if (n < 32 || link->flow.ended)
            break;
    }
    if (tc_alive(&link->flow, link->now) && link->now - link->our_echo >= 300) {
        if (wing_send(link, TC_HOLD, &link->now, sizeof(link->now), false))
            tc_ask(&link->clock, link->flow.room, link->now);
        link->our_echo = link->now;
    }
}
#if defined(_WIN32) || defined(TANDEM_LIBRARY_FIXTURE)
#include "network/library.inc"
#endif
