#ifndef TANDEM_PREVIOUS_H
#define TANDEM_PREVIOUS_H
#include "network/transport.h"

/* A local ordering hint, never an invitation or a connection credential.
   One worker owns the file and the picker. No profile access in a game
   callback; no name, Steam ID or room token on disk or in a report. */
typedef struct {
    uint64_t salt;
    uint8_t tag[32];
} WingHint;

_Static_assert(sizeof(WingHint) == 40, "wingman preference layout");

static struct {
    uint64_t owner;
    WingHint hint;
} last_wing;

#ifdef _WIN32
#include "network/previous_file.h"
#else
/* In-memory storage double for the portable menu tests. */
static bool hint_read(uint64_t owner, WingHint *hint);
static bool hint_write(uint64_t owner, const WingHint *hint);
static bool hint_random(uint64_t *salt);
static bool hint_hash(uint64_t owner, uint64_t peer, uint64_t salt, uint8_t tag[32]);
#endif

/* Resolve only against identities Steam already returned for this account,
   in the same bounded batches used to refresh the menu. */
static bool previous_match(uint64_t id) {
    uint8_t tag[32];
    return id && id != last_wing.owner && last_wing.owner && last_wing.hint.salt
           && hint_hash(last_wing.owner, id, last_wing.hint.salt, tag)
           && !memcmp(tag, last_wing.hint.tag, sizeof tag);
}

static void previous_prepare(WingLink *link, uint64_t owner) {
    if (last_wing.owner == owner)
        return;
    link->previous = 0;
    link->match_previous = NULL;
    memset(&last_wing, 0, sizeof last_wing);
    last_wing.owner = owner;
    if (owner && hint_read(owner, &last_wing.hint) && last_wing.hint.salt)
        link->match_previous = previous_match;
}

/* The matching room comes from the live campaign, not the click or first
   HELLO. Remember a new partner once, even if the file is unavailable.
   Never turn a bad preference into a login or pairing failure. */
static void previous_confirm(WingLink *link, uint64_t owner, uint64_t room) {
    const TcFlow *flow = &link->flow;
    uint64_t id = link->peer.id;
    if (!id || !owner || owner != last_wing.owner || id == owner || id == link->previous || !room
        || room != flow->room || !link->online || flow->incompatible || flow->conflict
        || !flow->local || !flow->remote || !tc_alive(flow, link->now))
        return;
    link->previous = id;
    link->match_previous = NULL;
    WingHint next = {0};
    if (hint_random(&next.salt) && next.salt && hint_hash(owner, id, next.salt, next.tag))
        hint_write(owner, &next);
}
#endif
