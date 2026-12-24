static void native_start_button(unsigned side, unsigned request, unsigned advance) {
    select_rig(side);
    Fixture *f = active;
    put32(f->manager, 0xd0, request);
    put64(f->root, 0x70, 77);
    before_menu(memory, IMAGE, (uintptr_t)f->manager, (uintptr_t)f->root, &owned, clock_ms);
    put32(f->manager, 0xd0, 0);
    ptr(f->root, 0x68, f->misc);
    put64(f->root, 0x70, 77 + advance);
    manage_menu(memory, IMAGE, (uintptr_t)f->manager, (uintptr_t)f->root, &owned, clock_ms);
    save_rig();
}
