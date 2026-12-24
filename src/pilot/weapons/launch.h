#ifndef TANDEM_CAMPAIGN_LAUNCH_H
#define TANDEM_CAMPAIGN_LAUNCH_H
#include "runtime/context.h"

/* Native projectile evidence. Values from local regulation and the
   authenticated, exact actor only. Never a template address or an owner
   supplied by the wire. 0..3 AC mounts; 255 denotes an unmounted attack. */
typedef struct {
    int32_t behavior, projectile, dummy, attack, which, alternate;
    int32_t node, lock, port;
    uint8_t hand;
    uint8_t reserved[3];
} LaunchPermit;

/* A receipt stays on the machine which submitted the group. Neither
   handles, addresses nor pool indices are valid on the other pilot's PC.
   The world reader independently verifies the entire list a second time. */
enum { CR_MEMBERS = 128, CR_WINDOW_MS = 240 };

typedef struct {
    uint64_t room, epoch, peer, at, revision;
    uint64_t subject, owner, target, order;
    uintptr_t manager, pool, group, actor;
    uint32_t serial, tag, scene, release;
    int32_t behavior, bullet, dummy, bone, point[3];
    bool component;
    uint8_t kind;
} LaunchClaim;

typedef struct {
    uint32_t count;
    uint64_t ids[CR_MEMBERS];
} LaunchMembers;

/* Local diagnostics only: identity copied from the contact, never sent. */
typedef struct {
    uint64_t key, owner;
    uintptr_t manager, pool;
    uint32_t group;
    int32_t behavior, bullet;
} LaunchImpact;

void launch_price(const Campaign *, const LaunchImpact *, unsigned);
void launch_tick(const Campaign *campaign);
bool launch_receive(const Campaign *campaign, uint16_t type, const void *data, size_t n,
                    uint64_t due);
bool launch_arrival(const Campaign *campaign, uint16_t type, const void *data, size_t n,
                    uint64_t due, uint64_t combat);
bool launch_timed(const Campaign *campaign, uint16_t type, const void *data, size_t n, uint64_t due,
                  uint64_t combat, uint64_t sender);
#endif
