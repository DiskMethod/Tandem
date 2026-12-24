#ifndef TANDEM_TEST_SESSION_FIXTURE_H
#define TANDEM_TEST_SESSION_FIXTURE_H
/* Two instances of the actual platform adapter over a deterministic,
   in-memory mock of the documented Steam flat functions. No platform
   initialization, friend lookup, traffic, session or game is involved. */
#include "network/transport.c"
#include "pilot/movement/pose_wire.h"
#include <stdlib.h>
#include <stdio.h>

#define OK(test)                                               \
    do {                                                       \
        if (!(test)) {                                         \
            fprintf(stderr, "link:%d: %s\n", __LINE__, #test); \
            exit(1);                                           \
        }                                                      \
    } while (0)

enum { PILOTS = 2, CAP = 96 };

typedef struct {
    uint64_t when;
    bool busy;
    SteamMessage outer;
    uint8_t payload[sizeof(TcPacket) + 1];
} Box;

static Box slots[PILOTS][CAP];
static WingLink pilot[PILOTS];
static Steam steam[PILOTS];
static uint64_t clock_ms;
static unsigned owner, counts[PILOTS], moves[PILOTS], max_move[PILOTS], relay, closed, lost,
    drop_at;
static unsigned packed[PILOTS];
static bool tunnel = true;

static void route(unsigned side) {
    owner = side;
    api = steam[side];
    pilot[side].now = clock_ms + (side == 0 ? 5000 : 76000);
}

static void save(void) {
    steam[owner] = api;
}

static uint64_t ident(unsigned side) {
    return UINT64_C(0x0110000100000000) + 0x12345678u + side;
}

static void set_user(SteamPeer *id, uint64_t value) {
    id->kind = 16;
    id->size = 8;
    memcpy(id->value, &value, 8);
}

static uint64_t get_user(const SteamPeer *p) {
    uint64_t n = 0;
    if (p->kind == 16 && p->size == 8)
        memcpy(&n, p->value, 8);
    return n;
}

static void clear_user(SteamPeer *p) {
    memset(p, 0, sizeof(*p));
}

static int friend_count(void *p, int mask) {
    (void)p;
    OK(mask == 4);
    return 4;
}

static bool is_known(void *p, uint64_t who, int mask) {
    (void)p;
    OK(mask == 4);
    return who == ident(!owner);
}

static uint64_t user(void *p, int j, int mask) {
    (void)p;
    OK(mask == 4);
    return j == 2 ? ident(!owner) : 9 + j;
}

static int online(void *p, uint64_t who) {
    (void)p;
    return who != 9;
}

static const char *alias(void *p, uint64_t who) {
    (void)p;
    return who == ident(!owner) ? "Test\nPilot" : "Other";
}

static bool playing(void *p, uint64_t who, FriendGame *g) {
    (void)p;
    g->game = 1888160;
    return who == ident(!owner);
}

static inline bool accept_peer(void *p, const SteamPeer *who) {
    (void)p;
    OK(get_user(who) == ident(!owner));
    return true;
}

static void route_init(void *p) {
    (void)p;
    relay++;
}

static inline bool close_peer(void *p, const SteamPeer *who, int chan) {
    (void)p;
    OK(get_user(who) == ident(!owner) && chan == TC_CHANNEL);
    closed++;
    return true;
}

static void push(unsigned dest, uint64_t sender, uint64_t when, const void *p, uint32_t n) {
    for (unsigned i = 0; i < CAP; i++) {
        Box *b = &slots[dest][i];
        if (b->busy)
            continue;
        b->busy = true;
        b->when = when;
        b->outer.size = (int32_t)n;
        set_user(&b->outer.identity, sender);
        b->outer.data = b->payload + 1; /* exercise alignment adaptation */
        memcpy(b->payload + 1, p, n);
        return;
    }
    OK(0);
}

static int transmit(void *p, const SteamPeer *who, const void *data, uint32_t n, int mode,
                    int chan) {
    (void)p;
    TcHead h;
    memcpy(&h, data, sizeof(h));
    OK(chan == TC_CHANNEL && get_user(who) == ident(!owner) && n == sizeof(h) + h.bytes);
    if (h.kind == 64)
        OK(h.flags == (TC_PACKED | 1000) && h.bytes < 30);
    else if (h.kind != TL_PACKET)
        OK(!h.flags);
    OK((mode & 1) && !!(mode & 8) == !!h.reliable && !!(mode & 32) == (h.kind == TC_HELLO));
    if (!tunnel || (!h.reliable && !(++drop_at % 6))) {
        lost++;
        return 1;
    }
    uint64_t due = clock_ms + 16 + (!h.reliable ? (h.serial * 13) % 26 : 0);
    push(!owner, ident(owner), due, data, n);
    if (!(h.serial % 21))
        push(!owner, ident(owner), due + 50, data, n);
    if (!(h.serial % 37))
        push(!owner, ident(owner) + 10, due - 8, data, n);
    return 1;
}

static int receive(void *p, int chan, SteamMessage **dst, int cap) {
    (void)p;
    OK(chan == TC_CHANNEL && cap >= 1);
    int n = 0;
    for (unsigned i = 0; i < CAP && n < cap; i++) {
        Box *b = &slots[owner][i];
        if (b->busy && b->when <= clock_ms)
            dst[n++] = &b->outer;
    }
    return n;
}

static void release(SteamMessage *msg) {
    Box *b = (Box *)((uint8_t *)msg - offsetof(Box, outer));
    OK(b->busy);
    b->busy = false;
}

static inline void deliver(const TcHead *h, const void *data) {
    OK(h->host == (owner == 1));
    OK(h->epoch >= 1 && h->mission == 2010 && h->scene == 0x1010000);
    OK(!((uintptr_t)data & 15));
    if (h->kind == CP_POSE) {
        const CPose *pose = data;
        OK(h->bytes == sizeof(*pose) && cp_valid(pose) && pose->clock > max_move[owner]);
        max_move[owner] = pose->clock;
        moves[owner]++;
    } else if (h->kind == 64) {
        const uint8_t *q = data;
        OK(!h->flags && h->bytes == 1000 && h->reliable && q[0] == !owner && q[999] == 152);
        for (unsigned j = 1; j < 999; j++)
            OK(!q[j]);
        ++packed[owner];
    } else {
        OK(h->kind == 16 && h->bytes == 8193 && h->reliable);
        const uint8_t *q = data;
        OK(q[0] == !owner && q[8192] == 122);
        counts[owner]++;
    }
}

/* Synthetic privacy and order changes. Real Steam is never initialized. */
enum { RETURNING = 8190 };

static struct {
    int n;
    bool reverse, reveal, dirty, hidden;
    unsigned reads, queries, matches;
    uint64_t allowed;
} directory;

static uint64_t person(unsigned i) {
    return ident(40000 + i);
}

static int listed(void *p, int mask) {
    (void)p;
    OK(mask == 4);
    return directory.n;
}

static uint64_t list_id(void *p, int j, int mask) {
    (void)p;
    OK(mask == 4 && j >= 0 && j < directory.n);
    directory.reads++;
    unsigned i = (unsigned)(directory.reverse ? directory.n - j : j + 1);
    if (directory.dirty)
        switch (i) {
            case 1:
                return 0;
            case 2:
                return api.self;
            case 5:
                return UINT64_MAX;
            case 129:
                return person(3); /* duplicate across slice boundary */
        }
    return person(i);
}

static bool list_match(uint64_t id) {
    directory.matches++;
    return id == person(RETURNING);
}

static bool list_known(void *p, uint64_t id, int mask) {
    (void)p;
    OK(mask == 4);
    return id == directory.allowed;
}

static bool list_game(void *p, uint64_t id, FriendGame *g) {
    (void)p;
    directory.queries++;
    g->game = APP_ID;
    if (directory.hidden)
        return false;
    if (id == person(RETURNING))
        return directory.reveal; /* unavailable, even with bytes in g */
    if (id == person(3) || id == person(8191) || id == person(8192))
        return true;
    g->game = APP_ID + 1;
    return true;
}

static int list_online(void *p, uint64_t id) {
    (void)p;
    return (int)(id % 2);
}

static const char *list_name(void *p, uint64_t id) {
    (void)p;
    if (id == person(RETURNING))
        return "Zulu";
    if (id == person(8192))
        return "Alpha";
    if (id == person(8191))
        return "Raven";
    if (id == person(3))
        return "raven";
    if (id == person(501))
        return NULL;
    static char name[32];
    snprintf(name, sizeof name, "Wing %04u", (unsigned)(id - person(0)));
    return name;
}

static void roster_turn(WingLink *l, uint64_t now, bool visible) {
    unsigned start = directory.reads;
    l->checked = now; /* Do not resolve the real Steam interfaces. */
    OK(wing_find(l, now, visible));
    OK(directory.reads - start <= ROSTER_BATCH);
}

static unsigned roster_locate(const WingLink *l, unsigned who) {
    for (unsigned i = 0; i < l->count; i++)
        if (wing_friend(l, i)->id == person(who))
            return i;
    return l->count;
}

static void roster_verify(const WingLink *l) {
    static bool found[TC_FRIEND_LIMIT];
    memset(found, 0, sizeof found);
    for (unsigned i = 0; i < l->count; i++) {
        const WingFriend *f = wing_friend(l, i);
        OK(f && f->id && f->playing == (i < l->playing));
        OK(l->by_name && l->by_name[i] < l->count && !found[l->by_name[i]]);
        found[l->by_name[i]] = true;
        if (i > 1) {
            /* Name groups in this fixture start Alpha, Raven, Wing. */
            const WingFriend *a = wing_friend(l, l->by_name[i - 1]),
                             *b = wing_friend(l, l->by_name[i]);
            if (a->id != person(3))
                OK(strcmp(a->name, b->name) < 0);
        }
    }
    OK(!wing_friend(l, l->count) && !wing_friend(l, UINT32_MAX));
}

static inline void roster_test(void) {
    WingLink l = {.available = true, .online = true, .match_previous = list_match};
    api = (Steam){.self = ident(0),
                  .Friend = list_known,
                  .Count = listed,
                  .Id = list_id,
                  .Name = list_name,
                  .State = list_online,
                  .Game = list_game,
                  .Clear = clear_user,
                  .Set = set_user,
                  .Get = get_user,
                  .Relay = route_init};
    uint64_t now = 1000;
    directory.n = 8192;
    roster_turn(&l, now++, false);
    OK(!directory.reads && !l.scanning && !wing_friend(&l, 0));
    do {
        OK(!l.count && !l.by_name && !l.last_list);
        roster_turn(&l, now++, true);
    } while (l.scanning);
    OK(l.count == 8192 && l.playing == 3 && l.overflow && directory.reads == 8192
       && directory.queries == 8192 && directory.matches == RETURNING);
    OK(l.previous == person(RETURNING) && l.by_name[0] == 3 && l.by_name[1] == 0
       && l.by_name[2] == 1 && l.by_name[3] == 2);
    OK(l.roster[0].id == person(8192) && l.roster[1].id == person(3)
       && l.roster[2].id == person(8191) && l.roster[3].id == l.previous && !l.roster[3].online
       && l.roster[4].online && !wing_friend(&l, l.count - 1)->online);
    roster_verify(&l);
    unsigned old = roster_locate(&l, 8000);
    OK(old > 128 && old < l.count && !wing_friend(&l, old)->online);
    OK(!wing_connect(&l, old, person(8000), true)); /* no longer a friend */
    directory.allowed = person(8000);
    OK(!wing_connect(&l, old, person(7999), true)
       && !wing_connect(&l, l.count, person(8000), true));
    roster_turn(&l, l.last_list + 2400, true);
    OK(!l.scanning && directory.reads == 8192);
    /* Don't change a row under the cursor during a multi-turn refresh. */
    now = l.last_list + 2401;
    directory.reverse = directory.reveal = true;
    do {
        OK(l.count == 8192 && l.playing == 3 && l.by_name[0] == 3
           && l.roster[0].id == person(8192));
        roster_turn(&l, now++, true);
    } while (l.scanning);
    OK(l.count == 8192 && l.playing == 4 && l.by_name[0] == 0 && l.roster[0].id == l.previous
       && l.roster[1].id == person(8192) && l.roster[2].id == person(3)
       && l.roster[3].id == person(8191));
    roster_verify(&l);
    directory.allowed = person(8192);
    OK(!wing_connect(&l, 0, person(8192), false)); /* the previous first row moved */
    directory.allowed = person(8000);
    unsigned at = roster_locate(&l, 8000);
    OK(at >= 128 && wing_connect(&l, at, person(8000), true) && l.peer.id == person(8000));
    l.available = false;
    wing_leave(&l);
    l.available = true;
    OK(!l.count && !l.overflow && !l.by_name && !l.playing && !l.scanning && l.previous);
    directory.reverse = false;
    directory.dirty = true;
    directory.queries = 0;
    directory.n = 512;
    roster_turn(&l, now++, true);
    OK(l.scanning && !l.count);
    roster_turn(&l, now++, false);
    OK(!l.scanning);
    roster_turn(&l, now++, true);
    OK(l.scanning);
    directory.n = 501;
    directory.queries = 0;
    do {
        roster_turn(&l, now++, true);
    } while (l.scanning);
    OK(l.count == 497 && l.playing == 1 && directory.queries == 497 && l.roster[0].id == person(3));
    OK(!strcmp(wing_friend(&l, roster_locate(&l, 501))->name, "Steam friend"));
    roster_verify(&l);
    for (unsigned j = 0; j < 3; j++) {
        now = l.last_list + 2401;
        roster_turn(&l, now++, true);
        OK(l.scanning && l.count == 497);
        directory.n = (int[]){-1, 8193, 0}[j];
        roster_turn(&l, now++, true);
        OK(!l.count && !l.scanning && !l.playing && !l.by_name && !wing_friend(&l, 0));
        directory.n = 501;
        now = l.last_list + 2401;
        do {
            roster_turn(&l, now++, true);
        } while (l.scanning);
        OK(l.count == 497);
    }
    /* A private roster is not an empty directory. Verify both sides of
       the inline boundary, including a previous partner who is invisible. */
    directory.hidden = true;
    directory.dirty = false;
    l.previous = person(128);
    for (unsigned n = 128; n <= 129; n++) {
        directory.n = (int)n;
        now = l.last_list + 2401;
        do {
            roster_turn(&l, now++, true);
        } while (l.scanning);
        OK(l.count == n && !l.playing && !!l.overflow == (n > 128)
           && wing_friend(&l, l.by_name[0])->id == l.previous && !l.roster[0].online);
        roster_verify(&l);
    }
    l.online = false;
    l.checked = now;
    OK(!wing_find(&l, now, true) && !l.count && !l.playing && !l.last_list && !l.by_name);
    puts("PASS roster: 8192 friends, bounded refresh, previous partner, private activity, full "
         "name index, stale ID and count changes.");
}

#include "tests/network/session_link.inc"
#endif
