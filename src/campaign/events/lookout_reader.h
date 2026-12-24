/* Read only. The scan starts on ONE authored observer in a repeated
   event, not on the player and not on the entire 5200 group. See
   the compiled registration table; a visual-only alias is not a scan.
   Observe the native predicate BEFORE any sharing. The inverse wait
   refreshes a held scan, but cannot create a new one on its own. */
static void lookout_observe(uintptr_t node, uintptr_t event, uintptr_t caller) {
    uint64_t token;
    if ((caller != MOMENT_FIRST && caller != MOMENT_POLL) || !bridge_alive(&token))
        return;
    const Area *area = bridge_area(token);
    const TDDetector *rule = td_detector(bridge_mission(token));
    if (!area || !rule || rule->area != area->mst || !node || !is_node(node, 0x3878e50)
        || node_u32(node, 0x38) != (uint32_t)rule->predicate || node_u8(node, 0x28)
        || node_u8(node, 0x29) != 1 || node_u8(node, 0x3c) || node_u8(node, 0x44)
        || node_u32(node, 0x30) || (node_u32(node, 0x34) & 65535u) != 65535
        || (node_u8(node, 0x24) & 1))
        return;
    TandemRead read = atomic_load(&bridge.read);
    uint16_t slot;
    uint32_t map, raw;
    if (!read || !GET(event, 0x88, map) || !map_key(area, map) || !GET(event, 0x28, raw)
        || local_id(area, raw) != rule->event || !GET(event, 0x2c, slot))
        return;
    unsigned lo = 0, hi = rule->count;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (rule->observers[mid].slot < slot)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo >= rule->count || lo >= TD_OBSERVERS || rule->observers[lo].slot != slot
        || local_id(area, node_u32(node, 0x2c)) != rule->observers[lo].entity)
        return;
    uint32_t expect = node_u32(node, 0x40);
    if (expect != 0 && expect != 0x3f800000)
        return;
    bool present = (node_u8(node, 0x18) & 1) != 0;
    uint64_t now = callback_now();
    if (!expect) {
        if (atomic_load(&bridge.lookout[lo].token) != token
            || now >= atomic_load(&bridge.lookout[lo].until))
            return;
        present = !present;
    }
    if (token != atomic_load(&bridge.active))
        return;
    if (!present) {
        atomic_store(&bridge.lookout[lo].token, 0);
        return;
    }
    atomic_store(&bridge.lookout[lo].until, now + 145);
    atomic_store(&bridge.lookout[lo].token, token);
}

static uint64_t lookout_read(uint64_t token) {
    uint64_t live, now = callback_now(), out = 0;
    if (!bridge_alive(&live) || token != live)
        return 0;
    const TDDetector *rule = td_detector(bridge_mission(token));
    if (!rule)
        return 0;
    for (unsigned j = 0; j < rule->count && j < TD_OBSERVERS; j++)
        if (atomic_load(&bridge.lookout[j].token) == token
            && now < atomic_load(&bridge.lookout[j].until))
            out |= UINT64_C(1) << j;
    return token == atomic_load(&bridge.active) ? out : 0;
}
