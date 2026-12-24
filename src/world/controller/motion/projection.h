#ifndef TANDEM_STATION_PROJECTION_H
#define TANDEM_STATION_PROJECTION_H

/* Independent from which pilot is hosting. Records are in the shared scene
   frame, reconstructed into THIS game's render/physics origin. */
static bool od_point(const Campaign *campaign, const WLive *live, ODPoint *out, const float *p,
                     bool delta) {
    ODPoint result;
    for (unsigned j = 0; j < 3; j++) {
        double x = p[j] - (delta ? 0. : campaign->center[j]);
        if (!(fabs(x) <= (delta ? 200. : 200000.))
            || (!delta && fabs(p[j] - live->pos[j]) >= 19999.f))
            return false;
        result.mm[j] = (int32_t)lround(x * 1000.);
    }
    *out = result;
    return true;
}

static void od_points(const Campaign *campaign, unsigned i, const WLive *live, ODDrive *drive) {
    ODExecution *e = &drive->aim;
    TandemRead read = campaign->read;
    const WRef *actor_ref = &w_track(i)->ref;
    uintptr_t shoot, other;
    uint64_t held = 0, trigger = 0;
    uint32_t bit, after;
    uint8_t mode = 0, look, again;
    _Alignas(16) float point[4] = {0};
    if (GET(actor_ref->actor, 0x1c0, point) && od_point(campaign, live, &e->aim[0], point, false))
        e->flags |= OD_CAST;
    /* Losing a target does not empty its backing vector. Read each
       native validity flag around the point. A transition during
       sampling leaves this lane alone rather than resurrecting it. */
    if (GET(actor_ref->actor, 0x1f0, look) && look <= 1
        && (!look || GET(actor_ref->actor, 0x1e0, point)) && GET(actor_ref->actor, 0x1f0, again)
        && look == again) {
        if (!look)
            e->flags |= OD_LOOK_CLEAR;
        else if (od_point(campaign, live, &e->aim[1], point, false))
            e->flags |= OD_LOOK;
    }
    if (!GET(actor_ref->actor, 0x1b0, mode) || mode > 1)
        e->flags |= OD_MODE_UNKNOWN;
    else if (mode)
        e->flags |= OD_OVERRIDE;
    if (GET(actor_ref->logic, 0x10, bit) && (!(bit & 64) || GET(actor_ref->logic, 0x430, point))
        && GET(actor_ref->logic, 0x10, after) && !((after ^ bit) & 64)) {
        if (!(bit & 64))
            e->flags |= OD_PREDICT_CLEAR;
        else if (od_point(campaign, live, &e->aim[2], point, false))
            e->flags |= OD_PREDICT;
    }
    if (GET(actor_ref->modules, 0x130, shoot)
        && w_owned(w_image, read, shoot, W_SHOOT, actor_ref->actor) && GET(shoot, 0xc80, trigger)
        && GET(actor_ref->actor, 0x2f0, held) && GET(actor_ref->modules, 0x130, other)
        && shoot == other) {
        e->flags |= OD_LOCK;
        if (!od_tag(campaign, i, trigger, &e->trigger, &e->life)) {
            e->trigger = e->life = 0;
            e->flags |= OD_AIM_UNKNOWN;
        }
        if (!od_tag(campaign, i, held, &drive->held, &drive->held_life)) {
            drive->held = drive->held_life = 0;
            e->flags |= OD_AIM_UNKNOWN;
        }
        if (drive->held && GET(actor_ref->actor, 0x2e0, point))
            od_point(campaign, live, &e->offset, point, true);
    }
    /* Resolve the local look point even when there is no pilot target. The four-float output is
     * temporary. */
    for (unsigned j = 0; j < 4; j++)
        point[j] = NAN;
    ((ODBodyRead)(w_image + 0x713df0))(actor_ref->command, point);
    if (od_point(campaign, live, &e->aim[3], point, false))
        e->flags |= OD_DIRECTION;
}

static void od_rebuild(const Campaign *campaign, const ODDrive *drive, ODLease *lease) {
    TandemRead read = campaign->read;
    const ODExecution *e = &drive->aim;
    ODOutput *s = &lease->output;
    s->flags = e->flags;
    if (!GET(lease->ref.modules, 0x130, s->shoot))
        s->shoot = 0;
    for (unsigned k = 0; k < 4; k++) {
        uint64_t role = k < 2 ? drive->lane[k].role : k == 2 ? drive->held : e->trigger;
        uint32_t life = k < 2 ? drive->lane[k].life : k == 2 ? drive->held_life : e->life;
        ODLocal *entry = k < 2 ? lease->lane + k : &s->lock[k - 2];
        if (!od_local(campaign, role, life, entry)) {
            /* Losing a single target, especially an incapacitated pilot,
               may not surrender the enemy or let it start a second attack.
               Keep the host's already aimed world points, clear the ID. */
            *entry = (ODLocal){0};
            s->unresolved |= 1u << k;
        }
        if (k < 2 && entry->actor)
            memcpy(lease->offset[k], drive->lane[k].offset, sizeof drive->lane[k].offset);
        if (e->flags & (1u << k)) {
            for (unsigned j = 0; j < 3; j++)
                s->point[k][j] = (float)(campaign->center[j] + e->aim[k].mm[j] * .001);
            s->point[k][3] = 1;
        }
    }
    if (s->lock[0].actor)
        for (unsigned j = 0; j < 3; j++)
            s->offset[j] = (float)(e->offset.mm[j] * .001);
}
#endif
