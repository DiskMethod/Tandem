static void install_test(void) {
    assert((uintptr_t)rigs + sizeof rigs <= IMAGE || (uintptr_t)rigs >= IMAGE + 0x7000000);
    reset();
    select_rig(0);
    deny_slot = story_slots[2].slot;
    assert(!story_install(IMAGE, memory) && !hook_mask && !installed);
    deny_slot = 0;
    assert(story_install(IMAGE, memory) && hook_mask == (UINT64_C(1) << STORY_SLOTS) - 1);
    assert(story_install(IMAGE, memory));
    story_uninstall();
    assert(!hook_mask && !installed);
    assert(story_install(IMAGE, memory));
    puts("dispatch: preflight, partial rollback, repeat install and teardown");
}
