/* Identify the active garage page and observe the presentation step. */
/* Garage TopMenu.xml has a Sortie group and a child menu with Missions and
   Replay. Look up the displayed, localized caption IDs on every frame:
   locked commands aren't present and ordinal positions can change. */
static bool resource_is(const uint16_t *text, const char *wanted) {
    for (unsigned i = 0; i < 17; i++) {
        if (text[i] != (uint8_t)wanted[i])
            return false;
        if (!text[i])
            return true;
    }
    return false;
}

/* Observe the page, not the highlighted top-level command. Children
   are identified by the actual captions that AC6 elected to expose.
   Leave no menu pointer in the worker's view of the game. */
static void lobby_page(TandemRead read, uintptr_t image, uintptr_t rows, uintptr_t tail, bool child,
                       uint64_t now) {
    enum StoryLobby place = LOBBY_GARAGE;
    if (child)
        for (uintptr_t p = rows; p < tail; p += 0x308) {
            uint32_t caption;
            if (!story_ptr(read, p, 0, image + STORY_ITEM) || !GET(p, 0x10, caption))
                continue;
            switch (caption) {
                case 102001:
                case 111001:
                case 111003:
                case 111004:
                case 102003:
                    place = LOBBY_DESIGN;
                    break;
                case 103001:
                case 103003:
                    place = LOBBY_STORE;
                    break;
                case 104001:
                case 104003:
                case 104010:
                case 102004:
                    place = LOBBY_SORTIE;
                    break;
                default:
                    continue;
            }
            break;
        }
    atomic_store(&bridge.lobby, (now << 8) | place);
}

enum StoryLobby story_lobby(void) {
    uint64_t view = atomic_load(&bridge.lobby), now = callback_now();
    return view && now >= view >> 8 && now - (view >> 8) < 550 ? (enum StoryLobby)(view & 255)
                                                               : LOBBY_UNKNOWN;
}

static void follow_garage(uintptr_t view, uintptr_t controls) {
    uint64_t ticket = atomic_load(&bridge.garage), now = callback_now();
    if (now >= atomic_load(&bridge.garage_expires))
        ticket = 0;
    StoryGarageHandler after = atomic_load(&extra_garage);
    if (!ticket && !after && !atomic_load(&control.activity) && !atomic_load(&control.held)
        && !atomic_load(&installed))
        return;
    TandemRead read = atomic_load(&bridge.read);
    uintptr_t image = atomic_load(&bridge.image), name, rows, tail;
    uint16_t text[17];
    uint32_t selected;
    if (!read || !menu_idle(read, image, view, STORY_GARAGE) || !GET(view, 0xce0, name)
        || !GET(name, 0, text) || !GET(view, 0xd98, rows) || !GET(view, 0xda0, tail) || !valid(rows)
        || tail <= rows || (tail - rows) % 0x308 || (tail - rows) / 0x308 > 32
        || !GET(view, 0x5c4, selected) || selected >= (tail - rows) / 0x308)
        return;
    unsigned child = resource_is(text, "01_GarageSubMenu");
    bool garage = child || resource_is(text, "01_GarageTopMenu");
    if (!controls || (!garage && !resource_is(text, "01_MainMenu")))
        return;
    /* AC6's own input-enabled predicate. A hidden or covered garage
       must not navigate away while the pilot is editing an assembly. */
#ifndef STORY_TEST
    if (!((uint8_t (*)(uintptr_t))(image + 0xca7aa0))(controls))
        return;
#endif
#if defined(_WIN32) && !defined(STORY_TEST)
    /* In a CO-OP page the stock actions are not visible. Observe their
       parent for pause ownership; never auto-navigate this child. */
    if (ac_parent(view, &rows, &tail)) {
        if (garage)
            lobby_page(read, image, rows, tail, child, now);
        else
            pause_view(read, image, rows, tail, now, false);
        return;
    }
#endif
    if (garage)
        lobby_page(read, image, rows, tail, child, now);
    else
        atomic_store(&bridge.lobby, 0);
    if (!garage) {
        pause_view(read, image, rows, tail, now, true);
        return;
    }
    if (!ticket) {
        if (after)
            after(image, read, view, child != 0);
        return;
    }
    if (atomic_load(&bridge.garage_open[child]) == ticket)
        return;
    unsigned mode = ticket & 255;
    if (mode != MODE_STORY && mode != MODE_REPLAY)
        return;
    uint32_t caption = !child ? 100004u : mode == MODE_STORY ? 104001u : 104003u;
    unsigned index = UINT32_MAX;
    for (unsigned i = 0; i < (tail - rows) / 0x308; i++) {
        uintptr_t item = rows + i * 0x308, action, vt;
        uint32_t id;
        if (!story_ptr(read, item, 0, image + STORY_ITEM) || !GET(item, 0x10, id) || id != caption)
            continue;
        if (index != UINT32_MAX || !GET(item, 0x130, action) || !GET(action, 0, vt)
            || vt < image + 0x3700000 || vt >= image + 0x4cb0000)
            return;
        index = i;
    }
    if (index == UINT32_MAX)
        return;
    if (atomic_load(&bridge.garage_armed[child]) != ticket) {
        atomic_store(&bridge.garage_armed[child], ticket);
        atomic_store(&bridge.garage_after[child], now + 450);
        return;
    }
    if (now < atomic_load(&bridge.garage_after[child]) || ticket != atomic_load(&bridge.garage)
        || !story_ptr(read, view, 0xd98, rows) || !story_ptr(read, view, 0xda0, tail))
        return;
    if (index != selected) {
        if (atomic_exchange(&bridge.garage_moved[child], ticket) != ticket) {
            atomic_store(&bridge.garage_after[child], now + 400);
            move_row(image, view, index);
        }
        return;
    }
    if (child && mode == MODE_STORY && tandem_flag(image, read, 3135) != 1)
        return;
    if (ticket == atomic_load(&bridge.garage)
        && atomic_exchange(&bridge.garage_open[child], ticket) != ticket)
        activate_row(image, view);
}

