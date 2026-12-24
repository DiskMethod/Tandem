/* Real session model, adapter, selection/activation coordinator and
   launcher messages. Reuse the Steam double and deterministic packet
   loss. The game boundary is modeled by explicit title observations. */
#define TANDEM_LIBRARY_FIXTURE
#include "tests/network/session_fixture.h"
static PointFiles files[2];
static bool paused_choice[2];
static bool garage_confirmed[2];
static void attach_storage(unsigned which, TlLibrary *v);
static void pump_storage(unsigned which, TlLibrary *v);

static void lib_turn(unsigned i) {
    WingLink *l = seat_turn(i);
    TlLibrary *v = &l->library;
    TlFlight *a = &v->flight;
    library_files = files[i];
    v->waiting = !paused_choice[i];
    wing_sessions(l, true);
    wing_pump(l, NULL);
    wing_library(l, true);
    files[i] = library_files;
    OK(!library_files.ready);
    pump_storage(i, v);
    if (a->job.ticket) {
        if (a->job.action != AC_PROCEED) {
            OK(a->prepared && a->registered);
            v->activated =
                ac_result(a->job.ticket, a->job.action == AC_CREATE ? AC_VACANT : AC_OCCUPIED);
        } else {
            OK(a->verified && a->registered
               && (a->solo || tl_agreed(a, l->flow.room) || v->cancel));
            v->activated = ac_result(a->job.ticket, AC_SENT);
        }
    }
    tl_launch_vote(v, l->flow.room, tl_agreed(a, l->flow.room));
    if (a->issued && !a->active) {
        tl_entered(a, l->now);
        v->progress = (PointBook){.cleared = 1, .available = 2, .cycle = 1};
    }
    save();
}

static void lib_turns(unsigned count) {
    for (unsigned j = 0; j < count; j++) {
        clock_ms += 25;
        lib_turn(j & 1);
        lib_turn(!(j & 1));
    }
}

static void disconnect_both(void) {
    for (unsigned i = 0; i < 2; i++)
        pilot[i].library.cancel = true;
    lib_turns(48);
    for (unsigned i = 0; i < 2; i++) {
        TlLibrary *v = &pilot[i].library;
        OK(!v->flight.mode && !v->io.op && v->loaded && !v->refresh && !v->error);
        OK(!pilot[i].peer.id && !pilot[i].flow.room);
    }
}

static void wait_entered(unsigned count) {
    for (unsigned j = 0; j < count; j++) {
        lib_turns(1);
        if (pilot[0].library.flight.entered && pilot[1].library.flight.entered)
            return;
    }
    for (unsigned j = 0; j < 2; j++) {
        TlLibrary *v = &pilot[j].library;
        TlFlight *a = &v->flight;
        fprintf(stderr,
                "side %u, mode %u, failure %u/%u, io %u, phase %x/%x, stage %u/%u, sent %u, rx %u, "
                "hello %u, offered %u\n",
                j, a->mode, v->error, a->error, v->io.op, a->mine.flags, a->theirs.flags,
                a->job.action, a->profile_status, pilot[j].sent, pilot[j].received, booth.hello,
                !!a->hello.echo);
    }
    OK(0);
}

static PointID new_run(unsigned first, unsigned how) {
    TlLibrary *host = &pilot[first].library, *guest = &pilot[!first].library;
    const char name[TL_NAME] = "RAVENS";
    OK(tl_offer(host, how, name));
    OK(tl_browse(guest));
    lib_turns(5);
    OK(host->flight.requested && *booth.ads[first]);
    fixture_directory(!first);
    OK(pilot[!first].hosting == 1);
    order(!first, TS_REQUEST, ident(first), pilot[first].service.session.room.id);
    lib_turns(50);
    uint64_t ticket = pilot[first].service.session.review.request;
    OK(ticket);
    booth.approved = 1;
    order(first, TS_ACCEPT, ident(!first), ticket);
    lib_turns(150);
    OK(host->flight.room && guest->flight.room && !guest->flight.reviewed);
    OK(!guest->flight.registered && !host->flight.registered);
    OK(!guest->flight.job.ticket && !host->flight.job.ticket && tl_sign(guest));
    wait_entered(720);
    OK(point_equal(host->flight.card.id, guest->flight.card.id)
       && host->flight.card.slot != guest->flight.card.slot && pilot[first].flow.host
       && !pilot[!first].flow.host);
    PointID id = host->flight.card.id;
    disconnect_both();
    OK(point_equal(host->shelf.last, id) && point_equal(guest->shelf.last, id));
    return id;
}

