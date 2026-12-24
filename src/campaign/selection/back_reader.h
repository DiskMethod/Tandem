#ifndef TANDEM_STORY_BACK_READER_H
#define TANDEM_STORY_BACK_READER_H

/* The briefing's Back action is distinct from row confirmation. Recognize only the ordinary return
 * to the parent list. */
enum { PREPARE_TABLE = 0x39c23f8, PREPARE_BACK = 0xd3dd80 };

static const struct {
    uint32_t at;
    uint64_t word;
} back_abi[] = {{0xd3f4b0, 0x48018b4808498b48ULL}, {0xd3dd80, 0x834820ec83485340ULL},
                {0xd3dd93, 0x48000018f8898b48ULL}, {0xd3ddae, 0x30244c8d48c03345ULL},
                {0xd3ddbf, 0x8b48cb8b48038b48ULL}, {0x1021640, 0x8348531024548948ULL},
                {0xc87d10, 0x43c74805107f4fe9ULL}};

static bool back_pending(uint64_t key, uint64_t now) {
    return key && atomic_load(&installed) && key == atomic_load(&bridge.order)
           && key == atomic_load(&bridge.withdraw) && key == atomic_load(&bridge.back_task)
           && !atomic_load(&bridge.prepared) && !atomic_load(&bridge.permit_order)
           && key != atomic_load(&bridge.confirmed) && key != atomic_load(&bridge.issued)
           && key != atomic_load(&bridge.back_issued) && now < atomic_load(&bridge.back_until);
}
#ifdef STORY_TEST
static void preparation_back(uintptr_t image, uintptr_t view);
#else
static void preparation_back(uintptr_t image, uintptr_t view) {
    ((void (*)(uintptr_t))(image + PREPARE_BACK))(view);
}
#endif

/* Source the ID, list mode and first action from THIS screen. No
   selection index is changed. A valid child may be on any of its rows.
   Never borrow a previous view across a tick, including a reload. */
static bool back_owner(TandemRead read, uintptr_t image, uintptr_t view, uint64_t key) {
    uintptr_t parent, context, rows, end, action;
    uint32_t mission, owner, cursor;
    int32_t training;
    uint8_t replay, mode, closing;
    if (!menu_idle(read, image, view, PREPARE_TABLE) || !GET(view, 0x258, closing) || closing
        || !story_ptr(read, view, 0x18f8, 0) || !GET(view, 0x3bfc, mission)
        || mission != (uint16_t)key || !GET(view, 0x3bfa, replay) || replay > 1
        || replay + 1u != ((key >> 16) & 255) || !GET(view, 0x3c00, training) || training > 0
        || !GET(view, 0x4e8, parent) || !valid(parent) || parent < 16
        || !story_ptr(read, parent - 16, 0, image + STORY_LIST)
        || !GET(parent - 16, 0x1da0, context) || !story_ptr(read, context, 0, image + STORY_CONTEXT)
        || !GET(context, 0x48, mode) || mode != replay || !GET(view, 0xd98, rows)
        || !GET(view, 0xda0, end) || !valid(rows) || end < rows
        || (end - rows != 0x308 * 3 && end - rows != 0x308 * 4) || !GET(view, 0x5c4, cursor)
        || cursor >= (end - rows) / 0x308 || !story_ptr(read, rows, 0, image + STORY_ITEM)
        || !GET(rows, 0x130, action) || !story_ptr(read, action, 0, image + 0x39c2560)
        || !GET(action, 8, owner) || owner != mission)
        return false;
    return story_ptr(read, view, 0x4e8, parent) && story_ptr(read, view, 0xd98, rows)
           && story_ptr(read, parent - 16, 0x1da0, context);
}

static void back_step(uintptr_t view, uintptr_t controls) {
    uint64_t key = atomic_load(&bridge.back_task);
    uintptr_t image = atomic_load(&bridge.image);
    TandemRead read = atomic_load(&bridge.read);
    if (!back_pending(key, callback_now()) || !read || !controls
        || !back_owner(read, image, view, key) || !control_local(read, image))
        return;
    for (unsigned i = 0; i < sizeof back_abi / sizeof *back_abi; i++) {
        uint64_t word;
        if (!GET(image, back_abi[i].at, word) || word != back_abi[i].word)
            return;
    }
    if (!story_ptr(read, image, PREPARE_TABLE + 0xd0, image + PREPARE_BACK)
        || !story_ptr(read, image, PREPARE_TABLE + 0xb8, image + 0x1021640)
        || !story_ptr(read, image, PREPARE_TABLE + 0xc0, image + 0xc87860))
        return;
#ifndef STORY_TEST
    if (!((uint8_t (*)(uintptr_t))(image + 0xca7aa0))(controls))
        return;
#endif
    if (!back_pending(key, callback_now()) || !back_owner(read, image, view, key))
        return;
    uint64_t empty = 0;
    if (!atomic_compare_exchange_strong(&bridge.back_issued, &empty, key))
        return;
    if (atomic_load(&bridge.back_task) != key || atomic_load(&bridge.order) != key
        || atomic_load(&bridge.withdraw) != key || atomic_load(&bridge.issued) == key
        || callback_now() >= atomic_load(&bridge.back_until))
        return;
    preparation_back(image, view);
    /* A request transfers control to the game. Do not reuse the view. Wait for a list or garage
     * update to confirm success. */
    atomic_store(&bridge.back_outcome, key);
}
#endif
