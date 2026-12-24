/* Take one coherent observation and stamp its local lifetime. */
static bool w_frame(const Campaign *campaign, unsigned i, WLive live, WFrame *frame) {
    *frame = (WFrame){.key = w_slots[i],
                      .lifetime = w_track(i)->life,
                      .health = (uint32_t)live.ap.current,
                      .maximum = (uint32_t)live.ap.maximum,
                      .base = (uint32_t)live.ap.base,
                      .placement = live.spawn};
    if (live.spawn & 1)
        frame->flags |= W_HIDDEN;
    if (w_playing(&live))
        frame->flags |= W_ACTIVE;
    if (!live.ap.current && (live.ended & 7))
        frame->flags |= W_DEFEAT;
    else if (w_drain_host(campaign, i, &live))
        frame->flags |= W_DRAINED;
    for (unsigned k = 0; k < 3; k++) {
        double mm = ((double)live.pos[k] - campaign->center[k]) * 1000.;
        if (!(fabs(mm) <= 100000000.))
            return false;
        frame->point[k] = (int32_t)lround(mm);
    }
    double mag = 0;
    for (unsigned k = 0; k < 4; k++)
        mag += (double)live.q[k] * live.q[k];
    mag = sqrt(mag);
    for (unsigned k = 0; k < 4; k++)
        frame->rotation[k] = (int16_t)lround(32767. * live.q[k] / mag);
    return true;
}

static bool w_renew_ref(const Campaign *campaign, unsigned i, const WTrack *track) {
    /* Spread full rechecks across half a second, before the census lease
       expires. Otherwise a large unchanged map is removed and rediscovered
       in batches every 1.6 s, starving the very actors just observed. */
    return !w_recent(campaign->now, track->verified, 710 + (i * 37u) % 445u);
}

static const WOrders *w_orders(const Campaign *campaign, WTrack *track) {
    if (campaign->now && track->orders.at == campaign->now)
        return &track->orders;
    const WRef *actor_ref = &track->ref;
    TandemRead read = campaign->read;
    WOrders out = {.at = campaign->now};
    WRow body;
    uint32_t counter;
    int32_t pending;
    uint8_t pulse;
    float param;
    if (w_row(read, actor_ref->act, true, 0, &body, &counter, &param, &pending, &pulse)
        && pending == -1) {
        bool new_entry = og_host_pulse(actor_ref, read, pulse, track);
        if (!track->body || memcmp(&body, &track->previous, sizeof body) || new_entry) {
            if (track->body == UINT32_MAX)
                return NULL;
            track->body++;
            track->graph_floor = w_clock();
        }
        track->previous = body;
        track->pulse = pulse;
        out.row = body;
        out.epoch = track->body;
        out.parameter = (float)remainder((double)param, 6.283185307179586);
    }
    for (unsigned j = 0; j < W_MOUNTS; j++) {
        WPart a;
        if (w_row(read, actor_ref->act + 0x2700 + 0x1340 * j, false, j, &a.row, &a.entries, &param,
                  &pending, &pulse)
            && pending == -1)
            out.arm[j] = a;
    }
    if (!w_keep(actor_ref, read))
        return NULL;
    track->orders = out;
    return &track->orders;
}

