/* Capture keyboard, controller and pointer actions on the current mission list. */
/* Natural controller/keyboard confirmation uses this exact virtual. The
   owner is re-read here and again AFTER the normal list update. No view
   or row pointer is retained. Direct mouse paths that bypass the virtual
   remain normal AC6 actions, never fired a second time by this callback. */
static bool review_on_screen(uint64_t prompt) {
#if defined(_WIN32) && !defined(STORY_TEST)
    return ac_notice_current(prompt);
#else
    return prompt && prompt == atomic_load(&bridge.review_screen);
#endif
}

static bool crew_required(void) {
    return atomic_load(&bridge.library) && callback_now() >= atomic_load(&bridge.crew_until);
}

static void crew_hold(void) {
    atomic_store(&bridge.crew_refused, callback_now());
}

static bool same_list(uint64_t armed, const Menu *menu) {
    return armed && (armed & 255) == menu->mode
           && callback_now() < atomic_load(&bridge.menu_expires)
           && menu->instance == atomic_load(&bridge.list_instance)
           && menu->mask == atomic_load(&bridge.list_mask) && armed == atomic_load(&bridge.armed);
}

static bool record_menu_press(uint64_t armed, const Menu *menu, uint16_t id) {
    if (!id || atomic_load(&bridge.prepared))
        return false;
    if (!same_list(armed, menu)) {
        if (!atomic_load(&bridge.library) || crew_required())
            return false;
        /* AC6 handles input BEFORE the first list update returns. Do not
           let a fast press run the briefing alone. Only the very next
           matching, fully observed visit can claim this short receipt.
           A stale arm must instead expire; never recycle its input. */
        if (!armed && !atomic_load(&bridge.armed)) {
            uint64_t first = (callback_now() << 24) | ((uint64_t)menu->mode << 16) | id;
            atomic_store(&bridge.opening_instance, menu->instance);
            atomic_store(&bridge.opening_mask, menu->mask);
            atomic_store(&bridge.opening, first);
        }
        return true;
    }
    uint64_t press = (armed << 16) | id;
    uint64_t prompt = atomic_load(&bridge.review);
    /* Only an explicit, currently visible backup exception has a
       second notice-bound confirmation. Normal choices need one. */
    if (prompt && (prompt & 0xffffff) == (press & 0xffffff) && review_on_screen(prompt)
        && prompt == atomic_load(&bridge.review) && armed == atomic_load(&bridge.armed))
        press = prompt;
    atomic_store(&bridge.pressed, press);
    return true;
}

static void story_menu_press(uintptr_t view) {
    uintptr_t image = atomic_load(&bridge.image);
    uint64_t armed = atomic_load(&bridge.armed);
    Menu menu;
    if (read_menu(atomic_load(&bridge.read), image, view, &menu)) {
        if (crew_required()) {
            crew_hold();
            return;
        }
        if (record_menu_press(armed, &menu, menu.current))
            return;
    }
    if (atomic_load(&bridge.library)) {
        uint32_t id = unsupported_sortie(atomic_load(&bridge.read), image, view, 0);
        if (id) {
            atomic_store(&bridge.unsupported, id);
            return;
        }
    }
    activate_row(image, view);
}

