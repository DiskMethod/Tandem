/* Exercise the production transport through explicit Leave, including
   the menu's end-of-flow transition. These are fake clock steps: the
   test suite never needs to sleep while waiting for a timeout. */
static void pilot_exit(unsigned i) {
    WingLink *l = seat_turn(i);
    wing_leave(l);
    save();
    OK(!l->peer.id && !l->service.session.room.id && !l->flow.local && !l->flow.accepted);
}

static void pair_in_booth(unsigned lead) {
    WingLink *host = &pilot[lead], *guest = &pilot[!lead];
    order(lead, TS_CREATE, 0, 0);
    fixture_directory(!lead);
    uint64_t key = host->service.session.room.id;
    OK(key && guest->hosting == 1 && guest->roster[0].opening == key);
    order(!lead, TS_REQUEST, ident(lead), key);
    exercise_count(160);
    uint64_t ticket = host->service.session.review.request;
    OK(ticket && guest->service.session.joining.heard);
    booth.approved = 1;
    order(lead, TS_ACCEPT, ident(!lead), ticket);
    exercise_count(720);
    OK(host->flow.host && !guest->flow.host && host->flow.room == guest->flow.room);
    OK(tc_alive(&host->flow, host->now) && tc_alive(&guest->flow, guest->now));
}

static void leave_count(unsigned ms) {
    for (unsigned n = 0; n < ms; n += 20) {
        clock_ms += 20;
        for (unsigned k = 0; k < 2; k++) {
            service_turn(k);
            if (pilot[k].flow.ended)
                pilot_exit(k);
        }
    }
}

static void departure_tests(void) {
    /* Both roles on either seat. Suppress some sends even though the
       queue accepted them, as happens if a physical route is interrupted. */
    unsigned cases = 0;
    for (unsigned lead = 0; lead < 2; lead++)
        for (unsigned first = 0; first < 2; first++)
            for (unsigned lost = 0; lost < 3; lost++)
                for (unsigned reply = 0; reply < 3; reply++) {
                    booth_reset();
                    pair_in_booth(lead);
                    booth.lost_byes = lost;
                    booth.lost_receipts = reply;
                    TsService *a = &pilot[first].service, *b = &pilot[!first].service;
                    pilot_exit(first);
                    OK(a->departed == 1 && !booth.closes[first]
                       && a->departing.peer == ident(!first));
                    /* A message for the wrong direction or account can't retire the route. */
                    TsWire stale = {.verb = TS_RECEIPT,
                                    .room = a->departing.local,
                                    .request = a->departing.remote};
                    session_closing_packet(&pilot[first], ident(!first), &stale);
                    stale.room = a->departing.remote;
                    stale.request = a->departing.local;
                    session_closing_packet(&pilot[first], ident(first), &stale);
                    OK(!a->receipts && !a->departing.ack);
                    leave_count(1900);
                    OK(!pilot[!first].peer.id && a->receipts == 1 && b->received_close == 1);
                    OK(!a->received_close && !b->departed && !a->departing.peer
                       && b->departing.reply);
                    OK(booth.bye >= lost + reply + 1 && booth.receipt >= reply + 1
                       && !booth.closes[!first]);
                    leave_count(1600);
                    OK(booth.closes[first] == 2 && booth.closes[!first] == 2 && !b->departing.peer);
                    ++cases;
                }
    /* A rapid role swap may reuse the route before its old reply window
       expires. Queued goodbyes must neither tear down nor confuse it. */
    for (unsigned lead = 0; lead < 2; lead++) {
        booth_reset();
        pair_in_booth(lead);
        TcFlow before = pilot[lead].flow;
        pilot_exit(lead);
        leave_count(260);
        OK(pilot[!lead].service.departing.reply && !pilot[!lead].peer.id);
        pair_in_booth(!lead);
        unsigned prior = booth.closes[0] + booth.closes[1];
        OK(pilot[lead].flow.local != before.local && pilot[lead].flow.remote != before.remote);
        route(lead);
        OK(session_send(ident(!lead), TS_BYE, before.local, before.remote, 0));
        save();
        route(!lead);
        OK(session_send(ident(lead), TS_BYE, before.remote, before.local, 0));
        save();
        leave_count(2800);
        OK(tc_alive(&pilot[0].flow, pilot[0].now) && tc_alive(&pilot[1].flow, pilot[1].now));
        OK(prior == booth.closes[0] + booth.closes[1]);
        pilot_exit(0);
        pilot_exit(1);
        leave_count(3100);
        OK(!pilot[0].peer.id && !pilot[1].peer.id && !pilot[0].service.departing.peer
           && !pilot[1].service.departing.peer);
    }
    /* Never invent a leave from a connection interruption alone.
       A completely lost goodbye also has a bounded sender lifetime. */
    booth_reset();
    pair_in_booth(0);
    tunnel = false;
    booth.drop = true;
    leave_count(4000);
    OK(pilot[0].peer.id && pilot[1].peer.id && !booth.bye);
    pilot_exit(1);
    leave_count(4000);
    OK(!pilot[1].service.departing.peer && !pilot[1].service.receipts && pilot[0].peer.id
       && !pilot[0].flow.ended && booth.bye > 1 && booth.bye < 11);
    tunnel = true;
    printf("PASS departure: %u host/guest loss schedules, opposite-role re-entry, stale and "
           "simultaneous goodbyes, bounded outage.\n",
           cases);
}
