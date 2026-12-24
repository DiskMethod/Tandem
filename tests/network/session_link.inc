/* Two instances of the Steam adapter. A real admission frame cannot
   enter the gameplay queue. No Steam client, file, real name or invite. */
static struct {
    struct {
        SteamMessage msg;
        uint8_t bytes[1 + sizeof(TlHello)];
        bool occupied;
    } rows[2][32];

    char ads[2][64], invitation[96];
    unsigned sent, asks, grants, accepted, withdrawals, invites, dialogs;
    unsigned lost_asks, lost_grants, approved;
    unsigned hello, lost_hello;
    unsigned closes[2], bye, receipt, lost_byes, lost_receipts;
    bool hidden, unavailable, revoked, drop;
} booth;

static uint32_t seconds_fixture(void *unused) {
    (void)unused;
    return 1600000000u + (uint32_t)clock_ms / 1000;
}

static bool fixture_publish(void *p, const char *key, const char *value) {
    (void)p;
    OK(!strcmp(key, TS_PRESENCE) && value && strlen(value) < 64);
    if (booth.unavailable)
        return false;
    if (*value) {
        TsListing d;
        OK(ts_parse(value, seconds_fixture(NULL), TS_AD_SECONDS, &d) && d.version == TC_VERSION
           && d.pilots == 1 && d.capacity == 2);
        OK(!pilot[owner].peer.id);
    } else
        booth.withdrawals++;
    strcpy(booth.ads[owner], value);
    return true;
}

static const char *fixture_presence(void *p, uint64_t id, const char *key) {
    (void)p;
    OK(!strcmp(key, TS_PRESENCE));
    return id == ident(!owner) && !booth.hidden ? booth.ads[!owner] : "";
}

static bool fixture_game(void *p, uint64_t id, FriendGame *game) {
    return !booth.hidden && playing(p, id, game);
}

static bool fixture_friend(void *p, uint64_t id, int mask) {
    return !booth.revoked && is_known(p, id, mask);
}

static bool fixture_accept(void *p, const SteamPeer *remote) {
    (void)p;
    OK(get_user(remote) == ident(!owner));
    booth.accepted++;
    return true;
}

static const char *fixture_self(void *p) {
    (void)p;
    return "You";
}

static bool fixture_overlay(void *p) {
    (void)p;
    return true;
}

static void fixture_dialog(void *p, const char *value) {
    (void)p;
    OK(!strncmp(value, TS_INVITE_PREFIX, sizeof(TS_INVITE_PREFIX) - 1));
    OK(strlen(value) < sizeof booth.invitation);
    strcpy(booth.invitation, value);
    booth.dialogs++;
}

static bool fixture_invite(void *p, uint64_t who, const char *value) {
    (void)p;
    OK(who == ident(!owner) && !strncmp(value, TS_INVITE_PREFIX, sizeof(TS_INVITE_PREFIX) - 1));
    OK(strlen(value) < sizeof booth.invitation);
    strcpy(booth.invitation, value);
    booth.invites++;
    return true;
}

static bool fixture_close(void *p, const SteamPeer *who, int channel) {
    (void)p;
    OK(get_user(who) == ident(!owner) && (channel == TS_CHANNEL || channel == TC_CHANNEL));
    ++booth.closes[owner];
    return true;
}

