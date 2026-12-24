#ifndef TANDEM_STORY_PROMPT_READER_H
#define TANDEM_STORY_PROMPT_READER_H

/* t510's f325 checks an Access owner before AC6 refreshes the ActionButton
   request. The mission event and that Talk loop have independent lifetimes.
   After an actual mirrored terminal condition, let just this request expire
   naturally. Never clear the global UI, synthesize F, or claim scan success.
   Scoped to the original query, including nested dispatch and other threads. */
typedef struct {
    uintptr_t owner;
    bool retired;
} DoorQuery;

static _Thread_local DoorQuery door_query;

static bool door_unavailable(uintptr_t image, uintptr_t owner, uintptr_t caller) {
    uint64_t t;
    uintptr_t talk = door_query.owner;
    if (caller != image + 0xc12e2e || !talk || !owner || !bridge_alive(&t))
        return false;
    const Area *area = bridge_area(t);
    if (!area)
        return false;
    TandemRead read = atomic_load(&bridge.read);
    if (!read)
        return false;
    for (unsigned j = 0; j < DOOR_SITES; j++) {
        const DoorSite *d = doors + j;
        DoorReceipt *r = bridge.doors + j;
        if (area->mst != d->mst || atomic_load(&r->token) != t)
            continue;
        uint64_t h = atomic_load(&r->handle);
        uintptr_t manager, actor, modules, gauge;
        uint32_t id, script, map, entity, role;
        if (!h || ((uint32_t)h >> 28) != 1 || !story_ptr(read, talk, 0x28, h))
            continue;
        if (!story_ptr(read, talk, 0, image + 0x3b82e10) || !GET(talk, 8, manager)
            || !story_ptr(read, manager, 0x40, talk) || !GET(manager, 0x50, id) || id != 510
            || !GET(talk, 0x10, script) || script != id
            || !story_ptr(read, talk, 0x20, image + 0x3b7d8a8) || !story_ptr(read, manager, 0x60, h)
            || !GET(manager, 0x74, map) || !map_key(area, map)
            || !story_ptr(read, owner, 0, image + 0x381c2c8) || !GET(owner, 8, actor)
            || !story_ptr(read, actor, 0, image + ENEMY_TYPE) || !story_ptr(read, actor, 8, h)
            || !GET(actor, 0x90, role) || role != 5 || !GET(actor, 0x380, entity)
            || (entity != d->actor && local_id(area, entity) != d->actor)
            || !GET(actor, 0x320, modules) || !GET(modules, 0x1b0, gauge) || gauge + 0x10 != owner
            || !story_ptr(read, gauge, 0, image + 0x381c2f8) || !story_ptr(read, gauge, 8, actor)
            || !story_ptr(read, gauge, 0x28, owner) || !story_ptr(read, actor, 8, h)
            || !story_ptr(read, talk, 0x28, h) || atomic_load(&r->handle) != h
            || atomic_load(&r->token) != t || atomic_load(&bridge.active) != t
            || callback_now() >= atomic_load(&bridge.expires))
            return false;
        if (atomic_load(&r->omitted) != t)
            atomic_store(&r->omitted, t);
        door_query.retired = true;
        return true;
    }
    return false;
}

static uint8_t story_prompt_unavailable(uintptr_t owner) {
    uintptr_t image = atomic_load(&bridge.image), caller = STORY_CALLER;
    uint8_t result = ((uint8_t (*)(uintptr_t))(image + 0x8a80f0))(owner);
    return result ? result : (uint8_t)door_unavailable(image, owner, caller);
}
#endif
