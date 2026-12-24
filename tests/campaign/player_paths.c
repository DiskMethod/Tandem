/* Fast player-path smoke: two in-memory campaign actors and native-shaped
   local waits, no AC6 launch, files, platform service or timed delay. */
#include "tests/campaign/fixture.h"
#include "tests/campaign/fixture/moments.h"
#include "tests/campaign/fixture/speech.h"

static NominationWire card;
static TripReceipt ping;

static bool capture(uint16_t kind, const void *src, size_t n, bool reliable) {
    if (kind == NOMINATE) {
        assert(reliable && n == sizeof card);
        memcpy(&card, src, n);
        return true;
    }
    if (kind == TRIP_PACKET) {
        assert(reliable && n == sizeof ping);
        memcpy(&ping, src, n);
        return true;
    }
    return send_frame(kind, src, n, reliable);
}

static void choose_without_voting(void) {
    menus(0, 0);
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = rigs + i;
        f->c.send = capture;
        f->c.epoch = i + 10;
        f->c.mission = f->state.mission = f->pilot.mission = 9001;
    }
    spin(5);
    select_rig(1);
    assert(suggestion_pair(&active->c));
    assert(story.menu_arm && story.me.highlight == 2010);
    mission_vote_tick(&active->c, 2010, false, NULL);
    fill_offer(&active->c, true);
    suggestion_tick(&active->c, true);
    assert(card.id == 2010 && !card.reply && !story.me.plan.kind);
    save_rig();
    select_rig(0);
    assert(story_receive(&active->c, NOMINATE, &card, sizeof card));
    fill_offer(&active->c, true);
    suggestion_tick(&active->c, true);
    assert(card.id == 2010 && card.reply && !story.me.plan.kind && story.offer.suggestion[0]);
    save_rig();
    select_rig(1);
    assert(story_receive(&active->c, NOMINATE, &card, sizeof card));
    assert(story.suggestion.ack && !story.me.plan.kind);
    story.menu_arm = 0;
    suggestion_tick(&active->c, true);
    assert(!card.id && !story.me.plan.kind);
}

static int trip(unsigned side, const Area *a, bool natural) {
    select_rig(side);
    uint8_t *event = active->sensor_event;
    uint8_t node[0x68] = {0};
    put64(node, 0, IMAGE + TRIP_TABLE);
    put8(node, 0x18, natural);
    put8(node, 0x19, 1);
    put32(node, 0x28, 20000);
    put16(node, 0x30, UINT16_MAX);
    put32(node, 0x34, story_map_base(a) + 732);
    put16(node, 0x3c, UINT16_MAX);
    put8(node, 0x41, 1);
    put32(event, 0x28, story_map_base(a) + 3200);
    put16(event, 0x2c, 32);
    put32(event, 0x88, key(a));
    trip_observe((uintptr_t)node, (uintptr_t)event, MOMENT_POLL);
    save_rig();
    return node[0x18] & 1;
}

static void hazard(void) {
    unsigned id = 0;
    for (unsigned j = 0; j < CONTRACTS; j++)
        if (story_map(contracts[j].id)->mst == 720)
            id = contracts[j].id;
    assert(id);
    const Area *a = story_map(id);
    moment_live(id);
    for (unsigned j = 0; j < 2; j++)
        rigs[j].c.send = capture;
    assert(!trip(0, a, false) && trip(1, a, true));
    trip_tick(&active->c, a);
    assert(ping.trips == (1u << 24));
    save_rig();
    select_rig(0);
    assert(story_receive(&active->c, TRIP_PACKET, &ping, sizeof ping));
    trip_tick(&active->c, a);
    save_rig();
    assert(trip(0, a, false) && !trip(0, a, false));
    Area personal = {.mst = 850};
    assert(!trip_count(&personal) && trip_index(&personal, 3200, 32, 732, 1) < 0);
}

static void producer(void) {
    moment_live(3230);
    select_rig(1);
    const Area *a = story_map(3230);
    for (unsigned i = 0; i < a->n_input; i++)
        if (story_rule(a, i)->event == 2800) {
            assert(!story_owns_output(&active->c, 2106800800, 62502009));
            sensor_occurrence(bridge.active, i, true);
            assert(story_owns_output(&active->c, 2106800800, 62502009));
            assert(!story_owns_output(&active->c, 2106800800, 62502004));
            ++active->c.peer_epoch;
            assert(!story_owns_output(&active->c, 2106800800, 62502009));
            return;
        }
    assert(false);
}

static void language_variants(void) {
    moment_live(3230);
    const Area *a = story_map(3230);
    assert(radio_together(a, (RadioTx){1, 2, 1}, (RadioTx){2, 7, 1}));
    assert(!radio_together(a, (RadioTx){1, 2, 1}, (RadioTx){2, 3, 1}));
    assert(!radio_together(a, (RadioTx){1, 2, 1}, (RadioTx){2, 7, 2}));
    assert(request_line(0, 2) && request_line(1, 7));
    for (unsigned k = 0; k < 4; k++) {
        assert(!line_done(0, false, false) && !line_done(1, false, false));
        cycle(0, 0);
    }
    assert(!line_done(0, true, false));
    spin(1);
    assert(!line_done(1, true, false));
    spin(4);
    assert(line_done(0, true, true) && line_done(1, true, true));
    for (unsigned j = 0; j < 2; j++)
        assert((rigs[j].mail.radio.node.finished & 255) == MS_PEER);
}

int main(void) {
    install_test();
    choose_without_voting();
    hazard();
    producer();
    language_variants();
    puts("Player: advisory selection, shared contact, independent movement, native effect "
         "ownership.");
    return 0;
}
