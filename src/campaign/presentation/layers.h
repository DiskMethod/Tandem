#ifndef TANDEM_MENU_LAYERS_H
#define TANDEM_MENU_LAYERS_H

/* Identify the named layer through the ordered tree, not by comparing literal pointers or searching
 * movie text. */
static bool reading_layer(TandemRead read, uintptr_t manager, const char *name) {
    uintptr_t head, at;
    if (!GET(manager, 0xa0, head) || !GET(head, 8, at))
        return false;
    for (unsigned depth = 0; depth < 20 && at != head; depth++) {
        uint8_t nil;
        uintptr_t key;
        if (!GET(at, 0x19, nil) || nil || !GET(at, 0x28, key))
            return false;
        for (unsigned j = 0;; j++) {
            uint16_t actual;
            if (j >= 24 || !GET(key, 2 * j, actual))
                return false;
            if (actual != (uint8_t)name[j]) {
                if (!GET(at, actual < (uint8_t)name[j] ? 0x10 : 0, at))
                    return false;
                break;
            }
            if (!actual)
                return story_ptr(read, manager, 0xa0, head) && story_ptr(read, at, 0x28, key);
        }
    }
    return false;
}
#endif
