/* Rendezvous for an EXISTING campaign. Both pilots independently picked
   a local library entry. Never publish a permanent ID, campaign name or
   membership in Steam presence. A nonce proves freshness in each direction;
   the ticketed pair is still not a gameplay grant. */
static bool returning(const WingLink *link) {
    const TlFlight *admission = &link->library.flight;
    return tl_private(&link->library) && admission->mate && admission->hello.nonce
           && !admission->admitted;
}

static void returning_send(WingLink *link) {
    TlFlight *admission = &link->library.flight;
    SteamPeer target = {0};
    if (!returning(link) || !session_address(admission->mate, &target)
        || !tl_hello(&admission->hello) || ts_fresh(link->now, admission->knock, 450))
        return;
    admission->knock = link->now;
    api.Send(api.messages, &target, &admission->hello, sizeof admission->hello, 33, TS_CHANNEL);
}

static void returning_receive(WingLink *link, const SteamMessage *m) {
    if (!returning(link) || !link->service.lobby || !m->data || m->size != (int)sizeof(TlHello))
        return;
    TlFlight *admission = &link->library.flight;
    uint64_t peer = api.Get(&m->identity);
    if (peer != admission->mate || !is_friend(peer))
        return;
    TlHello p;
    memcpy(&p, m->data, sizeof p);
    TlHello *h = &admission->hello;
    if (!tl_hello_shape(&p) || p.nonce == h->nonce || (p.echo && p.echo != h->nonce))
        return;
    if (!tl_hello(&p)) {
        /* An older campaign handshake can never establish a room or even
           advance our nonce. A transient hint is better than waiting forever.
           Do not break a later compatible session because of a delayed hello. */
        if (!link->peer.id && point_equal(p.id, h->id))
            admission->other_version = link->now;
        return;
    }
    admission->other_version = 0;
    if (!point_equal(p.id, h->id)) {
        /* Display only a locally known campaign belonging to this pilot.
           Never turn this mismatch into a change of selection. */
        if (!link->peer.id) {
            admission->remote = p;
            admission->exposed = link->now;
        }
        return;
    }
    /* Respond to a retransmission after binding but never replace an
       admitted transport with a different room or roll of the dice. */
    if (link->peer.id) {
        if (peer == link->peer.id && p.nonce == h->echo)
            returning_send(link);
        return;
    }
    TsSession *session = &link->service.session;
    if (session->room.id || session->joining.request)
        return;
    if (h->echo != p.nonce) {
        h->echo = p.nonce;
        admission->knock = 0;
    }
    admission->remote = p;
    admission->exposed = 0;
    returning_send(link);
    if (p.echo != h->nonce)
        return;
    bool lead = tl_leads(h, &p, api.self, peer);
    uint64_t room = lead ? h->room : p.room;
    TsPilot local = session_name(api.self), other = session_name(peer);
    TsSession proposal = {0};
    if (lead) {
        if (!ts_host(&proposal, local, TS_DUO, room, link->now)
            || !ts_reserve(&proposal.room, other, p.nonce, h->nonce, link->now))
            return;
    } else if (!ts_join(&proposal, other, api.self, room, h->nonce, link->now)
               || !ts_admit(&proposal, local, peer, room, h->nonce, p.nonce, TS_DUO, link->now))
        return;
    *session = proposal;
    if (!session_bind(link)) {
        session_reset(link);
        tl_error(admission, TL_CHANNEL_ERROR);
    }
}