static int fixture_send(void *p, const SteamPeer *who, const void *data, uint32_t n, int flags,
                        int channel) {
    if (channel == TC_CHANNEL) {
        OK(booth.approved && pilot[owner].service.session.room.count == TS_DUO);
        return transmit(p, who, data, n, flags, channel);
    }
    OK(channel == TS_CHANNEL && get_user(who) == ident(!owner));
    if (n == sizeof(TlHello)) {
        TlHello h;
        memcpy(&h, data, n);
        OK(flags == 33 && tl_hello(&h) && pilot[owner].library.flight.mode == TL_RESUME);
        if (++booth.hello <= booth.lost_hello)
            return 1;
    } else {
        OK(n == sizeof(TsWire));
        TsWire f;
        memcpy(&f, data, sizeof f);
        OK(ts_wire_valid(&f));
        if (f.verb == TS_ASK) {
            OK(!pilot[owner].peer.id && flags == 33);
            if (++booth.asks <= booth.lost_asks)
                return 1;
        }
        if (f.verb == TS_YES) {
            OK(booth.approved);
            if (++booth.grants <= booth.lost_grants)
                return 1;
        }
        if (f.verb == TS_BYE) {
            OK(flags == 9);
            if (++booth.bye <= booth.lost_byes)
                return 1;
        }
        if (f.verb == TS_RECEIPT) {
            OK(flags == 9);
            if (++booth.receipt <= booth.lost_receipts)
                return 1;
        }
    }
    if (booth.drop)
        return 1;
    for (unsigned i = 0; i < 32; i++) {
        SteamMessage *m = &booth.rows[!owner][i].msg;
        if (booth.rows[!owner][i].occupied)
            continue;
        booth.rows[!owner][i].occupied = true;
        m->data = booth.rows[!owner][i].bytes + 1;
        m->size = (int)n;
        set_user(&m->identity, ident(owner));
        memcpy((void *)m->data, data, n);
        ++booth.sent;
        return 1;
    }
    OK(0);
    return 0;
}

static int fixture_receive(void *p, int channel, SteamMessage **dest, int cap) {
    if (channel == TC_CHANNEL)
        return receive(p, channel, dest, cap);
    OK(channel == TS_CHANNEL);
    int n = 0;
    for (unsigned i = 0; i < 32 && n < cap; i++)
        if (booth.rows[owner][i].occupied)
            dest[n++] = &booth.rows[owner][i].msg;
    return n;
}

static void fixture_release(SteamMessage *msg) {
    for (unsigned i = 0; i < 32; i++)
        if (&booth.rows[owner][i].msg == msg) {
            OK(booth.rows[owner][i].occupied);
            booth.rows[owner][i].occupied = false;
            return;
        }
    release(msg);
}

static WingLink *seat_turn(unsigned i) {
    route(i);
    return &pilot[i];
}

static void service_turn(unsigned i) {
    WingLink *l = seat_turn(i);
    wing_sessions(l, true);
    wing_pump(l, NULL);
    save();
}

static void exercise_count(unsigned elapsed) {
    for (unsigned n = 0; n < elapsed; n += 20) {
        clock_ms += 20;
        service_turn(0);
        service_turn(1);
    }
}

static void booth_reset(void) {
    memset(&booth, 0, sizeof booth);
    memset(pilot, 0, sizeof pilot);
    memset(slots, 0, sizeof slots);
    tunnel = true;
    clock_ms = 26000;
    InterlockedExchange(&admitting, 0);
    for (unsigned i = 0; i < 2; i++) {
        steam[i] = (Steam){.self = ident(i),
                           .messages = &slots,
                           .friends = &slots,
                           .network = &slots,
                           .Friend = fixture_friend,
                           .Count = friend_count,
                           .Id = user,
                           .Name = alias,
                           .State = online,
                           .Game = fixture_game,
                           .Presence = fixture_presence,
                           .Publish = fixture_publish,
                           .LocalName = fixture_self,
                           .Seconds = seconds_fixture,
                           .Invite = fixture_invite,
                           .Dialog = fixture_dialog,
                           .Overlay = fixture_overlay,
                           .Clear = clear_user,
                           .Set = set_user,
                           .Get = get_user,
                           .Accept = fixture_accept,
                           .Relay = route_init,
                           .Send = fixture_send,
                           .Receive = fixture_receive,
                           .Release = fixture_release,
                           .Close = fixture_close};
        pilot[i].online = pilot[i].available = true;
        pilot[i].epoch = 1;
        pilot[i].mission = -1;
        service_turn(i);
    }
}

static void order(unsigned i, unsigned op, uint64_t id, uint64_t token) {
    WingLink *l = seat_turn(i);
    OK(ts_post(&l->service, op, id, token));
    OK(!ts_post(&l->service, TS_CLOSE, 0, 123)); /* outstanding intent cannot be overwritten */
    service_turn(i);
}

static void fixture_directory(unsigned i) {
    WingLink *l = seat_turn(i);
    friends(l);
    save();
}

