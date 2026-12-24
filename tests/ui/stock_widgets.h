/* Native menu fixtures. Every object is local. */
static unsigned labels, cleanups, view_ends, formatted;
static bool invalid_child;
static uint16_t title_result[80], stock_version[48];
static uintptr_t title_ref;

static AcWidget *lookup_widget(uintptr_t info, AcWidget *out, const char *key, ...) {
    CHECK(info == view + TITLE_INFO && (uintptr_t)key == IMAGE_BASE + TITLE_APP);
    title_ref = (uintptr_t)out;
    return out;
}

static uint8_t verify_widget(uintptr_t w) {
    return w == view + TITLE_INFO || (w == title_ref && !invalid_child);
}

static void label_widget(uintptr_t w, const uint16_t *line) {
    CHECK(w == title_ref + 8);
    size_t n = width(line, 80);
    CHECK(n && n < 80);
    memcpy(title_result, line, (n + 1) * 2);
    labels++;
}

static void clear_widget(uintptr_t w) {
    CHECK(w == title_ref + 0x28);
    cleanups++;
}

static void end_widget(uintptr_t w) {
    CHECK(w == title_ref);
    title_ref = 0;
    view_ends++;
}

static AcText *format_app(uintptr_t owner, AcText *out) {
    CHECK(owner == (uintptr_t)manager_mem);
    *out = (AcText){.literal = stock_version};
    return out;
}

static void drop_pair(AcPair *p) {
    CHECK(p->value.literal == stock_version);
    formatted++;
}

static void title_stamp_test(void) {
    widgets = (AcWidgets){lookup_widget, verify_widget, label_widget, clear_widget,
                          end_widget,    format_app,    drop_pair};
    memset(memory, 0, sizeof memory);
    setq(view, 0, IMAGE_BASE + TITLE_VIEW);
    setq(view, TITLE_INFO, IMAGE_BASE + 0x38e6d40);
    setq(view, TITLE_MODEL, (uintptr_t)manager_mem);
    atomic_store(&features, AC_VERSION);
    mounts[AC_TITLE].view = view;
    ac_text(stock_version, 48, "App Ver. 90");
    online = true;
    title_after(view);
    CHECK(!labels && !cleanups);
    online = false;
    clock_ms += 510;
    title_after(view);
    CHECK(labels == 1 && cleanups == 1 && view_ends == 1);
    CHECK(equal16(title_result, TANDEM_LABEL "   App Ver. 90"));
    title_after(view);
    CHECK(labels == 1);
    ac_text(stock_version, 48, "Version 190");
    clock_ms += 2510;
    title_after(view);
    CHECK(labels == 2 && equal16(title_result, TANDEM_LABEL "   Version 190"));
    invalid_child = true;
    clock_ms += 2510;
    title_after(view);
    invalid_child = false;
    CHECK(labels == 2 && cleanups == 3 && view_ends == 3 && formatted == 2);
    stock_version[0] = 10;
    clock_ms += 510;
    title_after(view);
    CHECK(labels == 2 && formatted == 3);
    memset(stock_version, 1, sizeof stock_version);
    clock_ms += 510;
    title_after(view);
    CHECK(labels == 2 && formatted == 4 && cleanups == 5 && view_ends == 5);
    mounts[AC_TITLE].view = 0;
    clock_ms += 510;
    title_after(view);
    CHECK(cleanups == 5);
}

static _Alignas(8) uint8_t hud_view[HUD_CONTROLS + 16], controls[HUD_COUNT + 16], node[0x500];
static uintptr_t root_ui = (uintptr_t)hud_view, pool = (uintptr_t)controls, uid = (uintptr_t)node;
static unsigned locked, starting, ending, badges, steps, current_frame_count = 104;
static AcPointer point;
static uint16_t text_of_ally[AC_LABEL];
static int32_t meters;

static uintptr_t lock_provider(void) {
    return root_ui;
}

static uintptr_t lock_movie(uintptr_t handle, unsigned flags) {
    CHECK(!locked && handle == root_ui + 16 && flags == UINT32_MAX);
    locked = 1;
    return 0;
}

static uintptr_t unlock_movie(uintptr_t handle) {
    CHECK(locked && handle == root_ui + 16);
    locked = 0;
    return 0;
}

static void appear(uintptr_t at) {
    CHECK(locked && at == uid + 8);
    starting++;
}

static void disappear(uintptr_t at) {
    CHECK(locked && at == uid + 8);
    ending++;
}

