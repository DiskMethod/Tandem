/* Simulate worker replies in memory. These tests check the game's requests,
   receipt validation and notifications, not whether a save was written. */
#define POINTS_TEST
#include "recovery/bridge.c"
#include <stdlib.h>
#include <stdio.h>

#define REQUIRE(x)                                                          \
    do {                                                                    \
        if (!(x)) {                                                         \
            fprintf(stderr, "paired recovery test %d: %s\n", __LINE__, #x); \
            exit(2);                                                        \
        }                                                                   \
    } while (0)
static unsigned facts = PR_REST | PR_GARAGE | PR_BOOKS;
static PointBook local_book = {.cleared = 7, .available = 8, .cycle = 1};
static PointWire sent;
static unsigned sends;

uint64_t story_point_awards(void) {
    return local_book.cleared & 2;
}

uint64_t story_point_passage(void) {
    return local_book.cleared;
}

static uint16_t local_leg;

uint16_t story_point_leg(void) {
    return local_leg;
}

static bool interframe;

unsigned story_read_point(const Campaign *c, PointBook *out, bool *between) {
    (void)c;
    if (between)
        *between = interframe;
    *out = (facts & PR_GARAGE) ? local_book : (PointBook){0};
    if (interframe)
        return PR_REST;
    return facts;
}

static bool post(uint16_t kind, const void *data, size_t size, bool reliable) {
    REQUIRE(size == sizeof sent && kind == POINT_KIND);
    memcpy(&sent, data, size);
    REQUIRE(reliable == !!(sent.flags & PW_AWAY));
    REQUIRE(point_wire(&sent, sent.room));
    ++sends;
    return true;
}

static void relay_unit(void) {
    const uint64_t owner = 101, peer = owner + 1;
    Campaign c = {.room = 30, .linked = true, .host = true, .now = 1000, .send = post};
    points_sample(&c, owner, peer);
    REQUIRE(c.points && c.points->code == P_WAIT && points.next.serial == 1 && points.dirty
            && points.next.credited == 2);
    PointID a = {{1}}, b = {{2}};
    PointWire p = {
        .magic = POINT_MAGIC, .room = 30, .serial = 5, .echo = 1, .history = {a}, .flags = PW_REST};
    REQUIRE(!points_receive(&c, &p, sizeof p - 1));
    REQUIRE(points_receive(&c, &p, sizeof p) && points.peer.serial == 5);
    p.serial = 3;
    REQUIRE(points_receive(&c, &p, sizeof p) && points.peer.serial == 5);
    p.serial = 6;
    p.echo = 2;
    REQUIRE(!points_receive(&c, &p, sizeof p));
    p.echo = 1;
    p.history[2] = a;
    REQUIRE(!points_receive(&c, &p, sizeof p));
    p.history[2] = b;
    p.room = 29;
    REQUIRE(!points_receive(&c, &p, sizeof p));
    p.room = 30;
    p.flags |= PW_LOCKED;
    REQUIRE(!points_receive(&c, &p, sizeof p));
    p.flags = PW_REST | PW_GARAGE;
    p.book = local_book;
    p.book.cycle = 0;
    REQUIRE(!points_receive(&c, &p, sizeof p));
    p.book.cycle = 10001;
    REQUIRE(!points_receive(&c, &p, sizeof p));
    p.book.cycle = 1;
    p.flags |= PW_DAMAGED;
    REQUIRE(!point_wire(&p, 30));
    p.flags |= PW_CAPTURE;
    REQUIRE(point_wire(&p, 30));
    p.salt = a;
    REQUIRE(!point_wire(&p, 30));
    p.flags = PW_REST | PW_GARAGE | PW_CAPTURE | PW_RECHECK | (1u << PW_PROOF_SHIFT);
    REQUIRE(!point_wire(&p, 30));
    p.salt = (PointID){0};
    REQUIRE(!point_wire(&p, 30));
    p.applied = 13;
    REQUIRE(point_wire(&p, 30));
    p.flags &= ~PW_RECHECK;
    REQUIRE(!point_wire(&p, 30));
    p.partner = 13;
    REQUIRE(!point_wire(&p, 30));
    p.partner = 22;
    REQUIRE(point_wire(&p, 30));
    p.flags |= PW_RECHECK;
    for (unsigned row = 0; row <= 7; row++) {
        p.flags = (p.flags & ~PW_PROOF) | (row << PW_PROOF_SHIFT);
        REQUIRE(point_wire(&p, 30) == (row == 1 || row == 3));
    }
    p.applied = p.partner = 0;
    p.flags &= ~PW_PROOF;
    REQUIRE(point_wire(&p, 30));
    p.flags = PW_REST | PW_GARAGE | PW_CAPTURE | PW_RETRACTED;
    REQUIRE(point_wire(&p, 30));
    unsigned incompatible[] = {PW_LIST,   PW_DAMAGED, PW_STEADY, PW_RECHECK,
                               PW_LOCKED, PW_AWAY,    1u << 14};
    for (unsigned i = 0; i < sizeof incompatible / sizeof *incompatible; i++) {
        p.flags |= incompatible[i];
        REQUIRE(!point_wire(&p, 30));
        p.flags &= ~incompatible[i];
    }
    p.pending = a;
    REQUIRE(!point_wire(&p, 30));
    p.pending = (PointID){0};
    p.flags = PW_REST | PW_GARAGE | PW_RECHECK;
    REQUIRE(!point_wire(&p, 30));
    p.salt = (PointID){0};
    p.flags = PW_REST | PW_GARAGE;
    REQUIRE(points_receive(&c, &p, sizeof p));
    PointResponse mock_reply = {
        .magic = POINT_MAGIC,
        .room = 30,
        .serial = 1,
        .wire = p,
        .code = P_SAFE,
        .ui = {.count = 1, .flags = PV_CHOOSE, .rows = {{.id = a, .count = 3}}}};
    mock_reply.wire.serial = 1;
    REQUIRE(valid_display(&mock_reply));
    mock_reply.ui.count = 7;
    REQUIRE(!valid_display(&mock_reply));
    mock_reply.ui.count = 1;
    for (size_t i = 0; i < sizeof mock_reply.ui.rows[0].when; i++)
        mock_reply.ui.rows[0].when[i] = 'Z';
    REQUIRE(!valid_display(&mock_reply));
    mock_reply.ui.rows[0].when[sizeof mock_reply.ui.rows[0].when - 1] = 0;
    REQUIRE(valid_display(&mock_reply));
    points.reply = mock_reply;
    points.deliver = true;
    c.now += 485;
    points_sample(&c, owner, peer);
    REQUIRE(sends == 1 && c.points->code == P_SAFE && points.next.peer.serial == 6);
    REQUIRE(!points_input(&c, CAMPAIGN_CONFIRM) && !points.command);
    REQUIRE(points_input(&c, CAMPAIGN_RECOVER_FIRST + 1) && !points.command);
    REQUIRE(points_input(&c, CAMPAIGN_RECOVER_FIRST) && points.command
            && point_equal(points.choice, a));
    c.now += 10;
    points_sample(&c, owner, peer);
    REQUIRE(points.next.action == PO_VOTE && point_equal(points.next.target, a));
    /* A lost worker may have received the vote. Don't resend it or
       downgrade this to a skippable missing backup. */
    c.now += 3500;
    points_sample(&c, owner, peer);
    REQUIRE(!points.action && !points.command && !points.next.action && point_empty(points.choice));
    REQUIRE(c.points->code == P_REVIEW_INTERRUPTED && !c.points->ui.flags);
    c.now += 250;
    c.room = 71;
    points_sample(&c, owner, peer + 1);
    REQUIRE(!points.command && !points.next.action && !points.peer.serial
            && c.points->code == P_WAIT);
    c.now += 8000;
    points_sample(&c, owner, peer + 1);
    REQUIRE(c.points->code == P_UNAVAILABLE);
    /* A final old success arriving on first deployment is not the
       launcher's positive acknowledgment that the permit is revoked. */
    points.reply = (PointResponse){
        .magic = POINT_MAGIC,
        .code = P_EXIT,
        .room = 71,
        .serial = points.serial,
        .wire = {.magic = POINT_MAGIC, .room = 71, .serial = points.serial, .flags = PW_REST}};
    points.deliver = true;
    facts = PR_AWAY;
    c.now += 240;
    points_sample(&c, owner, peer + 1);
    REQUIRE(!points.stopped && points.next.flags & PR_AWAY && !points.revoked);
    points.reply = (PointResponse){
        .magic = POINT_MAGIC,
        .code = P_WAIT,
        .room = 71,
        .serial = points.serial,
        .wire = {.magic = POINT_MAGIC, .room = 71, .serial = points.serial, .flags = PW_AWAY}};
    points.deliver = true;
    c.now += 240;
    points_sample(&c, owner, peer + 1);
    REQUIRE(!c.points && points.stopped && points.revoked);
    c.linked = false;
    points_sample(&c, owner, peer + 1);
    REQUIRE(!points.room && !points.deliver && !c.points);
    printf("Point relay: %zu bytes over Steam, %zu/%zu local; stale, corrupt, duplicate and "
           "foreign samples rejected.\n",
           sizeof(PointWire), sizeof(PointRequest), sizeof(PointResponse));
}

static unsigned save_notices;

static void count_save_notice(const char *message, unsigned ms) {
    REQUIRE(strstr(message, "Point saved") && ms == 2400);
    save_notices++;
}

static void notification_unit(void) {
    Campaign c = {.now = 500, .notice = count_save_notice};
    set_room(55, 22, 1, 400);
    points.panel.code = P_SAFE;
    points.panel.ui.count = 1;
    points.panel.ui.flags = PV_CURRENT | PV_PROTECTED;
    points.panel.ui.rows[0].id.b[8] = 1;
    inform(&c);
    REQUIRE(!save_notices);
    for (unsigned j = 0; j < 3; j++) {
        points.panel.code = P_SAVE;
        inform(&c);
        points.panel.code = P_SAFE;
        inform(&c);
        REQUIRE(save_notices == 1);
    }
    points.panel.ui.rows[0].id.b[8] = 2;
    points.panel.code = P_SETTLE;
    inform(&c);
    points.panel.ui.flags = PV_CURRENT;
    points.panel.code = P_SAFE;
    inform(&c);
    REQUIRE(save_notices == 1);
    points.panel.code = P_SETTLE;
    inform(&c);
    points.panel.ui.flags |= PV_PROTECTED;
    points.panel.code = P_SAFE;
    inform(&c);
    REQUIRE(save_notices == 2);
    c.point_advice = true;
    c.now += 342;
    points.panel.code = P_SAVE;
    inform(&c);
    points.panel.ui.rows[0].id.b[8] = 3;
    points.panel.code = P_SAFE;
    inform(&c);
    REQUIRE(save_notices == 2 && points.saved_at == c.now);
    c.now += 400;
    points.panel.code = P_SAVE;
    inform(&c);
    points.panel.code = P_SAFE;
    inform(&c);
    REQUIRE(save_notices == 2 && points.saved_at + 400 == c.now);
    set_room(56, 24, 1, c.now);
    c.mission = -1;
    c.point_advice = false;
    points.panel.code = P_TITLE;
    inform(&c);
    points.panel.ui.count = 1;
    points.panel.ui.flags = PV_CHOOSE;
    points.panel.ui.rows[0].id.b[8] = 5;
    inform(&c);
    c.mission = 9001;
    c.world = true;
    points.panel.code = P_SETTLE;
    inform(&c);
    points.panel.ui.flags = PV_PROTECTED | PV_CURRENT;
    points.panel.code = P_SAFE;
    inform(&c);
    REQUIRE(save_notices == 2 && !points.saved_at);
    puts("Point notice: new and protected only; no title, stale, incomplete or repeated toast.");
}

static void cadence_test(void) {
    for (unsigned role = 0; role < 2; role++) {
        Campaign c = {.linked = true, .room = 99, .host = role, .mission = 9001, .now = 3500};
        set_room(0, 0, 0, c.now);
        facts = PR_REST | PR_GARAGE | PR_BOOKS;
        interframe = true;
        points_sample(&c, 40, 44);
        REQUIRE(points.next.flags == (PR_REST | (role ? PR_HOST : 0)) && !points.next.book.cycle);
        for (unsigned j = 0; j < 72; j++) {
            c.now += 221;
            interframe = false;
            points_sample(&c, 40, 44);
            REQUIRE(points.next.flags == (facts | (role ? PR_HOST : 0))
                    && points.next.book.cycle == 1);
            PointRequest old = points.next;
            uint64_t last = points.tx;
            points.dirty = false;
            interframe = true;
            for (unsigned k = 0; k < 6; k++) {
                c.now += 105;
                points_sample(&c, 40, 44);
                REQUIRE(!points.dirty && last == points.tx
                        && !memcmp(&old, &points.next, sizeof old));
            }
            if (j % 4 == 0) {
                c.now += 370;
                points_sample(&c, 40, 44);
            } else if (j % 4 == 1) {
                local_book.chapter++;
                points_sample(&c, 40, 44);
                local_book.chapter--;
            } else if (j % 4 == 2) {
                interframe = false;
                facts = PR_REST;
                points_sample(&c, 40, 44);
                facts |= PR_GARAGE | PR_BOOKS;
            } else
                continue;
            REQUIRE(points.dirty && (points.next.flags & ~PR_HOST) == PR_REST
                    && !points.next.book.cycle);
        }
        interframe = false;
        c.now += 240;
        points_sample(&c, 40, 44);
        REQUIRE(points.next.flags & PR_BOOKS);
        facts = PR_REST | PR_GARAGE | PR_WRITING;
        c.now++;
        points_sample(&c, 40, 44);
        REQUIRE(points.tx == c.now && (points.next.flags & PR_WRITING)
                && !(points.next.flags & PR_BOOKS));
        set_room(0, 0, 0, c.now);
    }
    puts("Garage polling: 144 two-role gaps, no new echo or serial; expiry, changed journal, "
         "negative frame and writer revoke.");
}

static unsigned local_alerts, peer_alerts;

static void idle_alert(const char *s, unsigned ms) {
    REQUIRE(ms == 6300 && strlen(s) < 121);
    if (strstr(s, "Your backup service"))
        local_alerts++;
    else if (strstr(s, "your wingmate"))
        peer_alerts++;
    else
        REQUIRE(false);
}

static void simulate_worker_reply(Campaign *c, uint32_t status, bool away) {
    points.reply = (PointResponse){.magic = POINT_MAGIC,
                                   .room = c->room,
                                   .serial = points.serial,
                                   .code = status,
                                   .wire = {.room = c->room,
                                            .serial = points.serial,
                                            .magic = POINT_MAGIC,
                                            .flags = away ? PW_AWAY : PW_REST}};
    points.deliver = true;
}

static void idle_unit(void) {
    for (unsigned host = 0; host < 2; host++) {
        Campaign c = {.room = 99 + host,
                      .now = 1000,
                      .send = post,
                      .linked = true,
                      .host = host,
                      .notice = idle_alert};
        local_alerts = peer_alerts = 0;
        facts = PR_REST;
        points_sample(&c, 24, 35);
        simulate_worker_reply(&c, P_TITLE, false);
        c.now += 512;
        points_sample(&c, 24, 35);
        REQUIRE(points.response && points.panel.code == P_TITLE);
        facts = PR_AWAY;
        c.now += 600;
        points_sample(&c, 24, 35);
        simulate_worker_reply(&c, P_WAIT, true);
        c.now += 340;
        points_sample(&c, 24, 35);
        REQUIRE(points.stopped && !c.points);
        /* Simulate a long mission, including an extended pause.
           No writes or warnings are expected during the deployment. */
        uint64_t before = points.serial;
        for (unsigned j = 0; j < 1794; j++) {
            c.now += 1000;
            points_sample(&c, 24, 35);
            REQUIRE(!c.points);
        }
        REQUIRE(before == points.serial && !local_alerts && !peer_alerts);
        facts = PR_REST | PR_GARAGE | PR_BOOKS | PR_LIST;
        points_sample(&c, 24, 35);
        REQUIRE(c.points && c.points->code == P_WAIT);
        simulate_worker_reply(&c, P_EXIT, true);
        c.now += 380;
        points_sample(&c, 24, 35);
        REQUIRE(!points.response); /* the last old away response isn't a return */
        for (unsigned j = 0; j < 5; j++) {
            c.now += 1000;
            points_sample(&c, 24, 35);
            REQUIRE(c.points->code == P_WAIT);
        }
        for (unsigned j = 0; j < 20; j++) {
            c.now += 1000;
            points_sample(&c, 24, 35);
            REQUIRE(c.points->code == P_LOCAL_QUIET && !c.points->ui.flags);
        }
        REQUIRE(local_alerts == 1 && !peer_alerts);
        simulate_worker_reply(&c, P_LOCAL_QUIET, false);
        REQUIRE(!valid_display(&points.reply));
        simulate_worker_reply(&c, P_PEER_QUIET, false);
        REQUIRE(!valid_display(&points.reply));
        for (unsigned j = 0; j < 24; j++) {
            simulate_worker_reply(&c, P_WAIT, false);
            c.now += 580;
            points_sample(&c, 24, 35);
        }
        REQUIRE(local_alerts == 1 && peer_alerts == 1 && c.points->code == P_PEER_QUIET);
        PointWire w = {.room = c.room, .serial = 119, .flags = PW_REST, .magic = POINT_MAGIC};
        REQUIRE(points_receive(&c, &w, sizeof w));
        simulate_worker_reply(&c, P_TITLE, false);
        c.now += 580;
        points_sample(&c, 24, 35);
        REQUIRE(c.points->code == P_TITLE && !points.missing_peer);
        /* Outside a shared list, the other pilot may simply be busy. */
        facts = PR_REST;
        for (unsigned j = 0; j < 24; j++) {
            simulate_worker_reply(&c, P_WAIT, false);
            c.now += 580;
            points_sample(&c, 24, 35);
        }
        REQUIRE(local_alerts == 1 && peer_alerts == 1 && c.points->code == P_WAIT);
    }
    puts("Recovery: 1794 s intentional idle, stale away reply, missing local vs peer launcher, "
         "both roles, fresh response and no repeated notices.");
}

static void interrupted_review(void) {
    /* Unlike a simple outage, losing contact partway through a recovery
       cannot turn the last refusal into permission to play without a backup. */
    const unsigned blocked[] = {P_DAMAGED, P_DIFFER, P_RECHECK, P_LOCK, P_EXIT, P_BAD_COPY};
    facts = PR_REST | PR_GARAGE | PR_BOOKS | PR_LIST;
    for (unsigned i = 0; i < sizeof blocked / sizeof *blocked; i++) {
        Campaign c = {.room = 700 + i, .now = 1000, .linked = true, .host = i % 2};
        points_sample(&c, 24, 35);
        simulate_worker_reply(&c, blocked[i], false);
        c.now += 400;
        points_sample(&c, 24, 35);
        REQUIRE(c.points->code == blocked[i]);
        simulate_worker_reply(&c, P_TITLE, false);
        PointResponse delayed = points.reply;
        points.deliver = false;
        c.now += 3400;
        points_sample(&c, 24, 35);
        REQUIRE(point_blocks_sortie(c.points->code) && !c.points->ui.flags);
        c.now += 4000;
        points.reply = delayed;
        points.deliver = true;
        points_sample(&c, 24, 35);
        REQUIRE(c.points->code == P_REVIEW_INTERRUPTED && !c.points->ui.count);
        simulate_worker_reply(&c, P_REVIEW_INTERRUPTED, false);
        REQUIRE(!valid_display(&points.reply));
        simulate_worker_reply(&c, P_WAIT, false);
        c.now += 450;
        points_sample(&c, 24, 35);
        REQUIRE(point_blocks_sortie(c.points->code));
        /* A fresh, selectable point can be used to resolve the problem.
           Its mere presence is not permission to launch a mission. */
        simulate_worker_reply(&c, P_TITLE, false);
        points.reply.wire.history[0] = (PointID){{42}};
        points.reply.ui = (PointDisplay){
            .flags = PV_CHOOSE | PV_CURRENT, .count = 1, .rows = {{.id = {{42}}, .count = 1}}};
        c.now += 450;
        points_sample(&c, 24, 35);
        REQUIRE(point_blocks_sortie(c.points->code) && c.points->ui.flags == PV_CHOOSE
                && c.points->ui.count == 1);
        simulate_worker_reply(&c, P_LOADED, false);
        c.now += 450;
        points_sample(&c, 24, 35);
        REQUIRE(c.points->code == P_LOADED);
    }
}

static void sortie_proof_test(void) {
    for (unsigned role = 0; role < 2; role++) {
        Campaign c = {.room = 89,
                      .host = role,
                      .linked = true,
                      .mission = 9001,
                      .epoch = 23,
                      .peer_epoch = 15,
                      .now = 18000};
        facts = PR_REST | PR_GARAGE | PR_BOOKS | PR_LIST;
        interframe = false;
        points = (PointRelay){0};
        set_room(89, 11, 23, c.now);
        points_sample(&c, 11, 23);
        const PointID a = {{1, 2, 3, 4, 5}}, b = {{1, 2, 3, 4, 6}}, x = {{10}};
        const PointWire proof = {.room = c.room,
                                 .magic = POINT_MAGIC,
                                 .serial = 2,
                                 .echo = 1,
                                 .flags = PW_CAPTURE | PW_REST | PW_GARAGE | PW_LIST | PW_STEADY,
                                 .book = local_book,
                                 .history = {a, b}};
        REQUIRE(points_receive(&c, &proof, sizeof proof));
        c.now += 500;
        points_sample(&c, 11, 23);
        points.reply =
            (PointResponse){.magic = POINT_MAGIC,
                            .room = c.room,
                            .serial = 2,
                            .wire = proof,
                            .code = P_SAFE,
                            .ui = {.flags = PV_CURRENT | PV_PROTECTED,
                                   .count = 2,
                                   .listed = 1,
                                   .rows = {{.id = a, .count = 3}, {.id = b, .count = 3}}}};
        points.reply.wire.echo = 2;
        points.deliver = true;
        c.now += 10;
        points_sample(&c, 11, 23);
        REQUIRE(points_ready(&c, &local_book, true));
        PointRelay original = points;
        const Campaign current = c;
        for (unsigned trial = 0; trial < 24; trial++) {
            c = current;
            points = original;
            switch (trial) {
                case 0:
                    c.room++;
                    break;
                case 1:
                    c.peer_epoch++;
                    break;
                case 2:
                    c.epoch++;
                    break;
                case 3:
                    c.linked = false;
                    break;
                case 4:
                    c.host = !c.host;
                    break;
                case 5:
                    points.response = c.now - 2000;
                    break;
                case 6:
                    points.rx = c.now - 2000;
                    break;
                case 7:
                    points.peer.echo = 0;
                    break;
                case 8:
                    points.peer.flags &= ~PW_STEADY;
                    break;
                case 9:
                    points.local.flags &= ~PW_STEADY;
                    break;
                case 10:
                    points.peer.book.cleared ^= 3;
                    break;
                case 11:
                    points.local.book.available ^= 32;
                    break;
                case 12:
                    points.panel.code = P_SAVE;
                    break;
                case 13:
                    points.panel.ui.flags &= ~PV_PROTECTED;
                    break;
                case 14:
                    points.panel.ui.rows[0].id = b;
                    break;
                case 15:
                    points.peer.history[0] = b;
                    points.peer.history[1] = a;
                    break;
                case 16:
                    points.local.history[0] = b;
                    points.local.history[1] = a;
                    break;
                case 17:
                    points.peer.history[0] = x;
                    break;
                case 18:
                    points.peer.flags &= ~PW_LIST;
                    break;
                case 19:
                    points.panel.ui.listed = 2;
                    break;
                case 20:
                    points.action = PO_VOTE;
                    break;
                case 21:
                    points.first_book = 3;
                    break;
                case 22:
                    points.panel.code = P_DAMAGED;
                    break;
                case 23:
                    points.panel.ui.flags &= ~PV_CURRENT;
                    break;
            }
            REQUIRE(!points_ready(&c, &local_book, true));
        }
        c = current;
        points = original;
        points.peer.history[0] = x;
        points.peer.history[1] = a;
        REQUIRE(points_ready(&c, &local_book, true)); /* different local slots */
        points.peer.flags &= ~PW_LIST;
        REQUIRE(points_ready(&c, &local_book, false) && !points_ready(&c, &local_book, true));
        points = original;
        facts = PR_REST | PR_GARAGE | PR_WRITING;
        c.now += 10;
        points_sample(&c, 11, 23);
        REQUIRE(!points_ready(&c, &local_book, true));
        facts = PR_REST | PR_GARAGE | PR_BOOKS | PR_LIST;
        c.now += 15;
        points_sample(&c, 11, 23);
        REQUIRE(!points_ready(&c, &local_book, true) && points.first_book > original.accepted);
    }
    puts("Departure proof: both roles, ordered shared history, 48 stale or mismatched receipts "
         "rejected, writer resets evidence.");
}

static void passage_edge_test(void) {
    PointBook old = local_book;
    for (unsigned role = 0; role < 2; role++) {
        Campaign c = {.linked = true, .room = 101, .host = role, .mission = 4030, .now = 3000};
        set_room(0, 0, 0, c.now);
        facts = PR_AWAY;
        interframe = false;
        local_leg = 0;
        points_sample(&c, 40, 44);
        REQUIRE(!points.next.leg && !points.next.credited);
        c.now += 3000;
        points_sample(&c, 40, 44);
        REQUIRE(points.stopped);
        local_leg = 4200;
        c.mission = 4200;
        c.now += 50;
        points.dirty = false;
        points_sample(&c, 40, 44);
        REQUIRE(!points.stopped && points.dirty && points.next.leg == 4200 && !points.next.credited
                && !points.next.book.cycle && !points.next.action);
        c.now += 3000;
        points_sample(&c, 40, 44);
        REQUIRE(points.stopped);
        c.now += 1000;
        points.dirty = false;
        points_sample(&c, 40, 44);
        REQUIRE(points.stopped && !points.dirty);
        local_leg = 0;
        local_book.cleared = td_progress_bit(4030) | td_progress_bit(4200);
        facts = PR_REST | PR_GARAGE | PR_BOOKS | PR_AFTER_CLEAR | PR_CHAIN;
        c.mission = 9001;
        c.now += 80;
        points_sample(&c, 40, 44);
        REQUIRE(!points.stopped && points.dirty && !points.next.leg && !points.next.action
                && points.next.credited == local_book.cleared && !(points.next.flags & PR_LIST));
    }
    local_book = old;
    puts("Recovery: one handoff wake, no in-mission capture; exact itinerary on passive return.");
}

int main(void) {
    relay_unit();
    notification_unit();
    idle_unit();
    interrupted_review();
    cadence_test();
    sortie_proof_test();
    passage_edge_test();
    return 0;
}
