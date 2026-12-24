/* Two machines with independent clocks. Nothing leaves this process. */
#include "runtime/markers.h"
#include <assert.h>
#include <stdio.h>

static struct {
    uint32_t id;
    TcHead h;
} note[2][2];

static unsigned side, local, peer, received, late;
static uint64_t lag;

static bool send(uint16_t kind, const void *data, size_t n, bool reliable) {
    assert(n == 4 && reliable && (kind == TC_MARK || kind == TC_MARK_ACK));
    unsigned ack = kind == TC_MARK_ACK;
    note[side][ack].h = (TcHead){.kind = kind, .bytes = 4, .reliable = 1, .host = !side};
    memcpy(&note[side][ack].id, data, 4);
    return true;
}

static void log_event(const char *name, int64_t id, int64_t b, int64_t c) {
    (void)c;
    assert(id > 0);
    if (!strcmp(name, "player.mark"))
        local++;
    else if (!strcmp(name, "partner.mark"))
        peer++;
    else if (!strcmp(name, "mark.received")) {
        received++;
        lag = (uint64_t)b;
    } else {
        assert(!strcmp(name, "mark.unconfirmed"));
        late++;
    }
}

static void notice(const char *v, unsigned ms) {
    assert(*v && ms);
}

int main(void) {
    MarkLog a = {0}, b = {0};
    Campaign x = {.linked = true,
                  .room = 34,
                  .now = 102,
                  .send = send,
                  .report = log_event,
                  .notice = notice};
    Campaign y = x;
    y.now = 980001;
    y.host = true; /* leadership has changed, endpoints haven't */
    mark_now(&a, &x, true);
    side = 1;
    mark_now(&b, &y, false);
    assert(local == 2 && !received && note[0][0].id != note[1][0].id);
    assert(mark_receive(&b, &y, &note[0][0].h, &note[0][0].id));
    side = 0;
    assert(mark_receive(&a, &x, &note[1][0].h, &note[1][0].id) && peer == 2);
    x.now += 92;
    assert(!mark_receive(&a, &x, &note[1][1].h, &note[1][0].id));
    assert(mark_receive(&a, &x, &note[1][1].h, &note[1][1].id) && received == 1 && lag == 92);
    assert(mark_receive(&a, &x, &note[1][1].h, &note[1][1].id) && received == 1);
    y.now += MARK_WINDOW;
    assert(mark_receive(&b, &y, &note[0][1].h, &note[0][1].id) && received == 1);
    mark_tick(&b, &y);
    mark_tick(&b, &y);
    assert(late == 1);
    x.now += 600;
    mark_now(&a, &x, true);
    x.room++;
    assert(mark_receive(&a, &x, &note[1][1].h, &note[0][0].id) && received == 1);
    mark_tick(&a, &x);
    assert(late == 2);
    x.linked = false;
    mark_now(&a, &x, true);
    assert(local == 4 && peer == 2 && received == 1);
    puts("PASS marks: crossed, role transfer, delayed, duplicate, expired, new room and offline");
}
