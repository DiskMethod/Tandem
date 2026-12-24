/* The same 70 logical cases used with the independent retail CPU group
   reader, now driven through the complete two-state-machine handoff. */
static bool phrase_probe(unsigned peer, const PilotPhrase *p, unsigned bits, unsigned fault,
                         bool initial) {
    select_rig(peer);
    const Area *a = story_map(active->c.mission);
    assert(a && a->mst == p->mst && bridge.active);
    uint8_t (*nodes)[0x60] = active->phrase;
    uint8_t (*group)[0x20] = active->moment_group;
    memset(active->phrase, 0, sizeof active->phrase);
    memset(active->moment_group, 0, sizeof active->moment_group);
    uint8_t *event = active->sensor_event, *node = nodes[9];
    const InputRule *r = sensors + a->input + p->first;
    ptr(event, 0x38, group[0]);
    put32(event, 0x28, story_map_base(a) + p->event);
    put16(event, 0x2c, 0);
    put32(event, 0x88, key(a));
    put8(group[0], 0, p->group);
    ptr(group[0], 8, nodes[0]);
    ptr(nodes[0], 8, nodes[p->either ? p->count : 1]);
    for (unsigned j = 0; j < p->count; j++) {
        const InputRule *row = r + j;
        uint8_t *leaf = nodes[j];
        assert(story_phrase(row));
        /* Direct leaf relays would let different pilots satisfy the AND. */
        assert(run_probe(a, p->first + j, (bits >> j) & 1) == !!(bits & (1u << j)));
        put8(leaf, 0x19, j && p->either ? p->either : p->group);
        put8(leaf, 0x18, (bits >> j) & 1);
        if (!j) {
            bool area = row->kind == REGION;
            put64(leaf, 0, IMAGE + (area ? 0x387bf20 : 0x3877540));
            put8(leaf, 0x29, 1);
            put32(leaf, 0x2c, row->test * 10000);
            put32(leaf, 0x38, story_map_base(a) + row->object);
            put32(leaf, 0x44, area ? 0x3f800000 : row->threshold);
            if (!area)
                put32(leaf, 0x48, 0x3f800000);
        } else {
            put64(leaf, 0, IMAGE + 0x3879f00);
            put32(leaf, 0x28, story_map_base(a) + row->object);
            put32(leaf, 0x34, (row->test / 4) * 10000);
            put8(leaf, 0x40, row->test % 4);
            if (j + 1 < p->count)
                ptr(leaf, 8, nodes[j + 1]);
        }
    }
    if (p->either) {
        ptr(group[0], 16, group[1]);
        put8(group[1], 0, p->either);
        ptr(group[1], 8, nodes[1]);
        uint8_t *ref = nodes[p->count];
        put64(ref, 0, IMAGE + 0x3877028);
        put8(ref, 0x19, p->group);
        put8(ref, 0x29, 1);
        put32(ref, 0x2c, UINT32_MAX);
        put8(ref, 0x18, !!(bits & ~1u));
    }
    bool positive = (bits & 1) && (bits & ~1u);
    put64(node, 0, IMAGE + 0x3877028);
    put8(node, 0x29, 1);
    put32(node, 0x2c, p->group);
    put8(node, 0x18, 0xe0 | positive);
    switch (fault) {
        case 1:
            ptr(event, 0x38, NULL);
            break;
        case 2:
            ptr(group[0], 8, NULL);
            break;
        case 3:
            put8(nodes[1], 0x24, 1);
            break;
        case 4:
            put32(nodes[1], 0x28, 0);
            break;
        case 5:
            ptr(nodes[p->count - 1], 8, nodes[1]);
            break;
        case 6:
            put8(nodes[0], 0x19, 12);
            break;
        case 7:
            put32(nodes[0], 0x38, 0);
            break;
        case 8:
            put8(node, 0x24, 3);
            break;
        case 9:
            put16(event, 0x2c, 1);
            break;
        case 10:
            put8(node, 0x18, 0xe1);
            break;
        case 11:
            put8(nodes[1], 0x40, 43);
            break;
        case 12:
            put32(nodes[1], 0x34, 12345);
            break;
    }
    (void)phrase_observe((uintptr_t)node, (uintptr_t)event, initial ? MOMENT_FIRST : MOMENT_POLL);
    assert((node[0x18] & 0xfe) == 0xe0);
    save_rig();
    return (node[0x18] & 1) != 0;
}

