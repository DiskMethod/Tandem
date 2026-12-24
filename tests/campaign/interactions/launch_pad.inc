static void load_pad(void) {
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = &rigs[i];
        f->c.scene = f->c.peer_scene = 0x0a000000;
        f->c.synced = true;
        f->c.guest = &f->guest;
        f->guest.actor = (uintptr_t)f->helper;
        put64(f->target, 0, IMAGE + 0x3833bb8);
        put64(f->target, 8, 20 + i);
        put32(f->target, 0x90, 5);
        ptr(f->target, 0x320, f->modules);
        ptr(f->modules, 0x1b0, f->component);
        ptr(f->modules, 0, f->vital);
        ptr(f->vital, 0x28, f->keys);
        ptr(f->keys, 0x68, f->label);
        put32(f->label, 0, 10000010);
        ptr(f->modules, 0x68, f->body);
        put64(f->body, 0, IMAGE + AC6_PHYSICS_TYPE);
        ptr(f->body, 8, f->target);
        put64(f->component, 0, IMAGE + 0x381c2f8);
        ptr(f->component, 8, f->target);
        put64(f->component, 0x10, IMAGE + 0x381c2c8);
        ptr(f->component, 0x18, f->target);
        put64(f->component, 0x20, IMAGE + 0x38d0158);
        ptr(f->component, 0x28, f->component + 0x10);
        put32(f->component, 0x30, 120);
        put32(f->component, 0x38, 120);
        put8(f->component, 0x3e, 1);
    }
}

static inline void prepare_pad(void) {
    flight(2010);
    load_pad();
}