static bool w_capture(const Campaign *campaign, unsigned i, WFrame *frame, WImpact *impact) {
    WTrack *track = w_track(i);
    WRef *actor_ref = &track->ref;
    WLive live;
    TandemRead read = campaign->read;
    if (!((w_renew_ref(campaign, i, track) || wl_check_due(campaign, i))
              ? w_current(campaign, i, &live)
              : w_live(campaign, actor_ref, &live))) {
        track->verified = 0;
        return false;
    }
    if (track->terminal && w_playing(&live)) {
        /* A script can reuse a live map slot without changing the handle.
           Only a genuine, independently rechecked local revival begins a
           new lifetime. No network path resurrects a defeated actor. */
        WLive next;
        if (!w_current(campaign, i, &next) || memcmp(&live, &next, sizeof(next))
            || ws.spawn == UINT32_MAX
            || atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire))
            return false;
        w_run.credit[i] = (WCredit){0};
        atomic_flag_clear_explicit(&w_guard, memory_order_release);
        w_bias_drop(i);
        atomic_store(&charge_changed[i], 0);
        *track = (WTrack){.ref = *actor_ref,
                          .role_area = track->role_area,
                          .seen = track->seen,
                          .verified = campaign->now,
                          .bound = campaign->now,
                          .sampled = campaign->now,
                          .life = ++ws.spawn};
    }
    track->inert = live.ap.current > 0 && !(live.ended & 0x27) && w_dormant(campaign, actor_ref, i);
    if (!track->inert)
        w_tune(campaign, i, &live);
    else
        ++ws.observed_idle;
    WStress stress;
    bool sampled = !track->inert && w_read_overload(campaign, i, live.ap.current, &stress);
    if (!w_frame(campaign, i, live, frame))
        return false;
    wt_position(campaign, track, &live);
    WorldMotion mover = (frame->flags & W_ACTIVE) ? md_probe(campaign, i, false) : MOVE_UNKNOWN;
    frame->flags |= (uint16_t)(mover << W_MOVER_SHIFT);
    if ((frame->flags & W_ACTIVE) && !track->inert) {
        uintptr_t sys;
        uint64_t focus;
        bool known = !md_owned(mover) && w_focus(read, actor_ref, campaign->image, &sys, &focus)
                     && focus != actor_ref->handle && w_goal(campaign, focus, &frame->focus);
        unsigned role = !known ? 0 : frame->focus > W_PARTNER ? 3 : (unsigned)frame->focus;
        w_director_trace(campaign, i, role, known);
        if (!md_owned(mover))
            w_contest(campaign, i, known ? sys : 0, role, &live);
        if (known) {
            w_recognize(campaign, i, sys, focus);
            w_sight(campaign, track, focus);
            if ((frame->focus == W_PLAYER && campaign->down)
                || (frame->focus == W_PARTNER && campaign->peer_down)) {
                (void)w_redirect(campaign, track, sys, focus, 0);
                frame->focus = W_NO_TARGET;
            } else
                frame->flags |= W_FOCUS;
        }
        const WOrders *o = w_orders(campaign, track);
        if (!o)
            return false;
        frame->body = o->row;
        frame->body_epoch = o->epoch;
        frame->parameter = o->parameter;
        memcpy(frame->arms, o->arm, sizeof frame->arms);
        if (sampled)
            w_capture_reaction(campaign, track, frame, &stress, impact);
    }
    WLive end;
    if (!w_live(campaign, actor_ref, &end) || memcmp(&end, &live, sizeof(live))
        || !w_frame_ok(frame))
        return false;
    if ((frame->flags & W_ACTIVE) && track->descent.at)
        track->descent = (WEndTrace){0};
    else if ((frame->flags & (W_DRAINED | W_DEFEAT)) && !(frame->flags & W_HIDDEN) && track->sent
             && (track->phase & (W_ACTIVE | W_DRAINED | W_DEFEAT)))
        w_end_trace(campaign, i, frame->lifetime, &end, track->previous);
    wl_local(campaign, i, &end);
    return true;
}

static bool w_send(const Campaign *campaign, uint16_t type, WHeader *header, size_t width) {
    if (!header->count)
        return true;
    if (!campaign->send || ws.serial == UINT32_MAX)
        return false;
    header->source = campaign->epoch;
    header->destination = campaign->peer_epoch;
    header->scene = campaign->scene;
    header->version = W_VERSION;
    header->serial = ++ws.serial;
    bool ok = campaign->send(type, header, sizeof(*header) + header->count * width,
                             type == W_EDGE || type == W_LIMBS || type == W_PHASE
                                 || type == W_TOTALS || type == W_OBJECTIVE);
    if (ok) {
        ws.tx += header->count;
        if (type == W_EDGE)
            ws.edges += header->count;
    } else
        ws.misses += header->count;
    return ok;
}
