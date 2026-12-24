/* Steam adapter for the session model. All calls run on the same worker
   that already owns Steam. No polling socket, lobby, chat or callback pump.
   Friend assertions are checked again at each authority boundary. */
static TsPilot session_name(uint64_t id) {
    TsPilot p = {.id = id};
    friendly_label(p.name, sizeof p.name,
                   id == api.self ? api.LocalName(api.friends) : api.Name(api.friends, id));
    return p;
}

static uint64_t session_random(void) {
    uint64_t n = 0;
    return BCryptGenRandom(NULL, (PUCHAR)&n, sizeof n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0 ? 0 : n;
}

static bool session_address(uint64_t id, SteamPeer *target) {
    if (!is_friend(id))
        return false;
    api.Clear(target);
    api.Set(target, id);
    return api.Get(target) == id;
}

static bool session_send(uint64_t to, unsigned verb, uint64_t room, uint64_t request,
                         uint64_t grant) {
    SteamPeer target = {0};
    TsWire data = {.magic = TS_MAGIC,
                   .protocol = TC_VERSION,
                   .room = room,
                   .request = request,
                   .grant = grant,
                   .verb = (uint8_t)verb,
                   .capacity = grant ? TS_DUO : 0};
    if (!ts_wire_valid(&data) || !session_address(to, &target))
        return false;
    /* Only an intentional join may initiate/reopen an underlying route.
       Ask, reply and grant are naturally repeatable. Cancel is reliable. */
    int flags = verb == TS_ASK                                                                 ? 33
                : verb == TS_WITHDRAW || verb == TS_NO || verb == TS_BYE || verb == TS_RECEIPT ? 9
                                                                                               : 1;
    return api.Send(api.messages, &target, &data, sizeof data, flags, TS_CHANNEL) == 1;
}

#include "network/departure.inc"

static bool session_ad(const TsRoom *room, char out[64]) {
    TsListing d = {room->id,    TC_VERSION,     api.Seconds(api.utils),
                   room->count, room->capacity, TD_GAMEPLAY};
    return ts_open(room) && d.at && ts_text(out, &d);
}

static void session_publish(WingLink *link) {
    TsService *service = &link->service;
    const TsRoom *room = &service->session.room;
    bool open = link->online && !link->peer.id && room->owner == api.self && ts_open(room)
                && !tl_private(&link->library);
    InterlockedExchange(&admitting,
                        open
                            || (link->online && !link->peer.id && tl_private(&link->library)
                                && link->library.flight.mate));
    if (!link->online || !api.Publish)
        return;
    if (!open && !service->posted)
        return;
    if (open && service->posted == room->id
        && ts_fresh(link->now, service->heartbeat, TS_REFRESH_MS))
        return;
    if (ts_fresh(link->now, service->attempt, 2500))
        return;
    service->attempt = link->now;
    if (!open) {
        /* Never clear all keys, touch status/connect or advertise a
           non-Tandem game command line. Retry a failed removal later. */
        if (api.Publish(api.friends, TS_PRESENCE, ""))
            service->posted = service->attempt = service->heartbeat = 0;
        return;
    }
    char text[64];
    if (session_ad(room, text) && api.Publish(api.friends, TS_PRESENCE, text)) {
        service->posted = room->id;
        service->heartbeat = link->now;
        service->attempt = 0;
        if (service->notice == TS_HIDDEN)
            service->notice = TS_IDLE;
    } else if (!ts_fresh(link->now, service->heartbeat, TS_AD_SECONDS * 1000u)) {
        ts_notice(service, TS_HIDDEN, link->now);
    }
}

static void session_reset(WingLink *link) {
    TsService *service = &link->service;
    service->session = (TsSession){0};
    service->intent = (TsIntent){0};
    service->invited_at = 0;
    service->attempt = 0;
    service->refresh = false;
    InterlockedExchange(&admitting, 0);
}
#if defined(_WIN32) || defined(TANDEM_LIBRARY_FIXTURE)
static bool member_key(uint64_t who, uint8_t out[32]);
#endif
static bool session_member_allowed(const WingLink *link, uint64_t pilot) {
    const TlFlight *admission = &link->library.flight;
    if (!link->library.enabled || !admission->card.slot)
        return true;
    if (admission->mode == TL_RESUME)
        return pilot == admission->mate;
#if defined(_WIN32) || defined(TANDEM_LIBRARY_FIXTURE)
    uint8_t key[32];
    return member_key(pilot, key) && !memcmp(admission->card.mate, key, 32);
#else
    return false;
#endif
}

static bool session_bind(WingLink *link) {
    TsBinding pair;
    SteamPeer target = {0};
    if (link->peer.id || !link->online || !ts_duo(&link->service.session.room, api.self, &pair)
        || !session_member_allowed(link, pair.peer.id) || !session_address(pair.peer.id, &target)
        || !tc_open(&link->flow, pair.local, pair.host, link->now))
        return false;
    /* Neither endpoint learns a gameplay address from presence. The
       platform authenticates the friend, and both expect exact nonces. */
    api.selected = target;
    link->flow.remote = pair.remote;
    link->peer = (WingFriend){.id = pair.peer.id, .online = true, .playing = true};
    friendly_label(link->peer.name, sizeof link->peer.name, pair.peer.name);
    link->choose = link->now;
    link->latency = link->last_ping = link->our_echo = link->peer_echo = 0;
    link->clock = (TcClock){0};
    roster_clear(link);
    link->service.notice = TS_IDLE;
    InterlockedExchange(&admitting, 0);
    api.Relay(api.network);
    return true;
}

#include "network/return.inc"

static void session_refresh(WingLink *link) {
    link->scanning = false;
    link->last_list = 0;
    link->service.refresh = true;
}

static void session_wait_end(WingLink *link, unsigned event) {
    TsService *service = &link->service;
    service->session.joining = (TsApplication){0};
    ts_notice(service, event, link->now);
    session_refresh(link);
}

static void session_callbacks(WingLink *link, bool lobby) {
    TsService *service = &link->service;
    TsSession *session = &service->session;
    FriendJoin invite = {0};
    SteamPeer peers[TS_INBOX];
    if (!TryAcquireSRWLockExclusive(&session_lock))
        return;
    unsigned n = mailbox.count;
    if (n)
        memcpy(peers, mailbox.peers, n * sizeof *peers);
    mailbox.count = 0;
    if (mailbox.invited.from) {
        invite = mailbox.invited;
        mailbox.invited = (FriendJoin){0};
    }
    ReleaseSRWLockExclusive(&session_lock);
    if (!lobby || link->peer.id || !link->online)
        return;
    if (returning(link)) {
        for (unsigned i = 0; i < n; i++) {
            uint64_t id = api.Get(peers + i);
            if (id == link->library.flight.mate && is_friend(id))
                api.Accept(api.messages, peers + i);
        }
    } else if (ts_open(&session->room) && session->room.owner == api.self) {
        for (unsigned i = 0; i < n; i++) {
            uint64_t id = api.Get(peers + i);
            /* This opens only Steam transport, never a membership slot.
               No game frames from this account can pass incoming(). */
            if (is_friend(id))
                api.Accept(api.messages, peers + i);
        }
    } else if (!session->room.id && !session->joining.request && invite.from
               && !memcmp(invite.connect, TS_INVITE_PREFIX, sizeof(TS_INVITE_PREFIX) - 1)
               && is_friend(invite.from)) {
        TsListing d;
        uint32_t now = api.Seconds(api.utils);
        if (!ts_parse(invite.connect + sizeof(TS_INVITE_PREFIX) - 1, now, TS_INVITE_MS / 1000, &d))
            return;
        if (d.version != TC_VERSION || d.capacity != TS_DUO) {
            ts_notice(service, TS_VERSION, link->now);
            return;
        }
        /* An invitation accepted near its deadline must not gain another
           two minutes. Rely on our monotonic clock after this handoff. */
        uint64_t age = now > d.at ? (now - d.at) * UINT64_C(1000) : 0;
        session->invitation =
            (TsInvitation){invite.from, d.room, link->now, TS_INVITE_MS - age, d.gameplay};
        ts_notice(service, TS_INVITED, link->now);
        session_refresh(link);
    }
}

static void session_packet(WingLink *link, const SteamMessage *m) {
    if (m && m->size == (int)sizeof(TlHello)) {
        returning_receive(link, m);
        return;
    }
    if (!m || !m->data || m->size != (int)sizeof(TsWire))
        return;
    TsWire p;
    memcpy(&p, m->data, sizeof p);
    if (!ts_wire_valid(&p))
        return;
    uint64_t id = api.Get(&m->identity);
    if (!is_friend(id))
        return;
    TsService *service = &link->service;
    TsSession *session = &service->session;
    TsRoom *room = &session->room;
    if (p.verb == TS_BYE || p.verb == TS_RECEIPT) {
        session_closing_packet(link, id, &p);
        return;
    }
    if (tl_private(&link->library))
        return;
    if (room->id && room->owner == api.self) {
        if (p.verb == TS_WITHDRAW) {
            if (ts_matches(&session->review, id, p.room, p.request))
                ts_forget_request(session, link->now);
            else if (link->peer.id == id && !link->flow.accepted && p.room == room->id
                     && p.request == link->flow.remote)
                wing_leave(link);
            return;
        }
        if (p.verb != TS_ASK)
            return;
        if (link->peer.id && id != link->peer.id)
            return;
        if (!session_member_allowed(link, id)) {
            session_send(id, TS_NO, p.room, p.request, 0);
            return;
        }
        enum TsDecision result =
            ts_consider(session, session_name(id), p.room, p.request, link->now);
        const TsMember *pilot = result == TS_GRANTED ? ts_member(room, id) : NULL;
        if (pilot)
            session_send(id, TS_YES, p.room, p.request, pilot->grant);
        else
            session_send(id,
                         result == TS_REFUSED   ? TS_NO
                         : result == TS_BUSY    ? TS_FULL
                         : result == TS_PENDING ? TS_ACK
                                                : TS_GONE,
                         p.room, p.request, 0);
        return;
    }
    TsApplication *j = &session->joining;
    if (!ts_matches(j, id, p.room, p.request) || !ts_waiting(j, link->now))
        return;
    switch (p.verb) {
        case TS_ACK:
            j->heard = link->now;
            break;
        case TS_NO:
            session_wait_end(link, TS_DENIED);
            break;
        case TS_FULL:
            session_wait_end(link, TS_REVIEWING);
            break;
        case TS_GONE:
            session_wait_end(link, TS_MOVED);
            break;
        case TS_YES:
            if (p.capacity != TS_DUO
                || !ts_admit(session, session_name(api.self), id, p.room, p.request, p.grant,
                             p.capacity, link->now))
                return;
            if (!session_bind(link)) {
                session_reset(link);
                session_wait_end(link, TS_UNAVAILABLE);
            }
            break;
        default:
            break;
    }
}

static void session_receive(WingLink *link) {
    SteamMessage *batch[12];
    int n = api.Receive(api.messages, TS_CHANNEL, batch, 12);
    if (n <= 0 || n > 12)
        return;
    for (int i = 0; i < n; i++)
        if (batch[i]) {
            session_packet(link, batch[i]);
            api.Release(batch[i]);
        }
}

static bool session_invite_text(const TsRoom *room, char value[96]) {
    char ad[64];
    if (!session_ad(room, ad))
        return false;
    int n = snprintf(value, 96, TS_INVITE_PREFIX "%s", ad);
    return n > 0 && n < 96;
}

static void session_intent(WingLink *link, TsIntent q) {
    TsService *service = &link->service;
    TsSession *session = &service->session;
    TsRoom *room = &session->room;
    TsApplication a = session->review;
    if (link->peer.id || !q.op || !link->online)
        return;
    if (link->library.enabled) {
        const TlFlight *admission = &link->library.flight;
        if (!admission->mode || admission->mode == TL_RESUME || !link->library.title
            || link->library.cancel
            || ((q.op == TS_CREATE || q.op == TS_ACCEPT)
                && (admission->mode == TL_BROWSE || point_empty(admission->mine.id)))
            || (q.op == TS_REQUEST && admission->mode != TL_BROWSE))
            return;
    }
    if (q.op == TS_CREATE) {
        if (room->id || session->joining.request)
            return;
        if (!ts_host(session, session_name(api.self), TS_DUO, session_random(), link->now)) {
            ts_notice(service, TS_UNAVAILABLE, link->now);
            return;
        }
        service->notice = TS_IDLE;
        service->attempt = service->heartbeat = 0;
        api.Relay(api.network);
        return;
    }
    if (q.op == TS_CLOSE && room->owner == api.self && room->id && q.token == room->id) {
        if (a.request)
            session_send(a.pilot.id, TS_NO, a.room, a.request, 0);
        session_reset(link);
        ts_notice(service, TS_CLOSED, link->now);
        roster_clear(link);
        return;
    }
    if (q.op == TS_BROWSE && !room->id && !session->joining.request) {
        session_refresh(link);
        return;
    }
    if (q.op == TS_REQUEST && !room->id && !session->joining.request && q.peer && q.token) {
        FriendGame game = {0};
        bool playing = api.Game(api.friends, q.peer, &game) && (game.game & 0xffffffu) == APP_ID;
        unsigned game_id = TD_GAMEPLAYS;
        if (!is_friend(q.peer)
            || session_listing(link, q.peer, playing, api.Seconds(api.utils), &game_id) != q.token
            || game_id != TD_GAMEPLAY) {
            session_wait_end(link, TS_MOVED);
            return;
        }
        if (!ts_join(session, session_name(q.peer), api.self, q.token, session_random(),
                     link->now)) {
            ts_notice(service, TS_UNAVAILABLE, link->now);
            return;
        }
        service->notice = TS_IDLE;
        api.Relay(api.network);
        return;
    }
    if (q.op == TS_CANCEL
        && ts_matches(&session->joining, q.peer, session->joining.room, q.token)) {
        session_send(q.peer, TS_WITHDRAW, session->joining.room, q.token, 0);
        session_wait_end(link, TS_IDLE);
        return;
    }
    if (!ts_open(room) || room->owner != api.self)
        return;
    if (q.op == TS_INVITE || q.op == TS_SEND_INVITE) {
        if (a.request || q.token != room->id || ts_fresh(link->now, service->invited_at, 1500))
            return;
        char value[96];
        bool ready = session_invite_text(room, value);
        service->invited_at = link->now;
        if (ready && q.op == TS_INVITE && api.Dialog && api.Overlay && api.Overlay(api.utils)) {
            api.Dialog(api.friends, value);
            return;
        }
        bool sent = ready && q.op == TS_SEND_INVITE && q.peer && is_friend(q.peer) && api.Invite
                    && api.Invite(api.friends, q.peer, value);
        ts_notice(service, sent ? TS_SENT : TS_INVITE_ERROR, link->now);
        return;
    }
    if ((q.op != TS_ACCEPT && q.op != TS_DECLINE) || !ts_matches(&a, q.peer, room->id, q.token))
        return;
    if (q.op == TS_DECLINE || !ts_waiting(&a, link->now) || !is_friend(q.peer)) {
        ts_forget_request(session, link->now);
        session_send(q.peer, TS_NO, a.room, a.request, 0);
        return;
    }
    uint64_t grant = session_random();
    if (!ts_accept(session, q.peer, q.token, grant, link->now))
        return;
    if (!session_bind(link)) {
        ts_remove(room, q.peer);
        session_send(q.peer, TS_NO, a.room, a.request, 0);
        ts_notice(service, TS_UNAVAILABLE, link->now);
        return;
    }
    session_send(q.peer, TS_YES, a.room, a.request, grant);
}

/* Called before the ordinary gameplay pump, with no game lock held.
   Expire stale rows and process withdrawals before accepting a UI action. */
void wing_sessions(WingLink *link, bool lobby) {
    TsService *service = &link->service;
    TsSession *session = &service->session;
    TsIntent q = service->intent;
    service->intent = (TsIntent){0};
    service->owner = api.self;
    service->enabled = true;
    service->lobby = lobby;
    if (!link->online || !api.self) {
        InterlockedExchange(&admitting, 0);
        if (!link->peer.id && (session->room.id || session->joining.request)) {
            session_reset(link);
            ts_notice(service, TS_DISCONNECTED, link->now);
        }
        return;
    }
    if (lobby && !link->peer.id
        && (!service->features_at || link->now - service->features_at >= 1200)) {
        service->overlay = api.Overlay && api.Dialog && api.Overlay(api.utils);
        service->invite = api.Invite != NULL;
        service->features_at = link->now;
    }
    session_callbacks(link, lobby);
    if (!lobby && !link->peer.id) {
        if (session->room.id || session->joining.request)
            session_reset(link);
        if (service->departing.peer) {
            session_receive(link);
            session_drain(link);
        }
        session_publish(link);
        return;
    }
    if (session->invitation.host && !ts_invitation_current(&session->invitation, link->now)) {
        session->invitation = (TsInvitation){0};
        session_refresh(link);
    }
    if (!link->peer.id && session->review.request
        && (!ts_waiting(&session->review, link->now) || !is_friend(session->review.pilot.id)))
        ts_forget_request(session, link->now);
    if (!link->peer.id && session->joining.request
        && (!ts_waiting(&session->joining, link->now) || !is_friend(session->joining.pilot.id)))
        session_wait_end(link, TS_EXPIRED);
    /* A queued local cancellation wins even if a grant arrived since
       the last rendered frame. Likewise process peer withdrawals before
       attempting to approve a pending request. */
    if (q.op == TS_CANCEL && !link->peer.id) {
        session_intent(link, q);
        q = (TsIntent){0};
    }
    if (lobby && returning(link))
        returning_send(link);
    if (returning(link) || service->departing.peer || session->joining.request
        || (session->room.id && !link->flow.accepted)
        || (link->peer.id && !ts_fresh(link->now, service->polled, 48))) {
        service->polled = link->now;
        session_receive(link);
    }
    if (lobby && !link->peer.id)
        session_intent(link, q);
    if (session->joining.request && !ts_fresh(link->now, session->joining.sent, TS_RETRY_MS)) {
        session_send(session->joining.pilot.id, TS_ASK, session->joining.room,
                     session->joining.request, 0);
        session->joining.sent = link->now;
    }
    if (link->peer.id && session->room.id && !link->flow.ended) {
        TsBinding binding;
        if (!ts_duo(&session->room, api.self, &binding) || binding.peer.id != link->peer.id
            || binding.local != link->flow.local || binding.remote != link->flow.remote)
            wing_leave(link);
        else if (link->flow.accepted)
            ts_confirm(&session->room, binding.host ? binding.peer.id : api.self,
                       binding.host ? binding.local : binding.remote);
        else if (!ts_fresh(link->now, link->choose, TS_BIND_MS)) {
            wing_leave(link);
            ts_notice(service, TS_EXPIRED, link->now);
        }
    }
    session_drain(link);
    session_publish(link);
}
