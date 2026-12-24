#ifndef TANDEM_CAMPAIGN_NAME_H
#define TANDEM_CAMPAIGN_NAME_H

#include "ui/squad.h"
#include <string.h>

/* The save format accepts 16 uppercase letters, digits, spaces or hyphens.
   A suggested name behaves like selected text. Backspace edits it in place. */
static const char campaign_keys[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -\b";

static inline void campaign_name_input(CampaignUi *draft, uint64_t down, uint64_t now) {
    CampaignKeys *keys = &draft->keys;
    const uint64_t erase = UINT64_C(1) << (sizeof campaign_keys - 2);
    uint64_t pressed = down & ~keys->held;
    keys->held = down;
    if (!keys->active) {
        /* Don't type the key that opened the menu or was held on refocus. */
        keys->active = true;
        return;
    }
    if (!(down & erase))
        keys->repeat_at = 0;
    else if (pressed & erase)
        keys->repeat_at = now + 360;
    else if (keys->repeat_at && now >= keys->repeat_at) {
        pressed |= erase;
        keys->repeat_at = now + 65;
    }
    for (unsigned i = 0; campaign_keys[i]; i++) {
        if (!(pressed & (UINT64_C(1) << i)))
            continue;
        char ch = campaign_keys[i];
        size_t n = strlen(draft->name);
        if (ch == '\b') {
            if (n)
                draft->name[n - 1] = 0;
        } else {
            if (ch == ' ' && (!n || draft->suggested || draft->name[n - 1] == ' '))
                continue;
            if (draft->suggested) {
                memset(draft->name, 0, sizeof draft->name);
                n = 0;
            }
            if (n + 1 < TL_NAME)
                draft->name[n] = ch;
        }
        draft->suggested = false;
    }
}
#endif
