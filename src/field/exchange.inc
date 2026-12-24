/* Exchange interaction facts, never inventory or a direct reward request. */
static bool cache_op(unsigned op) {
    return op == OPENED || op == RECEIVED || op == TAKEN;
}

static bool archive_slot(const FieldMap *a, unsigned i) {
    return a && i < a->caches && boxes[a->box + i].key >> 28 == 4;
}

static bool valid_scope(const Campaign *campaign) {
    return mission.area && mission.epoch == campaign->epoch && mission.peer == campaign->peer_epoch
           && mission.room == campaign->room && mission.area->mission == campaign->mission
           && mission.scene == campaign->scene;
}

static bool queue(const Campaign *campaign, unsigned op, unsigned index, unsigned script,
                  unsigned ttl) {
    if (mission.seq == UINT32_MAX)
        return false;
    Event note = {.to = campaign->peer_epoch,
                  .book = FIELD_CATALOG,
                  .seq = mission.seq + 1,
                  .task = (uint16_t)campaign->mission,
                  .op = (uint8_t)op,
                  .index = (uint8_t)index,
                  .script = (uint16_t)script,
                  .ttl = (uint16_t)ttl};
    if (!campaign->send(TC_FIELD, &note, sizeof(note), true))
        return false;
    ++mission.seq;
    return true;
}

bool field_receive(const Campaign *campaign, const TcHead *header, const void *data) {
    if (!data || !header || header->kind != TC_FIELD || header->reliable != 1)
        return false;
    if (header->bytes == sizeof(GeometryReceipt))
        return geometry_receive(campaign, header, data);
    if (header->bytes != sizeof(Event))
        return false;
    if (!input.enabled || !valid_scope(campaign) || !field_scope(campaign)
        || campaign->peer_epoch != header->epoch || campaign->mission != header->mission
        || campaign->peer_scene != header->scene)
        return true;
    Event e;
    memcpy(&e, data, sizeof(e));
    if ((story_paused() || !mission.engaged)
        && !(cache_op(e.op) && archive_slot(mission.area, e.index)
             && story_archive_window(campaign)))
        return true;
    if (e.book != FIELD_CATALOG || !e.seq || e.to != campaign->epoch || e.task != campaign->mission)
        return false;
    if (e.seq <= mission.ack)
        return true;
    const FieldMap *a = mission.area;
    if ((e.op == INTERACT || e.op == ACCESS_ACK || e.op == ACCESS_END) && e.index < a->n
        && button(e.script) >= 0 && (e.op != ACCESS_END || e.script == 510 || e.script == 515)
        && (e.op == INTERACT ? (e.ttl && e.ttl <= ACCESS_MS) : !e.ttl)) {
        Key *k = &input.point[e.index];
        Press *r = mission.access + e.index;
        uint64_t id = mark(mission.ticket, e.script);
        if (e.op == INTERACT) {
            uint8_t bit = button_bit(e.script);
            if (!(r->seen_scripts & bit)) {
                r->seen_scripts |= bit;
                r->other = id;
                atomic_store(&k->expires, campaign->now + e.ttl);
                atomic_store(&k->request, id);
            }
            if (r->other == id)
                r->reply = true; /* never re-arm a superseded or expired input */
        } else if (r->local == id && r->attempts) {
            r->answered = true; /* no more button notices, NOT success */
            if (!r->acknowledged)
                r->acknowledged = campaign->now;
            if (e.op == ACCESS_END && r->confirmed != id) {
                r->confirmed = id;
                if (campaign->report)
                    campaign->report("field.peer-end", e.index, e.script, campaign->mission);
            }
        }
    } else if (cache_op(e.op) && !e.script && e.index < a->caches
               && (e.op == OPENED ? (e.ttl && e.ttl <= PICKUP_MS) : !e.ttl)) {
        Found *f = &mission.found[e.index];
        if (e.op == OPENED) {
            if (!f->offer) {
                f->offer = campaign->now + e.ttl;
                /* The map gives the second log page a short head start
                   before holding it. Do not spend that time waiting for
                   the ordinary treasure poll, or accelerate duplicates. */
                if (archive_slot(a, e.index))
                    mission.refresh = 0;
            }
            f->reply = true;
            f->provisional = false;
        } else if (f->offers) {
            /* A consumed local pickup stops repeats, not a claim that
               the award has been written to the permanent inventory. */
            if (e.op == TAKEN)
                f->accepted = true;
            else
                f->answered = true;
        }
    } else
        return false;
    mission.ack = e.seq;
    return true;
}