static void phrase_flight(uint16_t id) {
    flight(id);
    for (unsigned i = 0; i < 2; i++) {
        rigs[i].c.synced = true;
        rigs[i].c.guest = &rigs[i].guest;
    }
}

static void combined_test(void) {
    unsigned runs = 0, splits = 0, relays = 0, unknowns = 0;
    for (unsigned k = 0; k < sizeof(pilot_phrases) / sizeof(*pilot_phrases); k++) {
        const PilotPhrase *p = pilot_phrases + k;
        unsigned id = 0;
        for (unsigned j = 0; j < CONTRACTS; j++)
            if (areas[contracts[j].area].mst == p->mst)
                id = contracts[j].id;
        assert(id);
        for (unsigned j = 1; j < p->count; j++) {
            unsigned t = 1u << j;
            const unsigned left[] = {1, t, 0, t | 1, 1, 0, 0}, right[] = {t, 1, t | 1, 0, 0, t, 0};
            for (unsigned n = 0; n < 7; n++) {
                phrase_flight(id);
                ++runs;
                bool x = n == 3, y = n == 2;
                assert(phrase_probe(0, p, left[n], 0, true) == x);
                assert(phrase_probe(1, p, right[n], 0, true) == y);
                spin(3);
                assert(rigs[0].out.hit[p->first] == (x ? j : 0));
                assert(rigs[1].out.hit[p->first] == (y ? j : 0));
                if (n < 2)
                    splits++;
                if (x || y) {
                    unsigned other = x;
                    put32(rigs[other].vital, 0x278, 0);
                    assert(!phrase_probe(other, p, 0, 0, false)); /* target no longer present */
                    put32(rigs[other].vital, 0x278, 90);
                    assert(phrase_probe(other, p, 0, 0, false));
                    assert(!phrase_probe(other, p, 0, 0, false));
                    spin(2);
                    assert(!rigs[other].out.hit[p->first]);
                    ++relays;
                } else {
                    assert(!phrase_probe(0, p, left[n], 0, false));
                    assert(!phrase_probe(1, p, right[n], 0, false));
                }
            }
        }
        for (unsigned fault = 1; fault <= 12; fault++) {
            phrase_flight(id);
            /* Bad evidence cannot suppress a genuine native result, but
               it is not published even if a missing list returned true. */
            assert(phrase_probe(0, p, fault == 10 ? 0 : 3, fault, true));
            spin(3);
            assert(!rigs[0].out.hit[p->first]);
            assert(!phrase_probe(1, p, 0, 0, true));
            unknowns++;
        }
        phrase_flight(id);
        assert(phrase_probe(0, p, 3, 0, true));
        spin(3);
        StoryFrame f = rigs[0].out;
        assert(frame_valid(&f) && f.hit[p->first] == 1);
        f.hit[p->first + 1] = 1;
        assert(!frame_valid(&f));
        f.hit[p->first + 1] = 0;
        f.hit[p->first] = p->count;
        assert(!frame_valid(&f));
        f.hit[p->first] = 1;
        f.level[p->first / 64] |= UINT64_C(1) << (p->first % 64);
        assert(!frame_valid(&f));
        assert(!phrase_probe(1, p, 0, 1, true)); /* first registration, empty graph */
        assert(!phrase_probe(1, p, 0, 0, true)); /* replacement registration */
        assert(!phrase_probe(1, p, 0, 0, false));
        phrase_flight(id);
        assert(phrase_probe(0, p, 3, 0, true));
        spin(50);
        assert(!rigs[0].out.hit[p->first] && !phrase_probe(1, p, 0, 0, true));
    }
    assert(runs == 70 && splits == 20 && relays == 20 && unknowns == 36);
    printf("Complete pilot phrases: %u cases, %u split checks excluded, %u complete relays, %u "
           "malformed groups ignored; no echo.\n",
           runs, splits, relays, unknowns);
}
