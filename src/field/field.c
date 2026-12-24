/* Companion actions share authored inputs, not arbitrary item/flag writes.
   The other pilot can only name a local, active controller in this sortie.
   Explicit ESD buttons are resolved in the original interaction callback.
   A container has to be present and offer the same single item on both
   screens. Its ordinary pickup path owns inventory, prompts and credit. */
#include "field/field.h"
#include "field/access.h"
#include "campaign/campaign.h"
#include "pilot/pilot.h"
#include "pilot/combat/stock.h"
#include <stdatomic.h>
#include <math.h>
#include <string.h>
extern uint64_t campaign_millis(void);
#include "field/geometry_reader.h"

typedef struct {
    uint32_t placement, entity;
} AccessPoint;

typedef struct {
    uint32_t flag, key, button, subject, cell, model;
} Container;

typedef struct {
    uint16_t mission, map;
    uint8_t first, n, box, caches;
} FieldMap;

#include "content/tables/field/catalog.inc"
_Static_assert(sizeof(points) / sizeof(*points) == TD_COUNT_POINTS, "access owner projection");

enum {
    INTERACT = 1,
    OPENED = 2,
    RECEIVED = 3,
    ACCESS_ACK = 4,
    TAKEN = 5,
    ACCESS_END = 6,
    POINTS = 16,
    CHESTS = 6,
    TC_ITEMS = 0x4e11ff8,
    ACCESS_MS = 6200,
    PICKUP_MS = 14000
};

typedef struct {
    uint64_t to;
    uint32_t book, seq;
    uint16_t task, script;
    uint8_t op, index;
    uint16_t ttl;
} Event;

_Static_assert(sizeof(Event) == 24, "fixed local event message");

typedef struct {
    atomic_uint_fast64_t local, pressed, credit, request, admitted, expires, owner, held, cleanup;
} Key;

static struct {
    atomic_uint_fast64_t frame, until;
    Key point[POINTS];
    bool enabled;
} input;

typedef struct {
    uintptr_t node;
    uint64_t handle;
    uint32_t id, flag, cell, flags, key, count, button;
    int32_t motion;
    float where[3];
} Entry;

typedef struct {
    uint64_t near, partner, offer, awarded, published, waiting, handle, observed, committed;
    uintptr_t store, profile;
    uintptr_t node;
    uint32_t id;
    bool sampled, earned, echo, spent, reply, answered, reported, accepted, provisional;
    unsigned samples, offers, proof; /* diagnostic observations only; never authorize a pickup */

    struct {
        GeometryOwner owner;
        int32_t motion;
        bool pending, settled;
    } lid;
} Found;

typedef struct {
    uint64_t local, pressed, sent, other, acknowledged, confirmed, publicized;
    unsigned attempts;
    uint8_t sent_scripts, seen_scripts;
    bool answered, reply, expired, terminal, gap;
} Press;

static struct {
    uint64_t room, epoch, peer, ticket, refresh;
    uint32_t scene, seq, ack, total;
    unsigned last_supply;
    uint64_t done[POINTS], admitted[POINTS];
    Press access[POINTS];
    Found found[CHESTS];
    const FieldMap *area;
    bool engaged, reading;
} mission;

static struct {
    bool (*display)(float *, const float *, const uint32_t *);
    uintptr_t (*resolve)(uintptr_t, uint32_t);
    int32_t (*capacity)(const uint32_t *, int32_t, int32_t *);
    void (*collect)(uintptr_t, uint32_t);
    uint8_t (*available)(uintptr_t, int32_t);
    void (*animate)(const uintptr_t *, int32_t);
} retail;

static bool allowed(const Campaign *campaign);
static bool active_pilots(const Campaign *campaign);

