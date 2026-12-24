/* Read-only controller diagnostics. Neither observation grants a lease. */
/* Controller deltas describe requests, not movement. Accumulate actual
   local body travel on both machines so one marker can distinguish a
   spinning host from a replica fighting the host. No extra game reads. */
static void od_path(ODPath *path, const WLive *live, uint64_t now) {
    if (path->last && now > path->last && now - path->last <= 100) {
        unsigned mm = od_separation(live->pos, path->pos);
        if (mm != UINT32_MAX) {
            ++path->samples;
            path->distance += mm;
            path->vertical += fabs(live->pos[1] - path->pos[1]) * 1000.;
            if (mm > path->peak)
                path->peak = mm;
        }
        double dot = 0., a = 0., b = 0.;
        for (unsigned j = 0; j < 4; ++j) {
            dot += (double)live->q[j] * path->q[j];
            a += (double)live->q[j] * live->q[j];
            b += (double)path->q[j] * path->q[j];
        }
        /* q and -q are the same orientation. Ignore sub-degree changes. */
        if (a * b > .5 && dot * dot < .99992 * a * b)
            path->turn += 2. * acos(fabs(dot) / sqrt(a * b));
    }
    path->last = now;
    memcpy(path->pos, live->pos, sizeof path->pos);
    memcpy(path->q, live->q, sizeof path->q);
}

static void od_trace(const Campaign *campaign, unsigned n, uintptr_t remote, const WLive *live,
                     int result) {
    if (!campaign->report)
        return;
    TandemRead read = campaign->read;
    unsigned i = (unsigned)od.map.first + n;
    const WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    const WRemote *p = w_remote(i);
    ODDock *dock = od.slot + n;
    uint8_t flags = 0, carrier = 0, g = 0;
    uint32_t mode = 255;
    uintptr_t motor = 0, act_sync = 0;
    GET(actor_ref->control, 0x58, motor);
    GET(actor_ref->control, 0x118, flags);
    GET(actor_ref->actor, 0x4278, mode);
    GET(actor_ref->actor, 0x4174, carrier);
    GET(actor_ref->body, 0x273, g);
    GET(actor_ref->modules, 0x30, act_sync);
    uint8_t states = 0, vars = 0;
    if (valid(act_sync)) {
        GET(act_sync, 0x238, states);
        GET(act_sync, 0x239, vars);
    }
    uint32_t env = flags | ((mode & 255) << 8) | ((unsigned)carrier << 16)
                   | ((unsigned)(g != 0) << 24) | ((unsigned)(motor == remote) << 25)
                   | ((unsigned)(states != 0) << 26) | ((unsigned)(vars != 0) << 27);
    campaign->report("od.status", i, result, env);
    ODPath *path = &dock->path;
    if (path->peak > 3500 || path->turn > 1.57 || path->returns || dock->settlement.since) {
        campaign->report("od.path", i, llround(path->distance), llround(path->vertical));
        campaign->report("od.arc", i, llround(1000. * path->turn), path->peak);
        campaign->report("od.response", i, path->samples, path->returns);
    }
    path->distance = path->vertical = path->turn = 0.;
    path->peak = path->samples = path->returns = 0;
    og_counts(campaign, i, dock);
    od_stride_count(campaign, i, dock);
    og_clock(campaign, i, track);
    campaign->report("od.region", i, od.raw[n], w_maps[actor_ref->map].map);
    campaign->report("od.kind", i, od.kind[n], live->ap.current);
    WRow b;
    uint32_t entries;
    float val;
    int32_t next;
    uint8_t edge;
    if (w_row(read, actor_ref->act, true, 0, &b, &entries, &val, &next, &edge)) {
        uint32_t expected = campaign->host ? track->previous.stamp : p->latest.body.stamp;
        campaign->report("od.body", i, b.stamp, expected);
    }
    uint64_t alt = 0;
    GET(actor_ref->actor, 0x2f0, alt);
    const ODDrive *raw = &od.inbox[n].data;
    if (campaign->host || motor == remote) {
        uint64_t role[2] = {0};
        bool ok = true;
        for (unsigned j = 0; j < 2; j++) {
            _Alignas(16) ODNativeGoal rec = {0};
            if (campaign->host) {
                role[j] = raw->lane[j].role;
            } else if (!GET(remote, 0x200 + j * 224, rec))
                ok = false;
            else if (rec.kind) {
                if (rec.kind != 2)
                    ok = false;
                else {
                    uint32_t life = 0;
                    ok = od_tag(campaign, i, rec.handle, &role[j], &life) && ok;
                    if (!campaign->host && (role[j] == 1 || role[j] == 2))
                        role[j] ^= 3;
                }
            }
        }
        campaign->report("od.own", i,
                         ok ? (int)(od_label(role[0]) + 4096u * od_label(role[1])) : -1,
                         (int)oa_role(campaign, alt));
    }
    campaign->report("od.goal", i,
                     od_label(raw->lane[0].role) + 4096u * od_label(raw->lane[1].role),
                     od_label(raw->held));
    campaign->report("od.plan", i, atomic_exchange(&dock->normal, 0),
                     atomic_exchange(&dock->delegated, 0));
    campaign->report("od.tick", i, atomic_exchange(&dock->local_step, 0),
                     atomic_exchange(&dock->remote_step, 0));
    campaign->report("od.pass", i, atomic_exchange(&dock->selected, 0),
                     atomic_exchange(&dock->switched, 0));
    campaign->report("od.input", i, atomic_exchange(&dock->issued, 0),
                     atomic_exchange(&dock->staged, 0));
    unsigned miss = atomic_exchange(&dock->conflict, 0) + atomic_exchange(&dock->stopped, 0);
    unsigned bad = atomic_exchange(&dock->invalid, 0) + atomic_exchange(&dock->declined, 0);
    if (miss || bad)
        campaign->report("od.refused", i, miss, bad);
    unsigned back = atomic_exchange(&dock->surrendered, 0);
    if (back)
        campaign->report("od.surrender", i, back, 0);
    unsigned peak = atomic_exchange(&dock->peak, 0);
    unsigned amount = atomic_exchange(&dock->delta, 0);
    unsigned steps = atomic_exchange(&dock->steps, 0);
    unsigned walk = atomic_exchange(&dock->walk, 0), turn = atomic_exchange(&dock->turn, 0);
    if (!campaign->host) {
        unsigned prior = atomic_exchange(&dock->posted, 0), late = atomic_exchange(&dock->late, 0);
        unsigned carried = atomic_exchange(&dock->carried, 0),
                 over = atomic_exchange(&dock->overwritten, 0);
        campaign->report("od.stage", i, atomic_exchange(&dock->seen, 0), prior + 65536u * late);
        if (carried || over)
            campaign->report("od.shelved", i, carried, over);
        campaign->report("od.consume", i, atomic_exchange(&dock->input_mm, 0),
                         atomic_exchange(&dock->local_mm, 0));
        campaign->report("od.commit", i, atomic_exchange(&dock->post_mm, 0),
                         atomic_exchange(&dock->after_mm, 0));
        campaign->report("od.applied", i, atomic_exchange(&dock->position, 0), 0);
        od_heading_report(campaign, i, dock);
        of_report(campaign, i, dock);
        ou_report(campaign, i, dock);
        unsigned handoffs = atomic_exchange(&dock->view.handoffs, 0);
        if (handoffs)
            campaign->report("ov.rebind", i, handoffs, 0);
        campaign->report("od.execute", i, atomic_exchange(&dock->targets, 0),
                         atomic_exchange(&dock->stale_aim, 0));
        unsigned absent = atomic_exchange(&dock->unbound, 0);
        if (absent)
            campaign->report("od.no-shoot", i, absent, 0);
        campaign->report("od.disp", i, peak, amount);
        campaign->report("od.turn", i, steps, walk + 65536u * turn);
        if (p->when) {
            float delta[4] = {0};
            for (unsigned j = 0; j < 3; j++)
                delta[j] = live->pos[j] - (float)(campaign->center[j] + .001 * p->latest.point[j]);
            campaign->report("od.error", i, od_length(delta), campaign->now - w_motion_at(p));
        }
    }
}

