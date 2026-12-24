/* Retail placement records use list 3. The game can publish the permanent
   inventory much later than the one-shot native pickup and reading page. */
static Event placed_box(const FieldMap *a, unsigned j) {
    page = 0;
    hard_pause = false;
    Event m = box(a, j);
    scene.scene = scene.peer_scene = spec->cell;
    put(TREASURE + 0x40, spec->cell, 4);
    put(STORE + 0x40, 0, 8);
    put(STORE + 0x30, TREASURE, 8);
    put(TREASURE + 0x20, 35, 4);
    return m;
}

static unsigned lid_calls, lid_case;

static uint8_t has_motion(uintptr_t bank, int32_t motion) {
    CHECK(bank == SECOND && motion == 10);
    if (lid_case == 4)
        put(CELL + 0x3b8, 1, 1);
    return lid_case != 3;
}

static void animate_lid(const uintptr_t *pair, int32_t motion) {
    CHECK(!pair[0] && pair[1] == BODY && motion == 10 && visible && claimed == 1);
    ++lid_calls;
    if (lid_case != 5)
        put(BODY + 0x5a4, (unsigned)motion, 4);
}

static void lids(void) {
    retail.animate = animate_lid;
    retail.available = has_motion;
    const FieldMap *a = area_for(4021);
    for (lid_case = 0; lid_case < 10; lid_case++) {
        Event m = placed_box(a, lid_case == 6 ? 1 : 0);
        put(BODY, BASE + G_ACTIVE, 8);
        put(BODY + 0x3d0, 4, 1);
        put(BODY + 0x3d3, 0x10, 1);
        put(BODY + 0x5a4, lid_case == 2 ? 10 : 0, 4);
        put(BODY + 0x658, lid_case == 1 ? 0 : SECOND, 8);
        put(CELL + 0x3b8, 0, 1);
        put(TREASURE + 0x60, lid_case == 7 ? UINT32_MAX : 10, 4);
        lid_calls = 0;
        failed = lid_case == 8; /* inventory not yet published */
        advance();
        if (lid_case == 9)
            put(TREASURE + 0x60, UINT32_MAX, 4);
        CHECK(wire(m));
        advance();
        repeat(5);
        CHECK(claimed == 1 && lid_calls == (lid_case == 0 || lid_case == 5 || lid_case == 8));
        ++m.seq;
        CHECK(wire(m));
        advance();
        CHECK(claimed == 1 && lid_calls <= 1);
    }
    retail.animate = NULL;
    retail.available = NULL;
    puts("Lid: post-consumption only, animation once even before inventory, no repeat on missed "
         "readback.");
}

static void archive_relay(void) {
    const FieldMap *a = area_for(4010);
    uint64_t first_epoch = scene.peer_epoch;
    bool host = scene.host;
    for (unsigned source = 0; source < 4; source++) {
        a = area_for(source >= 2 ? 4200 : 4010);
        unsigned j = source >= 2 ? 0 : source + 2;
        if (source >= 2)
            CHECK(archive_slot(a, j) && boxes[a->box].flag == 4188);
        scene.host = !!(source & 1);
        scene.peer_epoch = scene.epoch + 2;
        placed_box(a, j);
        advance();
        uint64_t sender = scene.epoch;
        /* The first panel opens one frame after a normal poll. */
        visible = 1;
        page = ARCHIVE_HERE;
        put(STORE + 0x30, 0, 8);
        scene.now = (clock_ms += 16);
        field_tick(&scene);
        CHECK(sent == 1 && last.op == OPENED && last.to == sender + 1);
        Event packet = last;
        repeat(2);
        CHECK(sent == 1);
        scene.host = !scene.host;
        scene.peer_epoch = sender;
        placed_box(a, j);
        advance();
        CHECK(scene.epoch == packet.to && !sent && wire(packet));
        page = ARCHIVE_THERE;
        failed = true;
        scene.now = (clock_ms += 16);
        field_tick(&scene);
        CHECK(claimed == 1 && !sent); /* no 65 ms poll delay */
        page |= ARCHIVE_HERE;
        scene.now = (clock_ms += 16);
        field_tick(&scene);
        CHECK(sent == 1 && last.op == TAKEN && last.to == sender && !field_pickups(&scene));
        CHECK(wire(packet)); /* delayed duplicate of the first request */
        repeat(480);
        CHECK(claimed == 1 && sent == 1 && !missing);
        page = 0;
        repeat(24);
        amount(1);
        advance();
        CHECK(claimed == 1 && sent == 2 && last.op == RECEIVED && field_pickups(&scene) == 1);
    }
    scene.host = host;
    scene.peer_epoch = first_epoch;
    puts("PASS native archive timing: either sender, two 16 ms frames, duplicate notice, 34 s read "
         "and late inventory.");
}

