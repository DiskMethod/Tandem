/* The briefing has a distinct confirmation, separate from the mission list. */
/* The preparation list is not the mission list. Its first action owns a
   captured mission ID. Leave Repeat Briefing, Assembly and AC Data alone.
   A real user confirmation or an automatic opening both consume this
   ticket; a load warning or explicit "No" must not cause another click. */
static uintptr_t preparation_click(uintptr_t action, uintptr_t out, uintptr_t view) {
    uint64_t expected = atomic_load(&bridge.prepared);
    if (expected && is_node(action, 0x39c2560) && node_u32(action, 8) == (uint16_t)expected)
        atomic_store(&bridge.clicked, expected);
    typedef uintptr_t (*Click)(uintptr_t, uintptr_t, uintptr_t);
    return ((Click)(atomic_load(&bridge.image) + 0x1021560))(action, out, view);
}

#include "campaign/progress/retire_reader.h"
#include "campaign/selection/back_reader.h"

/* Observe the final local action after the briefing prompt. Never dispatch it again. */
static void local_launch(uintptr_t action) {
    uint64_t expected = atomic_load(&bridge.prepared);
    bool ours = expected && is_node(action, 0x390c100) && node_u32(action, 8) == (uint16_t)expected;
    ((void (*)(uintptr_t))(atomic_load(&bridge.image) + 0xd56c60))(action);
    if (ours && atomic_load(&bridge.prepared) == expected)
        atomic_store(&bridge.confirmed, expected);
}

static void follow_preparation(uintptr_t view, uintptr_t controls) {
    /* Only this callback owns a live preparation screen. Never issue a
       synthetic Esc to a dialog, a child editor or another process. */
    if (atomic_load(&bridge.back_task)) {
        back_step(view, controls);
        return;
    }
    uint64_t expected = atomic_load(&bridge.prepared), now = callback_now();
    if (!expected)
        return;
    uintptr_t image = atomic_load(&bridge.image), rows, end, action;
    TandemRead read = atomic_load(&bridge.read);
    uint32_t id, cursor, owner;
    uint8_t replay;
    int32_t training;
    if (!read || !story_ptr(read, view, 0, image + 0x39c23f8) || !GET(view, 0x3bfc, id)
        || id != (uint16_t)expected || !GET(view, 0x3bfa, replay) || replay > 1
        || replay + 1u != ((expected >> 16) & 255) || !GET(view, 0x3c00, training) || training > 0)
        return;
    atomic_store(&bridge.prepare_view, expected);
    atomic_store(&bridge.preparing_at, now);
    if (atomic_load(&bridge.prompt) != expected || atomic_load(&bridge.clicked) == expected
        || now >= atomic_load(&bridge.can_prompt))
        return;
    if (!controls || !menu_idle(read, image, view, 0x39c23f8) || !GET(view, 0x5c4, cursor) || cursor
        || !GET(view, 0xd98, rows) || !GET(view, 0xda0, end) || !valid(rows)
        || (end - rows != 0x308 * 3 && end - rows != 0x308 * 4)
        || !story_ptr(read, rows, 0, image + STORY_ITEM) || !GET(rows, 0x130, action)
        || !story_ptr(read, action, 0, image + 0x39c2560) || !GET(action, 8, owner) || owner != id
#ifndef STORY_TEST
        || !((uint8_t (*)(uintptr_t))(image + 0xca7aa0))(controls)
#endif
    ) {
        atomic_store(&bridge.prompt_after, now + 700);
        return;
    }
    if (now >= atomic_load(&bridge.prompt_after) && atomic_load(&bridge.prompt) == expected
        && atomic_load(&bridge.prepared) == expected
        && atomic_exchange(&bridge.clicked, expected) != expected)
        activate_row(image, view);
}

static void preparation_step(uintptr_t view, float dt, uintptr_t controls) {
    typedef void (*Step)(uintptr_t, float, uintptr_t);
    ((Step)(atomic_load(&bridge.image) + 0x1020760))(view, dt, controls);
    follow_preparation(view, controls);
}