static const FieldMap *area_for(int32_t id) {
    for (unsigned i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
        if (fields[i].mission == id)
            return &fields[i];
    return NULL;
}

static bool timely(uint64_t time, uint64_t then, unsigned ms) {
    return then && time >= then && time - then < ms;
}

#include "field/geometry.h"
#include "field/lid.h"

static int button(unsigned script) {
    switch (script) {
        case 510:
        case 515:
            return 0;
        case 511:
            return 30000002;
        case 512:
        case 513:
            return 10000040;
        case 514:
            return 91000015;
        case 910:
            return 10000030;
        default:
            return -1;
    }
}

/* Only call after button() has accepted one of the seven stock helpers. */
static uint8_t button_bit(unsigned script) {
    return (uint8_t)(1u << (script == 910 ? 6 : script - 510));
}

static int match(const StoryTalkCall *q, uint64_t ticket) {
    unsigned idx = (unsigned)(ticket & 255);
    if (!ticket || idx >= sizeof(fields) / sizeof(fields[0]) || !q || !q->entity || !q->placement
        || !q->model || !q->handle || (uint32_t)q->handle == UINT32_MAX)
        return -1;
    const FieldMap *area = &fields[idx];
    if ((q->map >> 24) != 1 || ((q->map >> 16) & 255) != area->map / 100u
        || ((q->map >> 8) & 255) != area->map % 100u || button(q->script) < 0)
        return -1;
    uint32_t base = (210000u + area->map) * 10000u;
    unsigned id = q->entity >= base ? q->entity - base : q->entity;
    for (unsigned i = 0; i < area->n; i++) {
        const AccessPoint *point = &points[area->first + i];
        if (point->entity == id && point->placement == q->placement
            && access_owner_is(area->first + i, area->map, id, q->placement, q->model))
            return (int)i;
    }
    return -1;
}

static bool is_trigger(const StoryTalkCall *q) {
    if (!q->query)
        return false;
    int key = button(q->script);
    return key > 0 ? (q->code == 56 && q->argc == 1 && (q->known & 1) && q->arg[0] == key)
                   : (key == 0 && q->code == 325 && !q->argc);
}

static uint64_t mark(uint64_t ticket, unsigned script) {
    return (ticket << 12) | script;
}

/* Both handlers run on AC6's Talk owner. No game calls, sends or locks
   from here; the campaign thread consumes observations at the next step. */
static void observe_action(const StoryTalkCall *q) {
    if (!q || (q->query && !q->positive))
        return;
    uint64_t ticket = atomic_load(&input.frame);
    if (!ticket || campaign_millis() >= atomic_load(&input.until))
        return;
    int i = match(q, ticket);
    if (i < 0 || ticket != atomic_load(&input.frame))
        return;
    Key *k = &input.point[i];
    uint64_t id = mark(ticket, q->script);
    if (is_trigger(q)) {
        if (atomic_load(&k->admitted) != id && atomic_load(&k->local) != id) {
            atomic_store(&k->owner, q->handle);
            atomic_store(&k->pressed, campaign_millis());
            atomic_store(&k->local, id);
        }
    } else if (q->handle == atomic_load(&k->owner)
               && (atomic_load(&k->admitted) == id || atomic_load(&k->local) == id)) {
        if (!q->query && q->code == 249)
            atomic_store(&k->held, id);
        if (!q->query && q->code == 251)
            atomic_store(&k->cleanup, id);
        /* 251 also runs on a canceled scan. Only an actual positive
           332 on this controller can report that the meter finished. */
        if (q->query && q->code == 332)
            atomic_store(&k->credit, id);
    }
}

/* A negative predicate runs on every active Access controller. Resolve
   geometry only while a matching peer request is actually waiting. The
   probe never spends the request: the actor can still be out of range. */
static Key *pending_action(const StoryTalkCall *q, uint64_t *id) {
    if (!q || q->positive || !is_trigger(q))
        return NULL;
    uint64_t ticket = atomic_load(&input.frame), now = campaign_millis();
    if (!ticket || now >= atomic_load(&input.until))
        return NULL;
    int i = match(q, ticket);
    if (i < 0)
        return NULL;
    Key *k = &input.point[i];
    *id = mark(ticket, q->script);
    if (atomic_load(&k->request) != *id || atomic_load(&k->local) == *id
        || atomic_load(&k->admitted) == *id || atomic_load(&k->credit) == *id
        || now >= atomic_load(&k->expires) || ticket != atomic_load(&input.frame))
        return NULL;
    return k;
}

static bool has_action(const StoryTalkCall *q) {
    uint64_t id;
    return pending_action(q, &id) != NULL;
}

static bool accept_action(const StoryTalkCall *q) {
    uint64_t id;
    Key *k = pending_action(q, &id);
    if (!k)
        return false;
    uint64_t wanted = id;
    if (!atomic_compare_exchange_strong(&k->request, &wanted, 0))
        return false;
    atomic_store(&k->owner, q->handle);
    atomic_store(&k->admitted, id);
    return true;
}

bool field_install(uintptr_t image, TandemRead read) {
    static const struct {
        uint32_t rva;
        uint64_t data;
    } checks[] = {{0x12645ab, 0x4803bada46058948ULL}, {0xa485c0, 0xec81485310245489ULL},
                  {0xa485e1, 0xc0854800005f9ae8ULL},  {0xa486a9, 0x448d4c00003f82e8ULL},
                  {0xa486bb, 0x058b4800003bd0e8ULL},  {0xa4e580, 0x24548920245c8948ULL},
                  {0xb2f520, 0x83485710245c8948ULL},  {0xb89b50, 0x8948c30fe083018bULL},
                  {0xa4c630, 0x74894808245c8948ULL},  {0xa4c290, 0x8d49574155dc8b4cULL},
                  {0xa4ac60, 0x5541544157c48b48ULL},  {0xa4c2fc, 0x6f5d8bffffe95fe8ULL},
                  {0xa4add0, 0x74894808245c8948ULL},  {0x46c4d0, 0x8d4820ec83485340ULL},
                  {0x46e190, 0xc3000003d0818d48ULL},  {0xa49dc0, 0x74894808245c8948ULL},
                  {0xa49ba0, 0x74894808245c8948ULL},  {0xa77740, 0x5441575655c48b48ULL},
                  {0xaeb040, 0x08498b4838ec8348ULL},  {0xaeb0e0, 0x08498b4828ec8348ULL},
                  {0xaea480, 0x83485708245c8948ULL},  {0xaf9150, 0x8348572024748948ULL},
                  {0xbf1500, 0x6c894810245c8948ULL},  {0xbc0560, 0x46634805086281e9ULL},
                  {0xbeeed0, 0x83485708245c8948ULL},  {0xbd0d10, 0x5d0d3a0550a677e9ULL},
                  {0xbd0d56, 0xf201000005d88b80ULL},  {0xbd03c0, 0x57565510245c8948ULL},
                  {0xbd3250, 0x18458b01c3795ce9ULL},  {0xbd36da, 0x8504000005838f80ULL},
                  {0xbce990, 0x0f04000003d0b980ULL},  {0xc01020, 0x83485708245c8948ULL},
                  {0xbcc830, 0x4802cf2fa1058d48ULL},  {0xaeb140, 0x74c0854808418b48ULL},
                  {0xaeaec0, 0x74c0854808418b48ULL}};

    for (unsigned i = 0; i < sizeof(checks) / sizeof(*checks); i++)
        if (!stock_same(read, image, checks[i].rva, checks[i].data))
            return false;
    retail.display = (bool (*)(float *, const float *, const uint32_t *))(image + 0xb2f520);
    retail.resolve = (uintptr_t (*)(uintptr_t, uint32_t))(image + 0xa4e580);
    retail.capacity = (int32_t (*)(const uint32_t *, int32_t, int32_t *))(image + 0xa4ac60);
    retail.collect = (void (*)(uintptr_t, uint32_t))(image + 0xa485c0);
    lid_install(image, read);
    geometry_install(image);
    story_talk_handler(observe_action);
    story_button_probe(has_action);
    story_button_handler(accept_action);
    input.enabled = true;
    return true;
}

static bool field_scope(const Campaign *campaign) {
    return campaign->linked && campaign->room && campaign->world && campaign->synced
           && campaign->guest && campaign->pin && campaign->state
           && campaign->mission == campaign->peer_mission && campaign->scene == campaign->peer_scene
           && campaign->state->gate == GATE_INACTIVE && player_linked() && story_approved(campaign);
}

static bool allowed(const Campaign *campaign) {
    return field_scope(campaign) && !story_paused();
}

#include "field/exchange.inc"
#include "field/resolve.inc"
#include "field/chests.inc"

static void inputs(const Campaign *campaign) {
    const FieldMap *a = mission.area;
    for (unsigned i = 0; i < a->n; i++) {
        Key *k = &input.point[i];
        uint64_t value = atomic_load(&k->local), applied = atomic_load(&k->admitted),
                 done = atomic_load(&k->credit);
        Press *r = mission.access + i;
        unsigned script = (unsigned)(value & 4095);
        if (value && value != r->local && (value >> 12) == mission.ticket && button(script) >= 0
            && !(r->sent_scripts & button_bit(script))) {
            r->sent_scripts |= button_bit(script);
            r->local = value;
            r->pressed = atomic_load(&k->pressed);
            r->sent = 0;
            r->attempts = 0;
            r->answered = false;
            r->expired = false;
            r->acknowledged = 0;
            r->gap = false;
            const AccessPoint *pt = points + a->first + i;
            r->terminal = script == 510 && story_shutter_wait(campaign, pt->entity, pt->placement);
            if (r->terminal)
                campaign->report("field.shutter", i, pt->entity, campaign->mission);
        }
        /* A packet can arrive during a short loss of story approval.
           Re-announce only the original press with its remaining lease.
           Admission still requires the ordinary eligible Talk callback. */
        if (r->local && !r->terminal && !r->answered && !r->expired
            && campaign->now >= r->pressed) {
            if (!timely(campaign->now, r->pressed, ACCESS_MS)) {
                r->expired = true;
                campaign->report("field.action-gap", i, campaign->mission, r->attempts);
            } else if (r->attempts < 8 && !timely(campaign->now, r->sent, 740)) {
                r->sent = campaign->now;
                unsigned left = (unsigned)(ACCESS_MS - (campaign->now - r->pressed));
                if (queue(campaign, INTERACT, i, (unsigned)(r->local & 4095), left)) {
                    if (!r->attempts)
                        campaign->report("field.action", i, r->local & 4095, campaign->mission);
                    ++r->attempts;
                }
            }
        }
        if (r->reply && r->other
            && (r->other == value || r->other == applied || r->other == done)) {
            if (queue(campaign, ACCESS_ACK, i, (unsigned)(r->other & 4095), 0))
                r->reply = false;
        }
        if (done && done == r->other && r->publicized != done
            && ((done & 4095) == 510 || (done & 4095) == 515)
            && queue(campaign, ACCESS_END, i, (unsigned)(done & 4095), 0))
            r->publicized = done;
        if (r->acknowledged && r->local == done && r->confirmed != done && !r->gap
            && !timely(campaign->now, r->acknowledged, ACCESS_MS)) {
            campaign->report("field.process-gap", i, done & 4095, campaign->mission);
            r->gap = true;
        }
        if (applied && applied != mission.admitted[i] && (applied >> 12) == mission.ticket) {
            mission.admitted[i] = applied;
            campaign->report("field.mirror", i, applied & 4095, campaign->mission);
        }
        if (done && done != mission.done[i] && (done >> 12) == mission.ticket) {
            mission.done[i] = done;
            campaign->report("field.finished", i, done & 4095, campaign->mission);
            campaign->report("field.hold-end", i, done == applied, atomic_load(&k->held) == done);
        }
        uint64_t cancel = atomic_exchange(&k->cleanup, 0);
        if (cancel && cancel != done && (cancel >> 12) == mission.ticket)
            campaign->report("field.cleanup", i, cancel & 4095, campaign->mission);
    }
}

static void boxes_tick(const Campaign *campaign, unsigned page) {
    bool entered = (page & ARCHIVE_HERE) && !mission.reading;
    mission.reading = !!(page & ARCHIVE_HERE);
    if (!mission.area->caches || (!entered && timely(campaign->now, mission.refresh, 65)))
        return;
    mission.refresh = campaign->now;
    uintptr_t system;
    TandemRead read = campaign->read;
    if (!GET(campaign->image, TC_ITEMS, system) || !valid(system))
        return;
    for (unsigned i = 0; i < mission.area->caches; i++) {
        if (page && !archive_slot(mission.area, i))
            continue;
        bool was = mission.found[i].echo;
        if (!page && mission.found[i].lid.pending)
            lid_poll(campaign, system, i, mission.found + i, &boxes[mission.area->box + i]);
        check_box(campaign, system, i, page);
        /* A new native page may now own the UI. Never open two per tick. */
        if (!was && mission.found[i].echo)
            break;
    }
}

void field_tick(const Campaign *campaign) {
    if (!input.enabled)
        return;
    bool active = campaign->engine && field_scope(campaign);
    unsigned page = active ? story_archive_window(campaign) : 0;
    if (!active || story_paused() || page) {
        geometry_quiet();
        mission.engaged = false;
        atomic_store(&input.frame, 0);
        /* A partner's archive page already paused this simulation.
           Keep just that transaction alive, not doors/geometry, and
           never initialize an attempt inside a modal window. */
        if (page && valid_scope(campaign))
            boxes_tick(campaign, page);
        return;
    }
    /* Destructible placements have their own map catalog. A map can
       have physical objectives without a single Talk point or cache. */
    geometry_tick(campaign);
    if (!valid_scope(campaign)) {
        static uint64_t cycle;
        atomic_store(&input.frame, 0);
        const FieldMap *current = area_for(campaign->mission);
        if (!current)
            return;
        memset(&mission, 0, sizeof(mission));
        mission.ticket = ((++cycle & 0xffffffffULL) << 8) | (unsigned)(current - fields);
        mission.area = current;
        mission.room = campaign->room;
        mission.epoch = campaign->epoch;
        mission.peer = campaign->peer_epoch;
        mission.scene = campaign->scene;
    }
    mission.engaged = true;
    atomic_store(&input.until, campaign->now + 330);
    atomic_store(&input.frame, mission.ticket);
    inputs(campaign);
    unsigned station = story_supply_used(campaign);
    if (station) {
        campaign->report("field.supply", station, campaign->mission, campaign->down);
        campaign->notice("Supplies delivered.", 2500);
    }
    boxes_tick(campaign, 0);
}

unsigned field_pickups(const Campaign *campaign) {
    return valid_scope(campaign) ? mission.total : 0;
}