static void observe_row_action(uintptr_t action, uintptr_t view) {
    if (callback_now() >= atomic_load(&bridge.capture_until))
        return;
    TandemRead read = atomic_load(&bridge.read);
    uintptr_t image = atomic_load(&bridge.image), ctx;
    uint32_t id;
    uint8_t mode;
    if (!read || !story_ptr(read, view, 0, image + STORY_LIST)
        || !story_ptr(read, action, 0, image + STORY_ROW_CLICK) || !GET(action, 8, id)
        || id > UINT16_MAX || !contract((int32_t)id) || !GET(action, 16, ctx)
        || !story_ptr(read, ctx, 0, image + STORY_CONTEXT) || !story_ptr(read, view, 0x1da0, ctx)
        || !GET(ctx, 0x48, mode) || mode > 1)
        return;
    uint64_t row = id | ((uint32_t)(mode + 1) << 16);
    /* A real, already-executing AC6 row is not a highlight. Bind a
       guest's direct click to the invitation visible at that instant.
       The ordinary observation still works for a local host, but an
       unbound row cannot approve a new or different invitation. */
    uint64_t invitation = atomic_load(&bridge.invitation);
    uint64_t armed = atomic_load(&bridge.armed);
    Menu list;
    uintptr_t rows;
    const Contract *entry = contract((int32_t)id);
    if (armed && (armed & 255) == mode + 1u && (invitation & 0xffffffu) == row
        && callback_now() < atomic_load(&bridge.menu_expires) && read_menu(read, image, view, &list)
        && same_list(armed, &list) && list.mode == mode + 1u && (list.mask & bit_for(id)) && entry
        && GET(view, 0xd98, rows)
        && story_ptr(read, rows + 0x308u * list.index[entry - contracts], 0x130, action)
        && atomic_load(&bridge.invitation) == invitation && atomic_load(&bridge.armed) == armed)
        row = invitation;
    atomic_store(&bridge.natural, row);
}

/* Mouse selection can bypass +100. Use the very same receipt as a key
   press, but identify the clicked action in the live view instead of
   trusting the hover cursor. The committed original callback below
   runs with bridge.prepared published and must never be captured. */
static bool capture_list_action(uintptr_t action, uintptr_t view) {
    TandemRead read = atomic_load(&bridge.read);
    uint64_t arm = atomic_load(&bridge.armed);
    uintptr_t image = atomic_load(&bridge.image), rows, context;
    Menu list;
    uint32_t id;
    if (!read || !action || !view || atomic_load(&bridge.prepared)
        || !story_ptr(read, action, 0, image + STORY_ROW_CLICK) || !GET(action, 8, id)
        || id > UINT16_MAX || !id || !read_menu(read, image, view, &list)
        || !GET(view, 0x1da0, context) || !story_ptr(read, action, 16, context)
        || !GET(view, 0xd98, rows))
        return false;
    const Contract *r = contract((int32_t)id);
    if (!r || !(list.mask & bit_for(id))
        || !story_ptr(read, rows + 0x308u * list.index[r - contracts], 0x130, action)
        || atomic_load(&bridge.armed) != arm || atomic_load(&bridge.prepared))
        return false;
    return record_menu_press(arm, &list, (uint16_t)id);
}

static uintptr_t native_row_action(uintptr_t action, uintptr_t result, uintptr_t view) {
    /* The mission list is also reachable via mouse without +100.
       Reject this particular local action through AC6's immediate
       cancel result; do not block Arena, Training or a garage Back. */
    if (result && atomic_load(&bridge.library)) {
        TandemRead read = atomic_load(&bridge.read);
        uintptr_t image = atomic_load(&bridge.image);
        uint32_t id;
        bool missing = crew_required() && read
                       && story_ptr(read, action, 0, image + STORY_ROW_CLICK) && GET(action, 8, id)
                       && id <= UINT16_MAX && contract((int32_t)id);
        uint32_t unknown = missing ? 0 : unsupported_sortie(read, image, view, action);
        if (missing || unknown || capture_list_action(action, view)) {
            if (unknown)
                atomic_store(&bridge.unsupported, unknown);
            else if (missing)
                crew_hold();
#ifdef STORY_TEST
            return result;
#else
            return ((uintptr_t (*)(uintptr_t))(image + 0xd5a190))(result);
#endif
        }
    }
    observe_row_action(action, view);
    typedef uintptr_t (*Action)(uintptr_t, uintptr_t, uintptr_t);
    return ((Action)(atomic_load(&bridge.image) + 0x102a670))(action, result, view);
}