/* Distinguish no actor, dormant allocated, hidden, loading, and alive.
   Status is per LOCAL game; nothing here requests a stream or spawn. */
static void od_habitat(const Campaign *campaign, unsigned i) {
    TandemRead read = campaign->read;
    for (unsigned j = 0; j < ws.count; j++) {
        const WArea *area = ws.areas + j;
        const WMap *map = w_maps + area->map;
        if (i < map->first || i >= map->first + map->count)
            continue;
        unsigned local = i - map->first;
        WSlot seat;
        if (!GET(area->slots, 16u * local, seat))
            return;
        uint32_t info = seat.status | ((unsigned)seat.want << 8) | ((unsigned)seat.flags << 16)
                        | ((unsigned)!!seat.actor << 24);
        WRef actor_ref;
        WBindReport why;
        uint32_t mask = 0;
        uint8_t removed, standard, retiring, ended, loaded, override, ai;
        if (w_bind_visibility(campaign, area, local, &seat, &actor_ref, &why, seat.flags & 1,
                              seat.status != 4)
            && GET(actor_ref.actor, 0x20, removed) && GET(actor_ref.actor, 0x21, standard)
            && GET(actor_ref.actor, 0x365, retiring) && GET(actor_ref.actor, 0x366, ended)
            && GET(actor_ref.actor, 0x369, loaded) && GET(actor_ref.actor, 0x462e, override)
            && GET(actor_ref.control, 0x118, ai) && w_keep(&actor_ref, read)) {
            mask = (removed & 1) | ((unsigned)(standard & 1) << 1) | ((unsigned)(loaded & 1) << 2)
                   | ((unsigned)!!override << 3) | ((unsigned)!!(retiring & 64) << 4)
                   | ((unsigned)ended << 8) | ((unsigned)ai << 16) | (1u << 24);
        } else
            mask = (unsigned)why.step << 8;
        campaign->report("od.seat", i, info, mask);
        return;
    }
}
