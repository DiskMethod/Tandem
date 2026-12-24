#ifndef TANDEM_FIELD_ACCESS_H
#define TANDEM_FIELD_ACCESS_H
#include <stdbool.h>
#include "content/profile_data.h"
#include "content/gameplay.h"

/* The issuer joined the area + placement to a model reference. A field
   ordinal is local to this registry. No peer sends a model or a handle. */
static inline bool access_owner_is(unsigned point, unsigned area, unsigned entity,
                                   unsigned placement, unsigned model) {
    if (point >= TD_COUNT_POINTS)
        return false;
    const TdAccessOwner *p = td_access_owners + point;
    /* Inferno replaces these with combatants. A familiar placement
       name here is not an invitation to operate a controller. */
    if (TD_GAMEPLAY == TD_INFERNO && p->area == 470 && p->model == 3100)
        return false;
    return p->area == area && p->actor == entity && p->placement == placement && p->model == model;
}

static inline bool access_owner_known(unsigned area, unsigned entity, unsigned placement,
                                      unsigned model) {
    for (unsigned i = 0; i < TD_COUNT_POINTS; i++)
        if (access_owner_is(i, area, entity, placement, model))
            return true;
    return false;
}
#endif
