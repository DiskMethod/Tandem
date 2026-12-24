#ifndef TEST_CAMPAIGN_FIXTURE_RADIO_H
#define TEST_CAMPAIGN_FIXTURE_RADIO_H
/* Integration: production packet framing and live story endpoints.
   The unreliable channel reorders, drops and duplicates. The two clocks
   intentionally differ. No real Steam API, account, game, or process. */
#include "network/flow.h"

enum { Q_SIZE = 256 };

typedef struct {
    TcHead header;
    StoryFrame body;
    uint64_t due;
    unsigned to;
} Queued;

static struct {
    TcFlow flow[2];
    Queued queue[Q_SIZE];
    uint64_t reliable[2], ping[2];
    unsigned pilot, rng, drop, delivered, duplicate, blocked;
} line;

static unsigned draw_noise(void) {
    line.rng = 1664525u * line.rng + 1013904223u;
    return line.rng;
}

static void enqueue(Queued packet) {
    for (unsigned i = 0; i < Q_SIZE; i++)
        if (!line.queue[i].due) {
            line.queue[i] = packet;
            return;
        }
    assert(0 && "story queue exhausted");
}

static bool radio_send(uint16_t type, const void *buf, size_t n, bool reliable) {
    unsigned i = line.pilot;
    Campaign *c = &active->c;
    Queued packet = {.to = 1 - i};
    assert((type == STORY_PACKET && n == sizeof(StoryFrame)) || (type == TC_HELLO && !n));
    assert(tc_prepare(&line.flow[i], &packet.header, type, n, reliable, c->epoch, c->mission,
                      c->scene, c->now));
    if (n) {
        memcpy(&packet.body, buf, n);
        assert(frame_valid(&packet.body));
    }
    if ((line.blocked & (1u << i)) || (!reliable && draw_noise() % 100 < 17)) {
        line.drop++;
        return true;
    }
    packet.due = clock_ms + 22 + draw_noise() % 155;
    if (reliable) {
        if (packet.due <= line.reliable[i])
            packet.due = line.reliable[i] + 1;
        line.reliable[i] = packet.due;
    }
    enqueue(packet);
    if (draw_noise() % 13 == 2) {
        packet.due += 65 + draw_noise() % 145;
        enqueue(packet);
        line.duplicate++;
    }
    return true;
}

static void radio_context(Campaign *c, const TcFlow *f) {
    c->room = f->room;
    c->linked = tc_alive(f, c->now);
    c->peer_epoch = f->generation;
    c->peer_mission = f->mission;
    c->peer_scene = f->scene;
}

static void radio_step(unsigned i, unsigned action) {
    select_rig(i);
    line.pilot = i;
    Campaign *c = &active->c;
    c->now = clock_ms + (i ? 76900 : 120);
    callback_clock = c->now;
    c->action = action;
    c->engine = c->world && !atomic_load(&control.waiting) && !atomic_load(&control.opened);
    TcFlow *f = &line.flow[i];
    if (!line.ping[i] || c->now - line.ping[i] >= 400) {
        radio_send(TC_HELLO, NULL, 0, false);
        line.ping[i] = c->now;
    }
    for (unsigned j = 0; j < Q_SIZE; j++) {
        Queued *q = &line.queue[j];
        if (!q->due || q->due > clock_ms || q->to != i)
            continue;
        q->due = 0;
        enum TcResult r = tc_take(f, &q->header, sizeof(TcHead) + q->header.bytes, c->now);
        if (r == TC_CONTENT) {
            radio_context(c, f);
            assert(story_receive(c, q->header.kind, &q->body, q->header.bytes));
            line.delivered++;
        }
    }
    radio_context(c, f);
    story_tick(c);
    manage_menu(memory, IMAGE, (uintptr_t)active->manager, (uintptr_t)active->root, &owned, c->now);
    save_rig();
}

static void travel(unsigned ms, unsigned h, unsigned g) {
    for (unsigned n = 0; n < ms; n += 20) {
        clock_ms += 20;
        radio_step(0, n ? 0 : h);
        radio_step(1, n ? 0 : g);
    }
}

/* Independent clocks, lossy packet path and no assumption that Pause is
   an instantaneous action. An intervening new pause supersedes Back. */

#endif
