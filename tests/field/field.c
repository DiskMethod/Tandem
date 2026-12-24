/* Two consecutive calls through the exact field adapter on a private,
   synthetic asset list and authored Access descriptors. No online
   connection, inventory, real player or external file. */
#include "field/field.c"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x)                                             \
    do {                                                     \
        if (!(x)) {                                          \
            fprintf(stderr, "field:%d: %s\n", __LINE__, #x); \
            exit(1);                                         \
        }                                                    \
    } while (0)

enum {
    HOME = 0x10000,
    GUEST = 0x19000,
    MANAGER = 0x1b000,
    SESSION = 0x26000,
    MAP = 0x27000,
    STORE = 0x28000,
    TREASURE = 0x29000,
    PROFILE = 0x30000,
    BAG = PROFILE + 0x600,
    MOD = 0x31000,
    HOLDER = 0x32000,
    BUCKET = 0x33000,
    LINKS = 0x36000,
    FLAT = 0x37000,
    MORE = 0x38000,
    BASE = 0x20000000,
    PROFILES = 0x39000,
    CELLS = 0x39100,
    HEAD = 0x39200,
    DECK = 0x39300,
    CELL = 0x39400,
    TABLE = 0x39800,
    ENTRY = 0x39900,
    LIST = 0x39a00,
    BODY = 0x39b00,
    DESC = 0x3a000,
    SECOND = 0x3b000
};

static uint8_t mem[0x40000];
static unsigned clock_ms = 1700, claimed, sent;
static int visible;
static Event last;
static bool approved = true;
static const Container *spec;
static bool failed, full, wrong, stale_ticket;
static unsigned status, missing;
static TandemState snap = {.gate = GATE_INACTIVE};
static TandemIdentity self = {.actor = HOME, .manager = MANAGER, .world = MAP};
static CandidateIdentity guest = {.actor = GUEST, .handle = 72};
static GuestSeat pin = {
    .local_handle = 66, .session = SESSION, .primary = PROFILE, .owner = PROFILES};

static bool rd(uintptr_t addr, void *out, size_t n) {
    if (addr >= BASE && n == 8) {
        uintptr_t x = addr == BASE + TC_ITEMS           ? STORE
                      : addr == BASE + AC6_CHARS_RVA    ? MANAGER
                      : addr == BASE + AC6_SESSION_RVA  ? SESSION
                      : addr == BASE + AC6_WORLD_RVA    ? MAP
                      : addr == BASE + AC6_PROFILES_RVA ? PROFILES
                      : addr == BASE + G_CELLS          ? CELLS
                                                        : 0;
        if (!x)
            return false;
        memcpy(out, &x, 8);
        return true;
    }
    if (addr + n > sizeof(mem))
        return false;
    memcpy(out, mem + addr, n);
    return true;
}

static void put(uintptr_t p, uint64_t value, unsigned n) {
    CHECK(p + n <= sizeof(mem));
    memcpy(mem + p, &value, n);
}

uint64_t campaign_millis(void) {
    return clock_ms;
}

bool story_approved(const Campaign *c) {
    (void)c;
    return approved;
}

static unsigned page;
static bool hard_pause;

bool story_paused(void) {
    return hard_pause || page;
}

unsigned story_archive_window(const Campaign *c) {
    (void)c;
    return hard_pause ? 0 : page;
}

static bool shutter;

bool story_shutter_wait(const Campaign *c, unsigned actor, unsigned place) {
    return shutter && c->mission == 4020 && actor == 701 && place == 99800003;
}

uint32_t story_supply_used(const Campaign *c) {
    (void)c;
    return 0;
}

void story_talk_handler(StoryTalkHandler f) {
    (void)f;
}

void story_button_probe(StoryButtonHandler f) {
    (void)f;
}

void story_button_handler(StoryButtonHandler f) {
    (void)f;
}

bool player_linked(void) {
    return true;
}

int tandem_flag(uintptr_t image, TandemRead read, uint32_t flag) {
    CHECK(image == BASE && read == rd);
    return spec && flag == spec->flag ? visible : 0;
}

static bool send_note(uint16_t type, const void *m, size_t n, bool reliable) {
    CHECK(type == TC_FIELD && n == sizeof(last) && reliable);
    memcpy(&last, m, n);
    sent++;
    return true;
}

static unsigned peer_ends;

static void log_msg(const char *name, int64_t a, int64_t b, int64_t d) {
    (void)a;
    (void)b;
    (void)d;
    CHECK(*name);
    if (!strcmp(name, "field.pickup-gap"))
        ++missing;
    if (!strcmp(name, "field.peer-end"))
        ++peer_ends;
}

static void show(const char *text, unsigned t) {
    CHECK(t && *text);
}

static Campaign scene = {.image = BASE,
                         .read = rd,
                         .state = &snap,
                         .self = &self,
                         .pin = &pin,
                         .guest = &guest,
                         .host = true,
                         .room = 22,
                         .epoch = 44,
                         .peer_epoch = 55,
                         .scene = 0x01010a00,
                         .peer_scene = 0x01010a00,
                         .mission = 2010,
                         .peer_mission = 2010,
                         .engine = true,
                         .world = true,
                         .synced = true,
                         .linked = true,
                         .send = send_note,
                         .notice = show,
                         .report = log_msg};

static void advance(void) {
    clock_ms += 72;
    scene.now = clock_ms;
    field_tick(&scene);
}

static bool display(float *out, const float *in, const uint32_t *cell) {
    CHECK(*cell == scene.scene);
    memcpy(out, in, 12);
    return true;
}

static uintptr_t resolve(uintptr_t p, uint32_t id) {
    CHECK(p == STORE && (id == 34 || id == 35));
    uintptr_t node = 0;
    memcpy(&node, mem + STORE + (id == 35 ? 0x30 : 0x40), 8);
    return node;
}

static uintptr_t *asset(uintptr_t *pair, const uint32_t *key) {
    CHECK(key[0] == spec->subject && !key[1] && key[2] == 65535);
    pair[spec->flag % 2] = wrong ? BODY + 8 : BODY;
    return pair;
}

static void amount(unsigned n) {
    put(BUCKET + 2 * (spec->key % STOCK_BUCKETS), n ? 3 : 65535, 2);
    put(LINKS + 24, spec->key, 4);
    put(LINKS + 28, 0, 4);
    put(FLAT, spec->key, 4);
    put(FLAT + 8, n, 4);
}

static int32_t capacity(const uint32_t *key, int32_t n, int32_t *accepted) {
    CHECK(*key == spec->key && n == 1);
    ++status;
    if (stale_ticket)
        put(TREASURE + 0x38, 0, 8);
    *accepted = full ? 0 : 1;
    return full ? -2 : 0;
}

static void collect(uintptr_t p, uint32_t id) {
    CHECK(p == STORE && (id == 34 || id == 35) && !claimed && !visible && !full && !wrong
          && !stale_ticket);
    ++claimed;
    visible = 1;
    if (!failed)
        amount(1);
    put(STORE + 0x40, 0, 8);
    put(STORE + 0x30, 0, 8);
}

static bool wire(Event m) {
    const TcHead h = {.bytes = sizeof(m),
                      .kind = TC_FIELD,
                      .epoch = scene.peer_epoch,
                      .mission = scene.mission,
                      .scene = scene.scene,
                      .reliable = true};
    return field_receive(&scene, &h, &m);
}

static void gear(void) {
    put(HOME, BASE + AC6_PLAYER_TYPE, 8);
    put(HOME + 0x320, MOD, 8);
    put(HOME + 0x4700, PROFILE, 8);
    put(MOD + 0x240, HOLDER, 8);
    put(HOLDER + 8, HOME, 8);
    put(BAG + 8, 5, 4);
    put(BAG + 0x1c, 2, 4);
    put(BAG + 0x70, 4, 4);
    put(BAG + 0x40, FLAT, 8);
    put(BAG + 0x30, MORE, 8);
    put(BAG + 0x50, BUCKET, 8);
    put(BAG + 0x60, LINKS, 8);
    uintptr_t bucket = BUCKET + 2 * (REPAIR_KEY % STOCK_BUCKETS);
    put(bucket, 0xffff, 2);
    CHECK(repair_indicator(&scene) == 1);
    put(bucket, 1, 2);
    put(LINKS + 8, REPAIR_KEY + STOCK_BUCKETS, 4);
    put(LINKS + 12, 3 << 12, 4);
    put(LINKS + 16, REPAIR_KEY, 4);
    for (unsigned i = 0; i < 5; i++) {
        uintptr_t loc = i < 2 ? FLAT + i * 16 : MORE + (i - 2) * 16;
        put(LINKS + 20, i, 4);
        put(loc, REPAIR_KEY, 4);
        for (unsigned n = 0; n < 4; n++) {
            put(loc + 8, n, 4);
            CHECK(repair_indicator(&scene) == n + 1);
        }
        put(loc + 8, 101, 4);
        CHECK(!repair_indicator(&scene));
    }
    put(LINKS + 12, 2 << 12, 4);
    CHECK(!repair_indicator(&scene));
}

static Event box(const FieldMap *a, unsigned i) {
    CHECK(a && i < a->caches);
    ++scene.epoch;
    scene.mission = scene.peer_mission = a->mission;
    scene.scene = scene.peer_scene = 0x01000000u | (a->map / 100) << 16 | (a->map % 100) << 8;
    spec = &boxes[a->box + i];
    visible = 0;
    claimed = status = missing = sent = 0;
    full = failed = wrong = stale_ticket = false;
    scene.peer_xyz[0] = 4000;
    memset(mem + BUCKET, 255, STOCK_BUCKETS * 2);
    amount(0);
    put(PROFILES + 8, PROFILE, 8);
    put(CELLS + 0x20, HEAD, 8);
    put(HEAD + 8, DECK, 8);
    put(DECK + 0x20, spec->cell, 4);
    put(DECK + 0x28, CELL, 8);
    put(CELL, spec->cell, 4);
    put(CELL + 8, 0x3c000, 8);
    put(CELL + 0x1a0, 1, 1);
    put(CELL + 0x158, TABLE, 8);
    put(TABLE + 8, ENTRY, 8);
    put(ENTRY + 32, spec->subject, 4);
    put(ENTRY + 40, 65535, 2);
    uint64_t handle = ((uint64_t)spec->cell << 32) | 0x60000002;
    put(ENTRY + 48, handle, 8);
    put(CELL + 0x1e8, LIST, 8);
    put(CELL + 0x1f0, LIST + 24, 8);
    put(LIST + 16, BODY, 8);
    put(BODY + 8, handle, 8);
    put(BODY + 16, CELL, 8);
    put(BODY + 24, DESC, 8);
    put(BODY + 32, spec->model, 4);
    put(STORE + 0x40, TREASURE, 8);
    put(TREASURE, 0, 8);
    put(TREASURE + 0x20, 34, 4);
    put(TREASURE + 0x30, spec->flag, 4);
    put(TREASURE + 0x38, handle, 8);
    put(TREASURE + 0x40, scene.scene, 4);
    put(TREASURE + 0x58, 0x40, 4);
    put(TREASURE + 0x5c, spec->button, 4);
    put(TREASURE + 0x64, 90, 4); /* attachment, not the interaction */
    put(TREASURE + 0x68, 1, 4);
    put(TREASURE + 0x6c, spec->key, 4);
    put(TREASURE + 0x70, 1, 4);
    return (Event){.book = FIELD_CATALOG,
                   .task = a->mission,
                   .seq = 1,
                   .op = OPENED,
                   .to = scene.epoch,
                   .index = (uint8_t)i,
                   .ttl = PICKUP_MS};
}

static void repeat(unsigned count) {
    while (count--)
        advance();
}

static void all_collectibles(void) {
    bool seen[sizeof boxes / sizeof *boxes] = {0};
    unsigned logs = 0, parts_count = 0;
    for (unsigned i = 0; i < sizeof fields / sizeof *fields; i++)
        for (unsigned j = 0; j < fields[i].caches; j++) {
            unsigned k = fields[i].box + j;
            Event m = box(fields + i, j);
            if (!seen[k]) {
                seen[k] = true;
                if (spec->key >> 28 == 4)
                    ++logs;
                else
                    ++parts_count;
            }
            advance();
            CHECK(wire(m));
            advance();
            CHECK(claimed == 1 && !sent && !field_pickups(&scene));
            advance();
            CHECK(sent == 1 && last.op == RECEIVED && last.index == j
                  && field_pickups(&scene) == 1);
            CHECK(wire(m));
            advance();
            CHECK(sent == 1 && claimed == 1);
            ++m.seq;
            CHECK(wire(m));
            advance();
            CHECK(sent == 2 && claimed == 1 && last.op == RECEIVED);
        }
    CHECK(logs == 25 && parts_count == 19);
    printf("PASS %u archive and %u part tickets, every mapped mission variant, no duplicate on "
           "replay.\n",
           logs, parts_count);
}

static void delivery(void) {
    const FieldMap *a = area_for(4020);
    Event m = box(a, 2);
    CHECK(spec->key >> 28 == 4);
    advance();
    visible = 1;
    advance();
    CHECK(!sent && !field_pickups(&scene));
    amount(1);
    advance();
    CHECK(sent == 1 && last.op == OPENED && last.index == 2);
    repeat(12);
    CHECK(sent == 2 && last.op == OPENED && last.seq == 2 && last.ttl < PICKUP_MS);
    m.op = RECEIVED;
    CHECK(!wire(m));
    m.ttl = 0;
    CHECK(wire(m));
    repeat(24);
    CHECK(sent == 2 && !claimed);
    m = box(a, 2);
    advance();
    visible = 1;
    amount(1);
    repeat(340);
    CHECK(sent == 7 && missing == 1 && !claimed);
    m = box(a, 2);
    advance();
    CHECK(wire(m));
    failed = true;
    advance();
    repeat(34);
    CHECK(claimed == 1 && !sent && missing == 1 && !field_pickups(&scene));
    ++m.seq;
    CHECK(wire(m));
    repeat(4);
    CHECK(claimed == 1 && !sent);
    m = box(a, 2);
    visible = 1;
    amount(1);
    advance();
    CHECK(wire(m));
    advance();
    CHECK(!claimed && sent == 1 && last.op == RECEIVED && !field_pickups(&scene));
    m = box(a, 2);
    amount(1);
    advance();
    CHECK(wire(m));
    advance();
    CHECK(!claimed && !sent && !status);
    m = box(a, 2);
    advance();
    CHECK(wire(m));
    full = true;
    advance();
    CHECK(!claimed && status == 1);
    full = false;
    wrong = true;
    advance();
    CHECK(!claimed && status == 1);
    wrong = false;
    stale_ticket = true;
    advance();
    CHECK(!claimed && status == 2);
    m = box(a, 2);
    advance();
    CHECK(wire(m));
    put(PROFILES + 8, PROFILE + 8, 8);
    advance();
    CHECK(!claimed && !status);
    put(PROFILES + 8, PROFILE, 8);
    put(BODY + 32, spec->model + 1, 4);
    advance();
    CHECK(!claimed);
    put(BODY + 32, spec->model, 4);
    memcpy(mem + SECOND, mem + TREASURE, 0x100);
    put(TREASURE, SECOND, 8);
    advance();
    CHECK(!claimed && !status);
    put(TREASURE, 0, 8);
    advance();
    CHECK(claimed == 1 && status == 1);
    m = box(a, 2);
    advance();
    CHECK(wire(m));
    scene.peer_down = true;
    repeat(130);
    ++m.seq;
    CHECK(wire(m));
    repeat(70);
    scene.peer_down = false;
    advance();
    CHECK(!claimed && !status);
    puts("PASS eligibility, full/changed/duplicate, both ownership asymmetries, acknowledgement, "
         "timeout, no flag-only award.");
}

#include "tests/field/placed.inc"

static void controllers(void) {
    unsigned count = 0;
    bool tested[sizeof points / sizeof *points] = {0};
    put(STORE + 0x40, 0, 8);
    spec = NULL;
    for (unsigned i = 0; i < sizeof fields / sizeof *fields; i++)
        for (unsigned j = 0; j < fields[i].n; j++) {
            const FieldMap *a = fields + i;
            const AccessPoint *point = points + a->first + j;
            unsigned index = a->first + j;
            if (!tested[index]) {
                tested[index] = true;
                ++count;
            }
            scene.scene = scene.peer_scene =
                0x01000000u | (a->map / 100) << 16 | (a->map % 100) << 8;
            scene.mission = scene.peer_mission = a->mission;
            ++scene.epoch;
            sent = 0;
            advance();
            StoryTalkCall call = {.handle = 0x10000001,
                                  .entity = point->entity,
                                  .script = 510,
                                  .query = 1,
                                  .model = td_access_owners[index].model,
                                  .map = scene.scene,
                                  .placement = point->placement,
                                  .code = 325};
            CHECK(access_owner_known(a->map, point->entity, point->placement, call.model));
            CHECK(!access_owner_known(a->map, point->entity, point->placement, call.model + 1));
            CHECK(match(&call, atomic_load(&input.frame)) == (int)j);
            ++call.model;
            CHECK(match(&call, atomic_load(&input.frame)) < 0);
            --call.model;
            Event m = {.book = FIELD_CATALOG,
                       .task = a->mission,
                       .seq = 1,
                       .script = 510,
                       .index = (uint8_t)j,
                       .op = INTERACT,
                       .to = scene.epoch,
                       .ttl = ACCESS_MS};
            approved = false;
            CHECK(wire(m));
            advance();
            approved = true;
            advance();
            CHECK(!has_action(&call));
            ++m.seq;
            m.ttl = 5000;
            CHECK(wire(m) && has_action(&call));
            CHECK(accept_action(&call) && !accept_action(&call));
            advance();
            CHECK(sent == 1 && last.op == ACCESS_ACK && last.index == j);
            ++m.seq;
            CHECK(wire(m) && !accept_action(&call));
            advance();
            CHECK(sent == 2 && last.op == ACCESS_ACK && last.index == j);
            ++m.seq;
            m.script = 515;
            CHECK(wire(m));
            call.script = 515;
            CHECK(accept_action(&call));
            ++m.seq;
            m.script = 510;
            CHECK(wire(m));
            call.script = 510;
            CHECK(!has_action(&call));
        }
    CHECK(count == 92);
    puts("PASS 92 Access identities: dropped first notice, admitted once, repeated receipt, "
         "superseded input.");
}

static void controller_finish(void) {
    const FieldMap *a = area_for(5010);
    bool saved = scene.host;
    for (unsigned n = 0; n < 4; n++) {
        unsigned j = n / 2;
        CHECK(a && a->n > j);
        const AccessPoint *pt = points + a->first + j;
        scene.host = !!(n & 1);
        scene.scene = scene.peer_scene = 0x01045000;
        scene.mission = scene.peer_mission = a->mission;
        ++scene.epoch;
        sent = 0;
        advance();
        StoryTalkCall call = {.handle = 0x10000001,
                              .entity = pt->entity,
                              .script = j ? 515 : 510,
                              .query = 1,
                              .model = td_access_owners[a->first + j].model,
                              .map = scene.scene,
                              .placement = pt->placement,
                              .code = 325};
        Event m = {.book = FIELD_CATALOG,
                   .task = 5010,
                   .seq = 1,
                   .script = call.script,
                   .index = (uint8_t)j,
                   .op = INTERACT,
                   .to = scene.epoch,
                   .ttl = ACCESS_MS};
        CHECK(wire(m) && accept_action(&call));
        advance();
        CHECK(sent == 1 && last.op == ACCESS_ACK && !mission.done[j]);
        call.query = 0;
        call.code = 249;
        observe_action(&call);
        call.code = 251;
        observe_action(&call);
        advance();
        CHECK(sent == 1 && !mission.done[j]);
        call.query = 1;
        call.code = 332;
        observe_action(&call);
        call.positive = 1;
        ++call.handle;
        observe_action(&call);
        advance();
        CHECK(sent == 1 && !mission.done[j]);
        --call.handle;
        observe_action(&call);
        advance();
        CHECK(sent == 2 && last.op == ACCESS_END && !last.ttl && mission.done[j]);
        observe_action(&call);
        repeat(2);
        CHECK(sent == 2);
        ++scene.epoch;
        sent = peer_ends = 0;
        advance();
        m.op = ACCESS_END;
        m.ttl = 0;
        CHECK(!wire(m));
        m.to = scene.epoch;
        CHECK(wire(m));
        CHECK(!peer_ends); /* no local request */
        call.code = 325;
        observe_action(&call);
        advance();
        CHECK(sent == 1 && last.op == INTERACT);
        ++m.seq;
        m.op = ACCESS_ACK;
        CHECK(wire(m) && !peer_ends && !mission.access[j].confirmed);
        ++m.seq;
        m.op = ACCESS_END;
        m.script = 511;
        CHECK(!wire(m));
        m.script = call.script;
        m.ttl = 10;
        CHECK(!wire(m));
        m.ttl = 0;
        CHECK(wire(m));
        CHECK(wire(m));
        ++m.seq;
        CHECK(wire(m));
        CHECK(peer_ends == 1 && mission.access[j].confirmed && !mission.done[j]);
    }
    scene.host = saved;
    puts("Access: both roles, two slots, ACK vs local result, cancel, reused owner, stale and "
         "duplicate finish.");
}

static void shutter_start(void) {
    const FieldMap *a = area_for(4020);
    const AccessPoint *pt = points + a->first + 1;
    for (unsigned path = 0; path < 3; path++) {
        scene.mission = scene.peer_mission = a->mission;
        scene.scene = scene.peer_scene = 0x01004600u;
        ++scene.epoch;
        sent = 0;
        advance();
        shutter = path != 0;
        StoryTalkCall call = {.handle = 0x10000001,
                              .entity = pt->entity,
                              .script = path == 2 ? 515 : 510,
                              .query = 1,
                              .model = pt->placement / 10000,
                              .map = scene.scene,
                              .placement = pt->placement,
                              .code = 325,
                              .positive = 1};
        observe_action(&call);
        advance();
        if (path == 1) {
            CHECK(!sent && mission.access[1].terminal);
            call.code = 332;
            observe_action(&call);
            repeat(120);
            CHECK(mission.done[1] && !sent); /* one local Talk, no second meter */
        } else
            CHECK(sent == 1 && last.op == INTERACT && !mission.access[1].terminal);
    }
    shutter = false;
    puts("PASS standalone shutter shares completion only; ordinary t510 and t515 still relay.");
}

int main(void) {
    input.enabled = true;
    retail.display = display;
    retail.resolve = resolve;
    retail.collect = collect;
    retail.capacity = capacity;
    geometry_native.resolve = asset;
    put(MANAGER + 0xa5a0, HOME, 8);
    put(HOME + 8, 66, 8);
    put(GUEST + 8, 72, 8);
    gear();
    advance();
    const AccessPoint *p = &points[mission.area->first];
    StoryTalkCall call = {.handle = 22,
                          .entity = p->entity,
                          .script = 510,
                          .model = 9980,
                          .query = 1,
                          .map = 0x01010a00,
                          .placement = p->placement,
                          .code = 325};
    Event m = {.book = FIELD_CATALOG,
               .task = 2010,
               .seq = 1,
               .script = 510,
               .op = INTERACT,
               .to = scene.epoch};
    CHECK(!wire(m));
    m.ttl = ACCESS_MS + 1;
    CHECK(!wire(m));
    m.ttl = ACCESS_MS;
    CHECK(!has_action(&call) && !accept_action(&call));
    m.index = 15;
    CHECK(!wire(m));
    m.index = 0;
    m.to = 43;
    CHECK(!wire(m));
    m.to = 44;
    CHECK(wire(m));
    /* A failed geometry check between probe and admission must not
       spend an interaction. A stale frame must not admit one either. */
    CHECK(has_action(&call));
    advance();
    CHECK(has_action(&call));
    clock_ms += 340;
    CHECK(!accept_action(&call));
    advance();
    CHECK(has_action(&call));
    call.map++;
    call.placement++;
    CHECK(!accept_action(&call));
    call.placement--;
    call.map--;
    call.code = 332;
    CHECK(!accept_action(&call));
    call.code = 325;
    call.entity += 2101100000;
    CHECK(accept_action(&call));
    CHECK(!has_action(&call));
    CHECK(wire(m));
    CHECK(!accept_action(&call));
    call.positive = 1;
    observe_action(&call);
    advance();
    CHECK(sent == 1 && last.op == ACCESS_ACK && !last.ttl);
    ++m.seq;
    CHECK(wire(m));
    advance();
    CHECK(sent == 2 && last.op == ACCESS_ACK);
    call.positive = 0;
    CHECK(!has_action(&call) && !accept_action(&call));
    ++scene.epoch;
    advance();
    m.to = scene.epoch;
    m.ttl = 100;
    CHECK(wire(m) && has_action(&call));
    repeat(2);
    CHECK(!has_action(&call));
    ++m.seq;
    m.ttl = ACCESS_MS;
    CHECK(wire(m));
    CHECK(!has_action(&call));
    call.positive = 1;
    sent = 0;
    scene.epoch++;
    advance();
    observe_action(&call);
    advance();
    CHECK(sent == 1 && last.index == 0 && last.op == INTERACT && last.to == scene.peer_epoch);
    repeat(12);
    CHECK(sent == 2 && last.ttl < ACCESS_MS);
    m.to = scene.epoch;
    m.op = ACCESS_ACK;
    m.ttl = 0;
    CHECK(wire(m));
    repeat(15);
    CHECK(sent == 2);
    approved = false;
    advance();
    CHECK(!accept_action(&call));
    approved = true;
    m = box(area_for(4020), 0);
    scene.peer_xyz[0] = 400000;
    advance();
    CHECK(wire(m));
    advance();
    CHECK(!claimed);
    scene.peer_xyz[0] = 4000;
    put(TREASURE + 0x6c, 1, 4);
    advance();
    CHECK(!claimed);
    put(TREASURE + 0x6c, boxes[0].key, 4);
    put(TREASURE + 0x70, 2, 4);
    advance();
    CHECK(!claimed);
    put(TREASURE + 0x70, 1, 4);
    put(TREASURE + 0x58, 0xc0, 4);
    advance();
    CHECK(!claimed);
    put(TREASURE + 0x58, 0x40, 4);
    put(SESSION + 8, 1, 4);
    advance();
    CHECK(!claimed);
    put(SESSION + 8, 0, 4);
    advance();
    advance();
    CHECK(claimed == 1 && sent == 1 && field_pickups(&scene) == 1);
    CHECK(wire(m));
    advance();
    CHECK(claimed == 1 && sent == 1);
    scene.epoch++;
    put(STORE + 0x40, TREASURE, 8);
    m.to = scene.epoch;
    advance();
    CHECK(wire(m));
    advance();
    CHECK(claimed == 1 && sent == 2 && last.op == RECEIVED);
    visible = 0;
    amount(0);
    scene.epoch++;
    advance();
    visible = 1;
    amount(1);
    advance();
    advance();
    CHECK(sent == 3 && last.op == OPENED && last.index == 0);
    all_collectibles();
    delivery();
    pending_cases();
    lids();
    controllers();
    controller_finish();
    shutter_start();
    printf("PASS inventory spans and collision, authored controller, replay, different owner, "
           "hidden part eligibility, original pickup, no echo, no duplicate\n");
}
