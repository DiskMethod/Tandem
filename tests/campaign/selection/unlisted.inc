static void content_selection_test(void) {
    menus(0, 0);
    select_rig(0);
    atomic_store(&bridge.library, true);
    const uintptr_t view = (uintptr_t)active->view, action = (uintptr_t)active->lambda[0];
    assert(!unsupported_sortie(memory, IMAGE, view, action));
    put32(active->rows[0], 0x98, 2063);
    put32(active->lambda[0], 8, 2063);
    assert(!unsupported_sortie(memory, IMAGE, view, action)); /* not offered */
    active->ids[0] = 2063;
    unsigned prior = active->launches;
    assert(unsupported_sortie(memory, IMAGE, view, action) == 2063);
    assert(unsupported_sortie(memory, IMAGE, view, 0) == 2063);
    story_menu_press(view);
    assert(atomic_exchange(&bridge.unsupported, 0) == 2063 && active->launches == prior);
    assert(native_row_action(action, 17, view) == 17);
    assert(atomic_exchange(&bridge.unsupported, 0) == 2063 && active->launches == prior);
    put32(active->rows[0], 0x98, 9201);
    put32(active->lambda[0], 8, 9201);
    active->ids[0] = 9201;
    assert(!unsupported_sortie(memory, IMAGE, view, action)
           && !unsupported_sortie(memory, IMAGE, view, 0));
    reset();
    puts("Content: unknown listed sortie canceled on both input paths, not a stale row or "
         "training.");
}
