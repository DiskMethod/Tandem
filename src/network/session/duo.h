#ifndef TANDEM_SESSION_DUO_H
#define TANDEM_SESSION_DUO_H
#include "network/session/session.h"

/* The only supported game adapter today. Do not silently reinterpret a
   larger campaign as several independent two-player games. */
enum { TS_DUO = 2 };

typedef struct {
    TsPilot peer;
    uint64_t local, remote;
    bool host;
} TsBinding;

static inline bool ts_duo(const TsRoom *room, uint64_t me, TsBinding *out) {
    if (!room || !out || !room->id || room->capacity != TS_DUO || room->count != TS_DUO || !me)
        return false;
    const TsMember *host = ts_member(room, room->owner);
    if (!host || host->state != TS_CONNECTED)
        return false;
    const TsMember *guest = &room->members[host == room->members ? 1 : 0];
    if (!guest->pilot.id || guest->pilot.id == host->pilot.id
        || (me != host->pilot.id && me != guest->pilot.id) || guest->state == TS_NONE
        || !guest->requested || !guest->grant || guest->requested == guest->grant)
        return false;
    bool lead = me == room->owner;
    *out = (TsBinding){.peer = lead ? guest->pilot : host->pilot,
                       .host = lead,
                       .local = lead ? guest->grant : guest->requested,
                       .remote = lead ? guest->requested : guest->grant};
    return true;
}
#endif