#include "tests/network/session_departure.inc"

static void protocol_checks(void) {
    TsListing listing = {12345, TC_VERSION, 54321, 1, 2, TD_ORIGINAL}, parsed;
    char text[64];
    OK(ts_text(text, &listing) && ts_parse(text, 54321, 90, &parsed) && parsed.room == 12345);
    OK(!ts_parse(text, 54321 + 90, 90, &parsed) && !ts_parse(text, 54310, 90, &parsed));
    for (size_t i = 0; i < 40; i++) {
        char saved = text[i];
        text[i] = 0;
        OK(!ts_parse(text, 54321, 90, &parsed));
        text[i] = '!';
        OK(!ts_parse(text, 54321, 90, &parsed));
        text[i] = saved;
    }
    strcat(text, "0");
    OK(!ts_parse(text, 54321, 90, &parsed));
    for (unsigned p = 0; p < TD_GAMEPLAYS; p++) {
        listing.gameplay = p;
        OK(ts_text(text, &listing) && ts_parse(text, 54321, 90, &parsed) && parsed.gameplay == p);
    }
    listing.gameplay = TD_GAMEPLAYS;
    OK(!ts_text(text, &listing));
    text[39] = '9';
    OK(!ts_parse(text, 54321, 90, &parsed));
    listing.gameplay = TD_ORIGINAL;
    listing.pilots = 2;
    OK(!ts_text(text, &listing));
    TsPilot a = {101, "Host"}, b = {102, "Pilot"}, c = {103, "Pilot"};
    for (unsigned n = 2; n <= TS_SEATS; n++) {
        TsSession room = {0};
        OK(ts_host(&room, a, n, 1, 1000));
        OK(!ts_host(&room, c, n, 2, 1001));
        for (unsigned i = 1; i < n; i++) {
            b.id = a.id + i;
            OK(ts_consider(&room, b, 1, 100 + i, 2000) == TS_PENDING);
            c.id = b.id + 25;
            OK(ts_consider(&room, c, 1, 101 + i, 2000) == TS_BUSY);
            OK(!ts_accept(&room, c.id, 100 + i, 500 + i, 2020)
               && !ts_accept(&room, b.id, 101 + i, 500 + i, 2020));
            OK(ts_accept(&room, b.id, 100 + i, 500 + i, 2021));
            OK(ts_consider(&room, b, 1, 100 + i, 2022) == TS_GRANTED);
            OK(ts_confirm(&room.room, b.id, 500 + i));
            OK(ts_member(&room.room, b.id) && !ts_remove(&room.room, a.id));
        }
        TsBinding bnd;
        OK(!ts_open(&room.room) && ts_duo(&room.room, a.id, &bnd) == (n == 2));
        OK(ts_consider(&room, c, 1, 800, 2500) == TS_BUSY);
        OK(ts_remove(&room.room, 102) && ts_open(&room.room) && !ts_member(&room.room, 102));
    }
    TsSession r = {0};
    OK(!ts_host(&r, a, 1, 1, 2) && !ts_host(&r, a, TS_SEATS + 1, 2, 2));
    OK(ts_host(&r, a, 2, 42, 1122));
    OK(ts_consider(&r, c, 42, 80, 1300) == TS_PENDING);
    OK(!ts_accept(&r, c.id, 80, 81, 1300 + TS_SILENCE_MS));
    OK(ts_consider(&r, c, 42, 80, 1300 + TS_SILENCE_MS) == TS_REFUSED);
}