static void garage_step(uintptr_t view, float dt, uintptr_t controls) {
    typedef void (*Step)(uintptr_t, float, uintptr_t);
    ((Step)(atomic_load(&bridge.image) + STORY_GARAGE_UPDATE))(view, dt, controls);
    follow_garage(view, controls);
}

/* The displayed top-level garage and its child use the XML subclass,
   NOT the generic command view above. Don't run an automatic selection
   here: observation for recovery must have no effect on the pilot's
   cursor, choice, activity, or story. The stock vectors may be hidden
   temporarily by a native CO-OP page. */
static bool hangar_rows(TandemRead read, uintptr_t image, uintptr_t rows, uintptr_t tail,
                        bool child) {
    if (!valid(rows) || tail <= rows || (tail - rows) % 0x308 || (tail - rows) / 0x308 > 16)
        return false;
    unsigned matches = 0;
    for (uintptr_t row = rows; row < tail; row += 0x308) {
        uint32_t id;
        if (!story_ptr(read, row, 0, image + STORY_ITEM) || !GET(row, 0x10, id))
            return false;
        if (!child) {
            if ((row == rows && id != 102002) || id == 102003)
                return false;
            if (id == 100004)
                matches++;
        } else {
            /* Only a Sortie group with the actual Missions action.
               Design, Store and restricted menus do not qualify. */
            if (id == 104001)
                matches++;
            else if (id && id != 104003 && id != 104010 && id != 102004)
                return false;
        }
    }
    return matches == 1;
}

static void xml_observe(uintptr_t view, uintptr_t controls) {
    uint64_t now = callback_now();
    bool wanted = now < atomic_load(&control.hangar.lease);
    if (!controls || !atomic_load(&installed)
        || (!wanted && !atomic_load(&control.activity) && !atomic_load(&control.held)))
        return;
    TandemRead read = atomic_load(&bridge.read);
    uintptr_t image = atomic_load(&bridge.image), name, rows, tail;
    uint16_t text[17];
    uint32_t count, focus;
    uint8_t closing;
    if (!read || !GET(view, 0xce0, name) || !GET(name, 0, text))
        return;
    bool child = resource_is(text, "01_GarageSubMenu");
    bool garage = wanted && (child || resource_is(text, "01_GarageTopMenu"));
    if (!garage && !resource_is(text, "01_MainMenu"))
        return;
    if (!menu_idle(read, image, view, STORY_GARAGE_XML) || !story_ptr(read, view, 0x60, 1)
        || !GET(view, 0x258, closing) || closing || !GET(view, 0xd98, rows)
        || !GET(view, 0xda0, tail) || !GET(view, 0x5c0, count) || !count || count > 16
        || !valid(rows) || tail <= rows || tail - rows != count * 0x308u || !GET(view, 0x5c4, focus)
        || focus >= count || !control_local(read, image))
        return;
    bool plain = true;
#if defined(_WIN32) && !defined(STORY_TEST)
    if (!((uint8_t (*)(uintptr_t))(image + 0xca7aa0))(controls))
        return;
    plain = !ac_parent(view, &rows, &tail);
#endif
    if (garage) {
        if (hangar_rows(read, image, rows, tail, child))
            atomic_fetch_or(&control.hangar.controller, child ? HANGAR_SUB : HANGAR_NAMED);
    } else
        pause_view(read, image, rows, tail, now, plain);
}

static void xml_step(uintptr_t view, float dt, uintptr_t controls) {
    typedef void (*Step)(uintptr_t, float, uintptr_t);
    ((Step)(atomic_load(&bridge.image) + STORY_GARAGE_UPDATE))(view, dt, controls);
    xml_observe(view, controls);
}