static void pending_cases(void) {
    archive_relay();
    unsigned count = 0;
    for (unsigned k = 0; k < sizeof fields / sizeof *fields; k++) {
        const FieldMap *a = fields + k;
        for (unsigned j = 0; j < a->caches; j++) {
            bool archive = archive_slot(a, j);
            Event m = placed_box(a, j);
            advance();
            CHECK(mission.found[j].observed && !sent);
            visible = 1;
            if (archive)
                page = ARCHIVE_HERE;
            advance();
            CHECK(!sent); /* flag and page but ticket still there */
            put(STORE + 0x30, 0, 8);
            advance();
            CHECK(sent == 1 && last.op == OPENED && last.index == j && !field_pickups(&scene));
            m.op = TAKEN;
            m.ttl = 0;
            CHECK(wire(m));
            repeat(40);
            CHECK(sent == 1 && !missing && !field_pickups(&scene));
            amount(1);
            advance();
            CHECK(sent == 1 && field_pickups(&scene) == 1);
            m = placed_box(a, j);
            advance();
            if (archive)
                page = ARCHIVE_THERE;
            failed = true; /* no inventory change yet */
            CHECK(wire(m));
            advance();
            CHECK(claimed == 1 && !sent);
            if (archive)
                page |= ARCHIVE_HERE;
            advance();
            CHECK(sent == 1 && last.op == TAKEN && !field_pickups(&scene));
            repeat(30);
            CHECK(!missing && !field_pickups(&scene) && claimed == 1);
            amount(1);
            advance();
            CHECK(last.op == RECEIVED && field_pickups(&scene) == 1 && claimed == 1);
            ++count;
        }
    }
    const FieldMap *a = area_for(4010);
    for (unsigned j = 2; j <= 3; j++) {
        Event m = placed_box(a, j);
        put(TREASURE + 0x64, spec->button, 4);
        put(TREASURE + 0x5c, 90, 4);
        advance();
        CHECK(wire(m));
        page = ARCHIVE_THERE;
        advance();
        CHECK(!claimed && !mission.found[j].observed);
        CHECK((mission.found[j].proof & (FP_ROW | FP_ACTION | FP_TICKET)) == FP_ROW);
        m = placed_box(a, j);
        advance();
        page = ARCHIVE_THERE;
        hard_pause = true;
        CHECK(wire(m));
        advance();
        CHECK(!claimed && !mission.found[j].offer);
        hard_pause = false;
        page = ARCHIVE_HERE;
        advance();
        CHECK(!claimed);
        m = placed_box(a, j);
        advance();
        visible = 1;
        put(STORE + 0x30, 0, 8);
        advance();
        CHECK(!sent); /* no local archive dialog */
        page = ARCHIVE_THERE;
        advance();
        CHECK(!sent);
        m = placed_box(a, j);
        advance();
        page = ARCHIVE_HERE;
        visible = 1;
        put(STORE + 0x30, 0, 8);
        scene.epoch++;
        advance();
        CHECK(!sent && !claimed);
        m = placed_box(a, j);
        advance();
        page = ARCHIVE_THERE;
        Event action = m;
        action.op = INTERACT;
        action.index = 1;
        action.script = 510;
        action.ttl = 1300;
        CHECK(wire(action));
        advance();
        CHECK(!mission.access[1].other && !claimed && !sent);
        ++m.seq;
        CHECK(wire(m));
        advance();
        CHECK(claimed == 1);
    }
    page = 0;
    hard_pause = false;
    printf(
        "PASS %u placed receipts: separate action and inventory proof; archive-only pause lane.\n",
        count);
}
