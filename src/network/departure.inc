/* Steam's reliable send queues a message. Closing the last channel in
   the same turn can dispose of the route before the peer sees it. End
   membership immediately, but retire the physical route asynchronously.
   The two directional nonces bind a goodbye to this exact connection.
   This is never started by time alone or by an ordinary packet gap. */
static bool session_depart(WingLink *link) {
    const TcFlow *flow = &link->flow;
    TsService *service = &link->service;
    if (!service->enabled || !link->online || !link->peer.id || !flow->local || !flow->remote
        || flow->local == flow->remote)
        return false;
    service->departing = (TsDeparture){.peer = link->peer.id,
                                       .local = flow->local,
                                       .remote = flow->remote,
                                       .start = link->now,
                                       .reply = flow->ended};
    if (!flow->ended)
        ++service->departed;
    return true;
}

static void session_closing_packet(WingLink *link, uint64_t id, const TsWire *p) {
    TsService *service = &link->service;
    TsDeparture *d = &service->departing;
    if (p->verb == TS_BYE && id == link->peer.id && p->room == link->flow.remote
        && p->request == link->flow.local) {
        if (!link->flow.ended)
            ++service->received_close;
        link->flow.ended = true;
        link->flow.accepted = false;
        return;
    }
    if (id != d->peer || p->room != d->remote || p->request != d->local)
        return;
    if (p->verb == TS_RECEIPT && !d->ack) {
        d->ack = true;
        ++service->receipts;
    } else if (p->verb == TS_BYE) {
        /* Simultaneous Leave, or a lost reply. Never switch the current
           session back to the old room just to finish sending. */
        d->reply = true;
        d->sent = 0;
    }
}

static void session_drain(WingLink *link) {
    TsDeparture *d = &link->service.departing;
    if (!d->peer)
        return;
    const TsSession *session = &link->service.session;
    bool reused = d->peer == link->peer.id || d->peer == session->review.pilot.id
                  || d->peer == session->joining.pilot.id;
    bool done = (!d->reply && d->ack) || !ts_fresh(link->now, d->start, 2500);
    if (done || reused) {
        /* Don't tear down a new route to the same friend. Nor disconnect
           the incoming transport while hosting another open campaign. */
        SteamPeer remote = {0};
        if (!reused && !ts_open(&session->room) && session_address(d->peer, &remote)) {
            api.Close(api.messages, &remote, TC_CHANNEL);
            api.Close(api.messages, &remote, TS_CHANNEL);
        }
        *d = (TsDeparture){0};
        return;
    }
    if (!d->sent || (!d->reply && !ts_fresh(link->now, d->sent, 300))) {
        session_send(d->peer, d->reply ? TS_RECEIPT : TS_BYE, d->local, d->remote, 0);
        d->sent = link->now;
    }
}