static void init_label(AcText *label) {
    static const uint16_t blank[1] = {0};
    label->literal = blank;
    label->wide.capacity = 7;
}

static void metadata(uint64_t *fields, uintptr_t value) {
    CHECK(!value);
    fields[0] = 125;
}

static void symbol(uintptr_t at, const AcIcon *icon) {
    CHECK(locked && at == uid + 0x3d0 && icon->frame == 103 && icon->id == -1
          && icon->metadata[0] == 125 && icon->group == 32);
    badges++;
}

static unsigned num_frames(uintptr_t at) {
    CHECK(locked && at == uid + 0x400);
    return current_frame_count;
}

static void present_marker(uintptr_t at, const AcMarkerInput *in, float dt) {
    CHECK(locked && dt > 0 && at == uid && *in->scale == 1 && !in->distance[0]);
    meters = in->distance[1];
    point = *in->position;
    const AcText *t = &in->label;
    CHECK(t->wide.length < AC_LABEL);
    if (t->wide.length) {
        CHECK(!t->literal && t->wide.capacity == AC_LABEL - 1
              && !t->wide.contents.data[t->wide.length]);
        memcpy(text_of_ally, t->wide.contents.data, 2 * (t->wide.length + 1));
    } else
        text_of_ally[0] = 0;
    steps++;
}

static void hud(void) {
    contact_after(root_ui, .016f);
    CHECK(!locked);
}

static void hud_update(void) {
    CHECK(!sample(51, false));
    hud();
}

static void borrowed_marker_slots(void) {
    /* The mocks assert the exact clip chosen on *every* call, including
       hide. No objective may be hidden when it claims our old slot. */
    static _Alignas(8) uint8_t spare[0x500];
    uintptr_t primary = uid, other = (uintptr_t)spare;
    memcpy(spare, node, sizeof spare);
    for (unsigned i = 0; i < HUD_LIMIT; i++) {
        size_t offset = HUD_POOL + i * sizeof(AcHudSlot);
        for (unsigned j = 0; j < HUD_LIMIT; j++) {
            setq(pool, HUD_POOL + j * sizeof(AcHudSlot), 0);
            setq(pool, HUD_POOL + j * sizeof(AcHudSlot) + 8, view);
        }
        setq(pool, offset, primary);
        setq(pool, offset + 8, 0);
        unsigned hide = ending, shown = starting;
        hud_update();
        CHECK(starting == shown + 1 && tracker.clip == primary && ending == hide);
        CHECK(ac_meter.contact_slot == i + 1);
        /* Reassignment and acquisition must happen in the same update,
           even when the only free control is earlier in the pool. */
        size_t next = HUD_POOL + ((i + 1) % HUD_LIMIT) * sizeof(AcHudSlot);
        setq(pool, offset + 8, view);
        setq(pool, next, other);
        setq(pool, next + 8, 0);
        uid = other;
        hud();
        CHECK(starting == shown + 2 && tracker.clip == other && ending == hide);
        CHECK(ac_meter.contact_slot == (i + 1) % HUD_LIMIT + 1);
        setq(pool, offset + 8, 0);
        hud();
        CHECK(starting == shown + 2 && tracker.clip == other && ending == hide);
        /* A closing clip is still in use. A second, aliased slot is not
           an independent control. Neither can be borrowed or hidden. */
        setq(pool, offset, other);
        setq(pool, next + 16, 1);
        hud();
        CHECK(!tracker.owner && ending == hide);
        CHECK(!ac_meter.contact_slot);
        setq(pool, next + 16, 0);
        setq(pool, next + 8, view);
        hud();
        CHECK(!tracker.owner && ending == hide);
        setq(pool, offset, primary);
        uid = primary;
        hud();
        CHECK(tracker.clip == primary && starting == shown + 3);
        panel_mark = MARK_ABSENT;
        hud_update();
        CHECK(ending == hide + 1);
        panel_mark = MARK_VISIBLE;
    }
    memset(controls + HUD_POOL, 0, HUD_LIMIT * sizeof(AcHudSlot));
    setq(pool, HUD_LAST, primary);
    puts("Ally pool: 32 placements, native takeover, immediate handover, sticky selection and "
         "alias refusal.");
}

