#include "tests/network/session_fixture.h"

int main(void) {
    for (unsigned s = 0; s < 2; s++) {
        WingLink *p = &pilot[s];
        route(s);
        api = (Steam){.self = ident(s),
                      .messages = &slots,
                      .friends = &slots,
                      .network = &slots,
                      .Friend = is_known,
                      .Count = friend_count,
                      .Id = user,
                      .Name = alias,
                      .State = online,
                      .Game = playing,
                      .Clear = clear_user,
                      .Set = set_user,
                      .Get = get_user,
                      .Accept = accept_peer,
                      .Relay = route_init,
                      .Send = transmit,
                      .Receive = receive,
                      .Release = release,
                      .Close = close_peer};
        p->available = p->online = true;
        p->epoch = 1;
        p->mission = 2010;
        p->scene = 0x1010000;
        friends(p);
        OK(p->count == 4 && p->roster[0].playing && !strcmp(p->roster[0].name, "Test Pilot"));
        OK(!wing_connect(p, 1, p->roster[1].id, s == 0));
        OK(!wing_connect(p, 0, 123, s == 0) && !p->peer.id);
        OK(wing_connect(p, 0, p->roster[0].id, false)); /* both mistakenly chose Join */
        OK(p->peer.id == ident(!s) && !p->flow.accepted);
        save();
    }
    OK(relay == 2);
    uint64_t room = 0;
    for (clock_ms = 0; clock_ms < 8600; clock_ms += 4) {
        tunnel = clock_ms < 3200 || clock_ms > 5100;
        for (unsigned s = 0; s < 2; s++) {
            route(s);
            WingLink *p = &pilot[s];
            if (clock_ms == 6800)
                p->epoch++;
            wing_pump(p, deliver);
            if (clock_ms == 204) {
                OK(wing_same_role(p) && wing_can_switch(p) == (s == 0));
                uint64_t token = p->flow.local;
                OK(!wing_switch(p, p->peer.id + 1, false) && !wing_switch(p, p->peer.id, true));
                OK(wing_switch(p, p->peer.id, false) == (s == 0));
                OK(p->flow.host == (s == 0) && (token != p->flow.local) == (s == 0));
            }
            if (clock_ms == 2212)
                OK(!wing_switch(p, p->peer.id, s == 0));
            if (clock_ms == 2200) {
                OK(tc_alive(&p->flow, p->now));
                room = p->flow.room;
            }
            if (clock_ms == 4900)
                OK(!tc_alive(&p->flow, p->now));
            if (clock_ms == 6252)
                OK(tc_alive(&p->flow, p->now) && p->flow.room == room);
            if (clock_ms == 7300)
                OK(p->flow.generation == 2 && tc_alive(&p->flow, p->now));
            if (tc_alive(&p->flow, p->now) && clock_ms % 16 == 0) {
                CPose body = {
                    .clock = (uint32_t)clock_ms + 1, .flags = CP_HERE, .q = {0, 0, 0, 32767}};
                OK(wing_send_at(p, CP_POSE, &body, sizeof(body), false, p->now - 2));
            }
            if (clock_ms == 2820 || clock_ms == 8100) {
                uint8_t block[8193] = {0};
                block[0] = (uint8_t)s;
                block[8192] = 122;
                OK(wing_send(p, 16, block, sizeof(block), true));
                block[999] = 152;
                OK(wing_send(p, 64, block, 1000, true));
                TcFlow old = p->flow;
                TcPacket bad = {.h = {.version = TC_VERSION,
                                      .host = (uint8_t)!p->flow.host,
                                      .kind = 64,
                                      .sender = p->flow.remote,
                                      .echo = p->flow.local,
                                      .epoch = 98,
                                      .sample_ms = p->now,
                                      .serial = old.latest[64] + 99999,
                                      .mission = 2010,
                                      .bytes = 16,
                                      .flags = TC_PACKED | TC_SMALL}};
                bad.data[15] = 128; /* references a nonexistent word in the last group */
                SteamMessage m = {.data = &bad, .size = sizeof(TcHead) + 16};
                set_user(&m.identity, ident(!s));
                incoming(p, &m, deliver);
                OK(!memcmp(&p->flow, &old, sizeof old));
            }
            save();
        }
    }
    for (unsigned s = 0; s < 2; s++) {
        OK(moves[s] > 140 && counts[s] == 2 && pilot[s].latency > 5 && pilot[s].latency < 140
           && pilot[s].rejected);
        OK(packed[s] == 2 && pilot[s].sent_bytes.packed == 2
           && pilot[s].received_bytes.packed == 2);
        OK(pilot[s].received_bytes.bytes < pilot[s].received_bytes.plain);
        OK(pilot[s].flow.room == room);
        TcMoment m = tc_clock(&pilot[s].clock, room, pilot[s].now, s == 0);
        OK(m.at && m.rtt >= 32 && m.rtt <= 88);
        OK(!s ? !m.shift : (m.shift >= -71016 && m.shift <= -70984));
    }
    route(0);
    wing_leave(&pilot[0]);
    save();
    OK(!pilot[0].clock.room);
    for (unsigned j = 0; j < 40; j++) {
        clock_ms += 4;
        route(1);
        wing_pump(&pilot[1], deliver);
        save();
    }
    OK(pilot[1].flow.ended && closed == 1);
    Listener monitor = {.kind = GAME_OVERLAY};
    uint8_t raised = 1;
    callback(&monitor, &raised);
    OK(wing_overlay() && callback_size(&monitor) == 1);
    raised = 0;
    callback(&monitor, &raised);
    OK(!wing_overlay());
    roster_test();
    printf("PASS adapter: mutual pilot picks, changed friend list, %u/%u poses, 4 reliable chunks, "
           "%u dropped, %u/%u rejected, reconnect and leave.\n",
           moves[0], moves[1], lost, pilot[0].rejected, pilot[1].rejected);
    session_tests();
    return 0;
}
