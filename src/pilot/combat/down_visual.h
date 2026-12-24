#ifndef TANDEM_DOWN_VISUAL_H
#define TANDEM_DOWN_VISUAL_H
#include "pilot/camera/spectator.h"

/* Hide only the local downed body, and only while actually borrowing a spectator view. Never change
 * what the surviving pilot draws. */
enum {
    CRV_METHOD = 0xb71850,
    CRV_SLOT = AC6_PLAYER_TYPE + 0x170,
    CRV_PARTS = 0x10e1b60,
    CRV_VIEW = 0x10f5ce0,
    CRV_RACK = 0x39f8b10
};

typedef void (*CRVPresent)(uintptr_t);
typedef void (*CRVShow)(uintptr_t, int32_t);

static struct {
    CRVPresent stock;
    CRVShow view, parts;
    atomic_uint hidden, rejected, watching, redrawn;
    bool installed, late;
} crv;

static bool crv_shot(const CRPair *v, uintptr_t *subject) {
    TandemRead read = v->read;
    uint64_t key;
    uintptr_t controller;
    int32_t hp;
    if (knockout_id() != v->stamp || !camera_subject(v->stamp, subject, &key)
        || *subject == v->ac[0].actor || key == v->ac[0].handle
        || (v->ac[1].actor && (v->ac[1].actor != *subject || key != v->ac[1].handle))
        || !GET(v->ac[0].data, 0x278, hp) || hp <= 0)
        return false;
    return equal(read, *subject, 0, v->image + AC6_PLAYER_TYPE) && equal(read, *subject, 8, key)
           && GET(*subject, 0x4710, controller)
           && equal(read, controller, 0, v->image + AC6_NETWORK_CONTROLLER)
           && equal(read, controller, 0x170, *subject) && equal(read, *subject, 8, key);
}

static bool crv_owner(const CRPair *v, uintptr_t actor, uintptr_t *view, uintptr_t *parts) {
    TandemRead read = v->read;
    uintptr_t other, table, draw, subject = v->ac[0].actor;
    uint32_t visible;
    if (!current(v, &v->ac[0]))
        return false;
    if (v->down) {
        if (!crv_shot(v, &subject))
            return false;
    } else if (!current(v, &v->ac[1])
               || !equal(read, v->ac[1].ctrl, 0, v->image + AC6_NETWORK_CONTROLLER))
        return false;
    if (!GET(actor, 0x58, *view) || !valid(*view) || !GET(*view, 0, table)
        || !equal(read, table, 0x18, v->image + CRV_VIEW) || !GET(*view, 0x18, draw)
        || !GET(draw, 0x230, visible) || !GET(actor, 0x47f8, *parts) || !valid(*parts)
        || !equal(read, *parts, 0, v->image + CRV_RACK) || !equal(read, *parts, 8, *view)
        || !GET(subject, 0x58, other) || other == *view || !GET(subject, 0x47f8, other)
        || other == *parts)
        return false;
    return equal(read, actor, 0x58, *view) && equal(read, actor, 0x47f8, *parts)
           && equal(read, *view, 0x18, draw);
}

static void crv_present(uintptr_t actor) {
    CRPair v;
    uint64_t ticket = lease_ticket();
    if ((ticket & CR_FILTER) && take(&v) && v.campaign && v.partner_down != v.down && actor
        && actor == v.ac[v.down ? 0 : 1].actor && v.ac[1].actor != v.ac[0].actor) {
        uintptr_t view, parts;
        if (crv_owner(&v, actor, &view, &parts) && campaign_millis() < v.until
            && lease_ticket() == ticket) {
            /* The engine runs both leaves sequentially in this exact
               dispatch. No saved object addresses, timers or "show"
               calls on release: a scripted hide must stay hidden. */
            crv.view(view, 0);
            crv.parts(parts, 0);
            if (v.down)
                atomic_fetch_add(&crv.watching, 1);
            else
                atomic_fetch_add(&crv.hidden, 1);
            return;
        }
        atomic_fetch_add(&crv.rejected, 1);
    }
    crv.stock(actor);
}

/* The primary pilot also has a late, independent presentation update. Guard that update as well or
 * it can redraw a disabled AC over the borrowed view. */
void recovery_map_presentation(uintptr_t world, uintptr_t pilot) {
    uint64_t ticket = lease_ticket();
    CRPair v;
    if (!(ticket & CR_FILTER) || !crv.late || !crv.installed || !pilot || !world || !take(&v)
        || !v.campaign || !v.down || v.partner_down || v.ac[0].actor != pilot || v.world != world)
        return;
    TandemRead read = v.read;
    uintptr_t view, parts;
    uint8_t mode;
    if (!GET(pilot, 0x4ac4, mode) || (mode & 0x48) != 8 || !crv_owner(&v, pilot, &view, &parts)
        || campaign_millis() >= v.until || lease_ticket() != ticket)
        return;
    crv.parts(parts, 0);
    atomic_fetch_add(&crv.redrawn, 1);
}

static void crv_install(uintptr_t image, TandemRead read) {
    static const struct {
        uint32_t at;
        uint64_t word;
    } late[] = {{0x12778d3, 0x480000a5a0b68b48ULL},
                {0x12778ec, 0xd0b60fff8f168fe8ULL},
                {0x12778fb, 0xce8b48ffe6a260e8ULL},
                {0xb68f80, 0xa800004ac481b60fULL},
                {0xb68f8e, 0xc30124d0f606e8c0ULL}};

    static const struct {
        uint32_t rva;
        uint64_t a, b;
    } check[] = {
        {0xb71850, 0x81f620ec83485340ULL, 0xd98b481000000365ULL},
        {0xb718cf, 0x74c98548584b8b48ULL, 0x50ffd233018b4808ULL},
        {0xb718db, 0x8b8b481850ffd233ULL, 0x74c98548000047f8ULL},
        {0xb718ec, 0xe95b20c48348d233ULL, 0x20c4834800570268ULL},
        {0x10e1b60, 0x74894808245c8948ULL, 0x4820ec8348571024ULL},
        {0x10e1b85, 0x0974c985480b8b48ULL, 0x0272fae8d6b60f40ULL},
        {0x1108e90, 0x74894810246c8948ULL, 0x3320ec8348571824ULL},
        {0x1108eb7, 0x0874c985480b8b48ULL, 0x1850ffd58b018b48ULL},
        {0x10f5ce0, 0x8341c03318418b4cULL, 0xd285fe00000230a0ULL},
        {0x10f5ceb, 0xc0950fd285fe0000ULL, 0xc300000230800941ULL},
    };

    if (crv.installed || !equal(read, image, CRV_SLOT, image + CRV_METHOD))
        return;
    for (unsigned j = 0; j < sizeof check / sizeof *check; j++) {
        uint64_t b[2];
        if (!GET(image, check[j].rva, b) || check[j].a != b[0] || check[j].b != b[1])
            return;
    }
    crv.stock = (CRVPresent)(image + CRV_METHOD);
    crv.view = (CRVShow)(image + CRV_VIEW);
    crv.parts = (CRVShow)(image + CRV_PARTS);
    crv.late = true;
    for (unsigned j = 0; j < sizeof late / sizeof *late; j++)
        if (!equal(read, image, late[j].at, late[j].word))
            crv.late = false;
    crv.installed = campaign_slot(image, CRV_SLOT, CRV_METHOD, (void *)crv_present, true);
}
#endif