static void contact_test(void) {
    hud_ops =
        (AcHud){lock_provider, lock_movie, unlock_movie, appear,         disappear,    init_label,
                metadata,      symbol,     num_frames,   present_marker, camera_marker};
    setq(root_ui, 0, IMAGE_BASE + HUD_VIEW);
    setq(root_ui, HUD_CONTROLS, pool);
    setq(pool, HUD_COUNT, HUD_LIMIT);
    setq(pool, HUD_LAST, uid);
    setq(uid, 8, IMAGE_BASE + 0x38e0e10);
    setq(uid, 0x3d0, IMAGE_BASE + 0x38e0208);
    static const unsigned off[] = {0x10, 0x78, 0x110, 0x1a8, 0x2c0, 0x3d8, 0x4a0};
    for (unsigned i = 0; i < 7; i++) {
        setq(uid, off[i], IMAGE_BASE + HUD_MOVIE);
        setq(uid, off[i] + 0x40, pool);
        setd(uid, off[i] + 0x48, 74);
        setq(uid, off[i] + 0x50, uid + off[i]);
    }
    core.features = AC_LISTS | AC_TOAST | AC_CONTACT;
    atomic_store(&features, core.features);
    TandemState local = {0};
    CandidateIdentity partner = {0};
    c.state = &local;
    c.guest = &partner;
    c.peer_xyz[0] = 138000;
    c.synced = true;
    c.mission = 2010;
    c.world = true;
    c.linked = true;
    c.down = c.peer_down = false;
    panel_quiet = false;
    panel_cue = CUE_BOARD_LIFT;
    CHECK(!sample(52, false));
    CHECK(core.frame.ally.until > clock_ms);
    const AcAlly *a = &core.frame.ally;
    CHECK(a->meters == 138 && a->shorten && equal16(a->name, "Osprey  AP: 52%"));
    panel_mark = MARK_VISIBLE;
    online = true;
    hud();
    CHECK(!starting);
    online = false;
    current_frame_count = 103;
    hud();
    CHECK(!starting);
    current_frame_count = 104;
    setq(pool, HUD_COUNT, 31);
    hud();
    CHECK(!starting);
    setq(pool, HUD_COUNT, 32);
    setq(pool, HUD_LAST + 8, uid);
    hud();
    hud();
    CHECK(!starting && ac_meter.occupied == 1);
    setq(pool, HUD_LAST + 8, 0);
    setq(pool, HUD_LAST + 16, 1);
    hud();
    CHECK(!starting);
    setq(pool, HUD_LAST + 16, 0);
    setd(uid, 0x2c0 + 0x48, 0);
    hud();
    CHECK(!starting);
    setd(uid, 0x2c0 + 0x48, 74);
    hud();
    CHECK(starting == 1 && !ending && badges == 1 && steps == 1);
    CHECK(meters == 138 && equal16(text_of_ally, "Osprey  AP: 52%") && fabsf(point.x - 748.8f) < .1f
          && fabsf(point.y - 468.8f) < .1f && point.radians > 6.28f);
    panel_mark = MARK_OFFSCREEN;
    panel_angle = 90;
    hud_update();
    CHECK(starting == 1 && point.x == 1749 && fabsf(point.y - 540) < .1f
          && fabsf(point.radians - 1.5707963f) < .0001f && ac_meter.directions == 1);
    clock_ms += 2000;
    hud_update();
    CHECK(!text_of_ally[0] && !ending);
    panel_rear = true;
    panel_angle = -175;
    hud_update();
    CHECK(equal16(text_of_ally, "REAR"));
    dev.tag = TAG_FULL;
    hud_update();
    CHECK(equal16(text_of_ally, "REAR: Osprey  AP: 52%"));
    dev.tag = TAG_AUTO;
    panel_ap = 50;
    hud_update();
    CHECK(equal16(text_of_ally, "REAR: Osprey  AP: 1%"));
    CHECK(!squad_compact(&core, &(WingPanel){.mark = MARK_OFFSCREEN, .compact = true}, clock_ms));
    setq(pool, HUD_LAST + 8, view);
    hud();
    CHECK(!ending && ac_meter.occupied == 2);
    setq(pool, HUD_LAST + 8, 0);
    hud();
    CHECK(starting == 2 && badges == 2);
    clock_ms += 175;
    hud();
    hud();
    CHECK(ending == 1);
    hud_update();
    CHECK(starting == 3);
    dev.tag = TAG_HIDDEN;
    hud_update();
    CHECK(!a->until && ending == 2);
    dev.tag = TAG_AUTO;
    panel_mark = MARK_ABSENT;
    hud_update();
    CHECK(starting == 3);
    panel_mark = MARK_VISIBLE;
    hud_update();
    CHECK(starting == 4);
    panel_reader = true;
    hud_update();
    CHECK(ending == 3 && !a->until);
    panel_reader = false;
    panel_quiet = true;
    hud_update();
    CHECK(!a->until);
    panel_quiet = false;
    c.down = true;
    hud_update();
    CHECK(!a->until);
    c.down = false;
    c.peer_down = true;
    hud_update();
    CHECK(!a->until);
    c.peer_down = false;
    c.mission = 9100;
    hud_update();
    CHECK(!a->until);
    c.mission = 2010;
    c.synced = false;
    hud_update();
    CHECK(!a->until);
    c.synced = true;
    hud_update();
    CHECK(a->until && starting == 5);
    CHECK(!sample(51, true));
    hud();
    CHECK(!a->until && ending == 4);
    c.linked = false;
    hud_update();
    CHECK(!a->until);
    /* Real dual-clock playback: the foreground renders every frame;
       pose delivery intermittently crosses 450 ms. On the slower
       PC an observer has to clear borrowed engine pointers. Neither
       event invalidates the independent, fresh camera projection. */
    c.linked = true;
    c.synced = true;
    c.peer_mission = c.mission;
    c.scene = c.peer_scene = 123;
    c.engine = false;
    GuestSeat pin = {0};
    partner.handle = 42;
    c.pin = &pin;
    panel_ap = 4817;
    panel_mark = MARK_OFFSCREEN;
    panel_rear = true;
    panel_angle = 180;
    hud_update();
    unsigned start = starting;
    for (unsigned i = 0; i < 10; i++) {
        c.guest = NULL;
        c.pin = NULL;
        CHECK(!sample(166, false));
        hud();
        CHECK(a->until && starting == start);
        c.guest = &partner;
        c.pin = &pin;
        c.synced = false;
        c.tag_gap = true;
        CHECK(!sample(339, false));
        hud();
        CHECK(a->until && starting == start);
        c.synced = true;
        c.tag_gap = false;
        hud_update();
        CHECK(a->until && starting == start);
    }
    CHECK(equal16(text_of_ally, "REAR"));
    c.synced = false;
    c.tag_gap = true;
    CHECK(!sample(761, false));
    hud();
    CHECK(!a->until);
    c.synced = true;
    c.tag_gap = false;
    hud_update();
    CHECK(a->until);
    c.synced = false;
    c.tag_gap = true;
    partner.handle++;
    hud_update();
    CHECK(!a->until);
    c.synced = true;
    c.tag_gap = false;
    hud_update();
    CHECK(a->until);
    c.guest = NULL;
    c.pin = NULL;
    c.peer_scene++;
    hud_update();
    CHECK(!a->until);
    c.guest = &partner;
    c.pin = &pin;
    c.synced = true;
    c.tag_gap = false;
    c.peer_scene = c.scene;
    panel_mark = MARK_VISIBLE;
    panel_rear = false;
    borrowed_marker_slots();
    c.guest = NULL;
    c.pin = NULL;
    panel_mark = MARK_ABSENT;
    puts("Ally display: 10 mixed engine/observer interruptions; no label restart, stale handle or "
         "cell crossover.");
    for (int i = -180; i <= 180; i++) {
        AcPointer p;
        ContactMark mark = {.angle = i};
        CHECK(position_marker(&p, &mark, MARK_OFFSCREEN));
        CHECK(p.x >= 170.99f && p.x <= 1749.01f && p.y >= 215.99f && p.y <= 774.01f);
    }
    CHECK(!position_marker(&point, &(ContactMark){.u = NAN}, MARK_VISIBLE));
    CHECK(!position_marker(&point, &(ContactMark){.v = -1}, MARK_VISIBLE));
    CHECK(!position_marker(&point, &(ContactMark){.angle = 181}, MARK_OFFSCREEN));
    AcFrame f = {0};
    CHECK(ac_ally(&f, "<M>\n12", 12, UINT32_MAX, UINT32_MAX, true, 44));
    CHECK(equal16(f.ally.name, "(M) 12  AP: 100%"));
    CHECK(ac_ally(&f, NULL, 20, 0, 0, true, 44) && equal16(f.ally.name, "Pilot")
          && !f.ally.shorten);
    CHECK(ac_ally(&f, "P", 24, 100, 99, true, 44) && equal16(f.ally.name, "P"));
    CHECK(!ac_ally(&f, "Too far", 250001, 35, 100, true, 80) && !f.ally.until);
    puts("Native controls: live AppVersion suffix, stock slot ownership, 361 bearings, stale "
         "contact and flight gates.");
}