static inline void session_tests(void) {
    protocol_checks();
    for (unsigned side = 0; side < 2; side++)
        for (unsigned ask = 0; ask < 4; ask++)
            for (unsigned lost_yes = 0; lost_yes < 4; lost_yes++) {
                booth_reset();
                booth.lost_asks = ask;
                booth.lost_grants = lost_yes;
                WingLink *h = pilot + side, *g = pilot + !side;
                TsSession *a = &h->service.session, *b = &g->service.session;
                order(side, TS_CREATE, 0, 0);
                uint64_t id = a->room.id;
                OK(id && *booth.ads[side] && !h->peer.id && !booth.sent);
                Listener req = {.kind = REQUEST_CHANNEL};
                SteamPeer stranger = {0}, friend = {0};
                set_user(&stranger, ident(43));
                set_user(&friend, ident(!side));
                OK(callback_size(&req) == 136);
                callback(&req, &stranger);
                callback(&req, &friend);
                service_turn(side);
                OK(booth.accepted == 1 && !a->review.request && !h->peer.id);
                fixture_directory(!side);
                OK(g->hosting == 1 && g->roster[0].id == ident(side) && g->roster[0].opening == id);
                order(!side, TS_REQUEST, ident(side), id);
                exercise_count(3200);
                OK(g->service.session.joining.heard && !g->peer.id && !h->peer.id && !g->flow.local
                   && !h->flow.local && !booth.grants && a->room.count == 1);
                uint64_t ticket = a->review.request;
                OK(ticket && ticket == b->joining.request);
                order(side, TS_ACCEPT, ident(!side), ticket + 1);
                OK(!h->peer.id && !booth.grants);
                booth.approved = 1;
                order(side, TS_ACCEPT, ident(!side), ticket);
                OK(h->peer.id && !*booth.ads[side] && booth.withdrawals == 1);
                exercise_count(3920);
                OK(!b->joining.request && g->peer.id == ident(side) && h->peer.id == ident(!side));
                OK(tc_alive(&g->flow, g->now) && tc_alive(&h->flow, h->now)
                   && h->flow.room == g->flow.room);
                OK(b->room.count == 2 && a->room.count == 2 && h->flow.host && !g->flow.host
                   && b->room.members[1].state == TS_CONNECTED
                   && a->room.members[1].state == TS_CONNECTED);
                /* A fresh HELLO with a different grant cannot replace this peer,
                   even after the gameplay reconnect grace period. */
                route(side);
                TcFlow prior = h->flow;
                TcHead bad = {.version = TC_VERSION,
                              .epoch = 2,
                              .mission = -1,
                              .kind = TC_HELLO,
                              .serial = 34341,
                              .sample_ms = 80000,
                              .sender = prior.remote + 1,
                              .echo = prior.local};
                SteamMessage m = {.size = sizeof bad, .data = &bad};
                set_user(&m.identity, ident(!side));
                h->now += TC_REOPEN + 1;
                incoming(h, &m, NULL);
                OK(!memcmp(&prior, &h->flow, sizeof prior));
                route(side);
                wing_leave(h);
                save();
                OK(!h->service.session.room.count);
                exercise_count(180);
                OK(g->flow.ended);
            }
    for (unsigned mode = 0; mode < 8; mode++) {
        booth_reset();
        WingLink *h = pilot, *g = pilot + 1;
        TsSession *a = &h->service.session, *b = &g->service.session;
        order(0, TS_CREATE, 0, 0);
        uint64_t id = a->room.id;
        if (mode == 7) {
            booth.hidden = true;
            fixture_directory(1);
            OK(!g->hosting);
            order(0, TS_INVITE, 0, id);
            OK(booth.dialogs == 1 && !booth.invites);
            FriendJoin joined = {.from = ident(0)};
            strcpy(joined.connect, booth.invitation);
            Listener invited = {.kind = JOIN_FRIEND};
            OK(callback_size(&invited) == 264);
            callback(&invited, &joined);
            service_turn(1);
            OK(b->invitation.room == id && !b->joining.request && !g->peer.id);
            clock_ms += 2000;
            order(0, TS_SEND_INVITE, ident(1), id);
            OK(booth.invites == 1);
        }
        fixture_directory(1);
        OK(g->hosting == 1);
        order(1, TS_REQUEST, ident(0), id);
        exercise_count(240);
        uint64_t request = a->review.request;
        OK(request && b->joining.heard && !h->peer.id);
        switch (mode) {
            case 0:
            case 7:
                order(0, TS_DECLINE, ident(1), request);
                exercise_count(60);
                OK(!a->review.request && g->service.notice == TS_DENIED);
                break;
            case 1:
                order(1, TS_CANCEL, ident(0), request);
                exercise_count(60);
                OK(!a->review.request && !b->joining.request);
                break;
            case 2:
                order(0, TS_CLOSE, 0, id);
                exercise_count(60);
                OK(!a->room.id && !b->joining.request && !*booth.ads[0]);
                break;
            case 3:
                booth.revoked = true;
                order(0, TS_ACCEPT, ident(1), request);
                exercise_count(150);
                OK(!a->review.request && !b->joining.request);
                break;
            case 4:
                booth.drop = true;
                exercise_count(TS_SILENCE_MS + 500);
                OK(!a->review.request && !b->joining.request);
                break;
            case 5:
                exercise_count(TS_REVIEW_MS + 500);
                OK(!a->review.request && !b->joining.request);
                break;
            case 6:
                order(1, TS_CANCEL, ident(0), request);
                order(0, TS_ACCEPT, ident(1), request);
                OK(!a->review.request);
                break;
        }
        OK(!h->peer.id && !g->peer.id && !booth.grants);
    }
    booth_reset();
    order(0, TS_CREATE, 0, 0);
    uint64_t old = pilot->service.session.room.id;
    order(0, TS_CLOSE, 0, old);
    order(0, TS_CREATE, 0, 0);
    OK(pilot->service.session.room.id != old);
    order(1, TS_REQUEST, ident(0), old);
    OK(!booth.asks && pilot[1].service.notice == TS_MOVED);
    seat_turn(0);
    wing_sessions(pilot, false);
    OK(!*booth.ads[0] && !pilot->service.session.room.id);
    booth_reset();
    booth.unavailable = true;
    order(0, TS_CREATE, 0, 0);
    OK(pilot->service.notice == TS_HIDDEN && !*booth.ads[0]);
    booth.unavailable = false;
    exercise_count(2800);
    OK(*booth.ads[0] && ts_listed(&pilot->service, pilot->now) && pilot->service.notice == TS_IDLE);
    booth.unavailable = true;
    clock_ms += TS_AD_SECONDS * 1000u;
    service_turn(0);
    OK(*booth.ads[0] && !ts_listed(&pilot->service, pilot->now)
       && pilot->service.notice == TS_HIDDEN);
    fixture_directory(1);
    OK(!pilot[1].hosting);
    booth.unavailable = false;
    exercise_count(2800);
    OK(ts_listed(&pilot->service, pilot->now) && pilot->service.notice == TS_IDLE);
    pilot->online = false;
    service_turn(0);
    OK(!pilot->service.session.room.id);
    pilot->online = true;
    service_turn(0);
    OK(!*booth.ads[0]);
    /* Hidden game activity: an invite supplies one expiring listing, not
       a gameplay route. Late acceptance cannot restart its lifetime. */
    booth_reset();
    booth.hidden = true;
    order(0, TS_CREATE, 0, 0);
    order(0, TS_INVITE, 0, pilot->service.session.room.id);
    Listener receiver = {.kind = JOIN_FRIEND};
    FriendJoin delayed = {.from = ident(17)};
    strcpy(delayed.connect, booth.invitation);
    callback(&receiver, &delayed);
    service_turn(1);
    OK(!pilot[1].service.session.invitation.host);
    delayed.from = ident(0);
    delayed.connect[sizeof(TS_INVITE_PREFIX) - 1] = '9';
    callback(&receiver, &delayed);
    service_turn(1);
    OK(!pilot[1].service.session.invitation.host && pilot[1].service.notice == TS_VERSION);
    strcpy(delayed.connect, booth.invitation);
    clock_ms += TS_INVITE_MS - 1000;
    callback(&receiver, &delayed);
    service_turn(1);
    fixture_directory(1);
    OK(pilot[1].hosting == 1 && !pilot[1].peer.id && !booth.asks);
    clock_ms += 1000;
    service_turn(1);
    fixture_directory(1);
    OK(!pilot[1].hosting && !pilot[1].service.session.invitation.host);
    callback(&receiver, &delayed);
    service_turn(1);
    OK(!pilot[1].service.session.invitation.host);
    puts("PASS sessions: 32 paired loss schedules, 8 refusal/cancel/timeout cases, private invite "
         "callbacks, stale listings, 2-8 seat model, duo-only game binding.");
    departure_tests();
}