static int shelf_flow(void) {
    booth_reset();
    booth.lost_asks = 1;
    booth.lost_grants = 1;
    TlLibrary *a = &pilot[0].library, *b = &pilot[1].library;
    *a = *b = (TlLibrary){.enabled = true, .title = true, .can_play = true};
    attach_storage(0, a);
    attach_storage(1, b);
    lib_turns(10);
    OK(a->loaded && b->loaded && !a->error && !b->error);
    PointID old = new_run(0, TL_NEW);
    PointID x = new_run(1, TL_NEW);
    PointID y = new_run(0, TL_NEW);
    OK(!point_equal(x, y) && !point_equal(x, old) && !point_equal(y, old));
    OK(a->shelf.count == 3 && b->shelf.count == 3);
    /* Back arrived after the worker accepted SELECT but before the UI
       consumed its reply. It must be possible to pick a different card. */
    OK(tl_choose(a, &a->shelf.cards[1], false));
    for (unsigned t = 0; t < 12 && atomic_load(&a->port->phase) != TL_PORT_SERVED; t++)
        lib_turns(1);
    OK(a->io.op == TL_SELECT && !a->flight.registered
       && atomic_load(&a->port->phase) == TL_PORT_SERVED);
    a->cancel = true;
    lib_turns(32);
    OK(!a->flight.mode && !a->io.op && !a->error);
    OK(tl_choose(a, &a->shelf.cards[0], false));
    lib_turns(14);
    OK(a->flight.registered && !a->flight.error);
    disconnect_both();
    /* Both launchers reserved a compatible local slot. A different peer
       projection must still stop BEFORE either receives an activation.
       Here one fixture transmits a foreign stamp and the other rejects. */
    for (unsigned i = 0; i < 2; i++) {
        OK(tl_choose(a, &a->shelf.selected, false));
        OK(tl_choose(b, &b->shelf.selected, false));
        if (i)
            a->flight.mine.content.gameplay[0] ^= 1;
        else
            b->flight.mine.content.registry[31] ^= 1;
        lib_turns(190);
        OK(a->flight.error && b->flight.error);
        OK(i ? b->flight.error == TL_DIFFERENT : a->flight.error == TL_TABLES);
        OK(!a->flight.prepared && !b->flight.prepared);
        OK(!a->flight.job.ticket && !b->flight.job.ticket);
        disconnect_both();
    }
    booth.hidden = true;
    OK(tl_choose(a, &a->shelf.cards[1], false));
    OK(tl_choose(b, &b->shelf.cards[0], false));
    lib_turns(150);
    OK(!pilot[0].peer.id && !pilot[1].peer.id && a->flight.exposed && b->flight.exposed);
    OK(!a->flight.job.ticket && !b->flight.job.ticket && !*booth.ads[0] && !*booth.ads[1]);
    /* Only the mistaken pilot goes back. A cancel dialog on the
       other side must withhold the last vote, not abandon the room. */
    a->cancel = true;
    lib_turns(36);
    OK(!a->flight.mode && !a->io.op && b->flight.mode == TL_RESUME);
    paused_choice[1] = true;
    OK(tl_choose(a, &a->shelf.cards[0], false));
    lib_turns(160);
    OK(tl_agreed(&a->flight, pilot[0].flow.room) && !a->flight.issued && !b->flight.issued);
    OK(!tl_crew_present(&a->flight, pilot[0].flow.room));
    OK(a->flight.mine.armed && !b->flight.mine.armed);
    paused_choice[1] = false;
    wait_entered(300);
    OK(point_equal(a->flight.card.id, y) && point_equal(b->flight.card.id, y));
    lib_turns(110);
    OK(tl_crew_present(&a->flight, pilot[0].flow.room)
       && tl_crew_present(&b->flight, pilot[1].flow.room));
    disconnect_both();
    OK(point_equal(a->shelf.last, y) && point_equal(b->shelf.last, y));
    booth.lost_hello = booth.hello + 3;
    OK(tl_choose(a, &a->shelf.cards[1], false));
    OK(tl_choose(b, &b->shelf.cards[1], true));
    wait_entered(800);
    OK(!pilot[0].flow.host && pilot[1].flow.host && tl_agreed(&a->flight, pilot[0].flow.room));
    OK(!*booth.ads[0] && !*booth.ads[1] && point_equal(a->flight.card.id, x));
    disconnect_both();
    OK(point_equal(a->shelf.last, x) && point_equal(b->shelf.last, x));
    OK(tl_choose(a, &a->shelf.selected, false));
    lib_turns(90);
    OK(!a->flight.job.ticket);
    WingLink *l = seat_turn(0);
    TlHello previous = a->flight.hello;
    OK(tl_hello(&previous));
    --previous.version;
    previous.nonce += 7;
    previous.echo = 0;
    SteamMessage stale = {.size = sizeof previous, .data = &previous};
    set_user(&stale.identity, a->flight.mate);
    uint64_t echo = a->flight.hello.echo;
    returning_receive(l, &stale);
    OK(a->flight.other_version == l->now && !a->flight.room && !a->flight.job.ticket
       && !a->flight.error && a->flight.hello.echo == echo && !l->peer.id);
    save();
    OK(tl_choose(b, &b->shelf.selected, false));
    wait_entered(700);
    OK(pilot[0].flow.host && !pilot[1].flow.host);
    disconnect_both();
    OK(tl_choose(a, &a->shelf.selected, false));
    OK(tl_choose(b, &b->shelf.selected, false));
    b->flight.mine.recover = 1;
    lib_turns(300);
    OK(tl_agreed(&a->flight, pilot[0].flow.room) && !a->flight.issued && !b->flight.issued);
    disconnect_both();
    OK(tl_choose(a, &a->shelf.selected, false));
    a->flight.solo = true;
    lib_turns(80);
    OK(a->flight.entered && !a->flight.room && !pilot[0].peer.id && !b->flight.mode);
    /* A pilot already in garage doesn't need to run Continue twice.
       The other may enter only from a new positive garage observation. */
    uint64_t ticket = a->ticket;
    a->title = false;
    OK(tl_auto_pair(a, true, false));
    OK(tl_choose(b, &b->shelf.selected, false));
    lib_turns(160);
    OK(tl_agreed(&a->flight, pilot[0].flow.room) && !b->flight.issued && !a->flight.job.ticket);
    pilot[0].mission = 9001;
    wait_entered(300);
    OK(a->ticket == ticket && !a->flight.job.ticket && b->flight.issued);
    disconnect_both();
    /* Two independent loads, followed by a private garage rendezvous.
       A pilot can stay in the garage for some time before the other
       selects Continue. No second title activation on either PC. */
    a->title = b->title = true;
    garage_confirmed[0] = garage_confirmed[1] = true;
    OK(tl_choose(a, &a->shelf.selected, false));
    lib_turns(120);
    OK(a->flight.solo && a->flight.entered && !pilot[0].peer.id);
    a->title = false;
    /* The garage list can mount without a story-menu observation and
       disappear before the slot reply arrives. */
    OK(!tl_auto_pair(a, tl_garage_visible(a, true, false), false));
    a->garage_menu = true;
    OK(!tl_garage_visible(a, false, false) && tl_garage_visible(a, true, false));
    a->place = TL_AT_GARAGE;
    a->garage_menu = false;
    OK(tl_auto_pair(a, tl_garage_visible(a, true, false), false));
    lib_turns(120);
    uint64_t nonce = a->flight.hello.nonce;
    OK(nonce && !tl_auto_pair(a, true, false) && nonce == a->flight.hello.nonce);
    OK(!tl_crew_present(&a->flight, pilot[0].flow.room));
    OK(tl_choose(b, &b->shelf.selected, true));
    lib_turns(120);
    OK(b->flight.solo && b->flight.entered && !pilot[1].peer.id);
    uint64_t left = a->ticket, right = b->ticket;
    b->title = false;
    b->flight.detached = true;
    OK(!tl_auto_pair(b, true, false));
    b->flight.detached = false;
    b->garage_menu = true;
    /* Local renames don't change either the peer or the campaign. */
    memcpy(b->flight.card.name, (char[TL_NAME]){"LOCAL NAME"}, TL_NAME);
    OK(tl_auto_pair(b, tl_garage_visible(b, true, false), false) && b->flight.as_lead);
    pilot[0].mission = pilot[1].mission = AC6_GARAGE_MISSION;
    lib_turns(260);
    OK(tl_crew_present(&a->flight, pilot[0].flow.room)
       && tl_crew_present(&b->flight, pilot[1].flow.room));
    OK(!pilot[0].flow.host && pilot[1].flow.host);
    OK(!strcmp(b->flight.mine.name, "LOCAL NAME") && !strcmp(a->flight.theirs.name, "CAMPAIGN"));
    OK(a->ticket == left && b->ticket == right && !a->flight.job.ticket && !b->flight.job.ticket);
    OK(!tl_auto_pair(a, true, true) && !tl_auto_pair(b, true, true));
    disconnect_both();
    a->title = b->title = true;
    OK(tl_choose(a, &a->shelf.selected, false));
    a->flight.mine.recover = 1;
    lib_turns(60);
    OK(!a->flight.solo && !a->flight.issued && !a->flight.job.ticket);
    disconnect_both();
    fprintf(stderr, "Paired catalog: three same-name campaigns, one-sided switch, held vote, "
                    "roles, garage return and bilateral recovery hold.\n");
    return 0;
}
