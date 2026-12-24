#ifndef TANDEM_CIRCUIT_READER_H
#define TANDEM_CIRCUIT_READER_H

static const TdCircuit *circuit_for(const Area *area, unsigned input) {
    if (area)
        for (const TdCircuit *p = td_circuits; p->area; p++)
            if (p->area == area->mst && p->input == input)
                return p;
    return NULL;
}

/* The terminal 4:1008 and the machine's 4:5 are not the same wait.
   Operand 1.0 is present. 0.0 is its inverse, NOT another positive
   effect. It can be true immediately on a copy missing the switch.
   Never dispatch an AI order, set a character effect or fill a meter.
   This is exclusively for a reviewed local registration and slot, not
   any other reader of the same effect, condition group or timer. */
static bool circuit_read(uintptr_t node, uintptr_t event, uintptr_t caller) {
    uint64_t token;
    if ((caller != MOMENT_FIRST && caller != MOMENT_POLL) || !bridge_alive(&token))
        return false;
    const Area *area = bridge_area(token);
    if (!area)
        return false;
    for (const TdCircuit *p = td_circuits; p->area; p++) {
        if (area->mst != p->area || !node || !is_node(node, 0x3878e50)
            || node_u32(node, 0x38) != p->effect || node_u8(node, 0x28) || node_u8(node, 0x29) != 1
            || node_u8(node, 0x3c) || node_u8(node, 0x44) || node_u32(node, 0x30)
            || (node_u32(node, 0x34) & 65535u) != 65535 || (node_u8(node, 0x24) & 1)
            || local_id(area, node_u32(node, 0x2c)) != p->actor)
            continue;
        TandemRead read = atomic_load(&bridge.read);
        uint32_t map, id;
        uint16_t slot;
        uint32_t mode = node_u32(node, 0x40);
        if (!read || (mode && mode != 0x3f800000) || !GET(event, 0x88, map) || !map_key(area, map)
            || !GET(event, 0x28, id) || local_id(area, id) != p->event || !GET(event, 0x2c, slot)
            || slot != p->slot)
            continue;
        if (caller == MOMENT_POLL && node_u8(node, 0x19) != (mode ? 0 : 254))
            return false;
        CircuitReceipt *r = bridge.circuits + (p - td_circuits);
        volatile uint8_t *answer = (volatile uint8_t *)(node + 0x18);
        if (atomic_load(&bridge.active) != token)
            return true;
        if (!mode) {
            /* Never alter either leg of the local timed OR. */
            if (*answer & 1)
                atomic_store(&r->inverse, token);
            return true;
        }
        if (*answer & 1) {
            /* A retained result of our own cannot become a source. */
            if (atomic_load(&r->used) != token && atomic_load(&r->seen) != token) {
                atomic_store(&r->at, callback_now());
                atomic_store(&r->seen, token);
            }
            return true;
        }
        uint64_t permit = token;
        if (atomic_load(&r->seen) != token && callback_now() < atomic_load(&r->until)
            && atomic_load(&bridge.active) == token
            && atomic_compare_exchange_strong(&r->approved, &permit, 0)
            && atomic_exchange(&r->used, token) != token)
            *answer |= 1;
        return true;
    }
    return false;
}
#endif
