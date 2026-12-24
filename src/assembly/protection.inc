/* Mirror the native death protections without entering game code or
   touching the serialized assembly transaction from a damage callback. */
#include "game/vital.h"

enum { PROTECT_TERMINAL = 143, PROTECT_PILOT = 235, PA_STATE = 1100, GRAB_TYPE = 0x3819560 };

static uint64_t state_hint(uint16_t state) {
    return UINT64_C(15) << (4 * (state % 15 + (state != 0)));
}

/* Several states share a packed nibble. Use it only to rule out a match; require the live, unmasked
 * record for confirmation. */
static bool effect_state(TandemRead read, uintptr_t actor, uint16_t a, uint16_t b, bool *active) {
    uintptr_t list, head, node;
    uint64_t mask, check;
    if (!pointer(read, actor, 0x308, &list) || !GET(list, 0x28, mask) || !GET(list, 8, head))
        return false;
    *active = false;
    if (mask & (state_hint(a) | state_hint(b))) {
        node = head;
        for (unsigned i = 0; node && i < 256; ++i) {
            uint32_t flags;
            uintptr_t row, next;
            uint16_t state;
            if (!GET(node, 0x64, flags) || !GET(node, 0x38, next) || next == node)
                return false;
            if (!(flags & 0x800c0003u)) {
                if (!GET(node, 8, row) || !GET(row, 0x15e, state))
                    return false;
                if (state == a || state == b) {
                    *active = true;
                    break;
                }
            }
            node = next;
        }
        if (node && !*active)
            return false;
    }
    return points_to(read, actor, 0x308, list) && points_to(read, list, 8, head)
           && GET(list, 0x28, check) && check == mask;
}

bool assembly_protected(uintptr_t image, TandemRead read, uintptr_t actor) {
    uintptr_t manager, player, modules, data, model, flags, grab;
    uint32_t guard;
    bool protected_state;
    if (!read || !valid(image) || !points_to(read, actor, 0, image + AC6_PLAYER_TYPE)
        || !pointer(read, image, AC6_CHARS_RVA, &manager)
        || !pointer(read, manager, 0xa5a0, &player) || !pointer(read, actor, 0x320, &modules)
        || !pointer(read, modules, 0, &data) || !points_to(read, data, 0, image + VITAL_TYPE)
        || !points_to(read, data, 8, actor) || !GET(data, 0x384, guard) || (guard & 0x1fu))
        return true;
    /* Native hit processing may independently ignore state 143 on a
       specially flagged hit. In that case AC6 must still decide itself. */
    if (!effect_state(read, actor, PROTECT_TERMINAL,
                      player == actor ? PROTECT_PILOT : PROTECT_TERMINAL, &protected_state)
        || protected_state)
        return true;
    if (!pointer(read, actor, 0x80, &model) || !pointer(read, model, 0xc8, &flags)
        || !GET(flags, 0x20, guard) || (guard & 2) || !GET(modules, 0x90, grab))
        return true;
    if (grab) {
        int32_t held;
        if (!points_to(read, grab, 0, image + GRAB_TYPE) || !points_to(read, grab, 8, actor)
            || !GET(grab, 0x10, held) || held != -1)
            return true;
    }
    return !points_to(read, manager, 0xa5a0, player) || !points_to(read, actor, 0x320, modules)
           || !points_to(read, modules, 0, data) || !points_to(read, data, 8, actor)
           || !points_to(read, modules, 0x90, grab);
}
