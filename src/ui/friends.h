#ifndef TANDEM_FRIEND_PICKER_H
#define TANDEM_FRIEND_PICKER_H

/* One picker model for the native commands and F2. The Steam worker owns
   the completed roster. Never copy an index into a connection without its
   matching identity. Directories are local navigation, not invitations. */
enum { FRIEND_BRANCHES = 5, FRIEND_LEAF = 5 * TC_FRIEND_PAGE };

_Static_assert(TC_FRIEND_LIMIT <= FRIEND_LEAF * 5 * 5 * 5 * 5, "unreachable directory depth");
_Static_assert(CO_ROWS >= FRIEND_BRANCHES + 2, "last wingman, five ranges, back");

typedef struct {
    unsigned start, count, width;
    bool ranges, pinned;
} FriendSlice;

static unsigned friend_index(const WingLink *link, unsigned position) {
    if (position >= link->count || position >= TC_FRIEND_LIMIT)
        return TC_FRIEND_LIMIT;
    return link->by_name ? link->by_name[position] : position;
}

static FriendSlice friend_child(FriendSlice parent, unsigned i) {
    unsigned a = parent.count * i / FRIEND_BRANCHES, b = parent.count * (i + 1) / FRIEND_BRANCHES;
    return (FriendSlice){.start = parent.start + a,
                         .count = b - a,
                         .width = TC_FRIEND_PAGE,
                         .ranges = b - a > FRIEND_LEAF};
}

/* At most five pages in a name range. A previous partner at the top of
   the directory is a separate row, not an out-of-order range boundary. */
static FriendSlice friend_slice(CoMenu *menu, const WingLink *link) {
    FriendBrowser *b = &menu->friends;
    unsigned count = link->online && link->count <= TC_FRIEND_LIMIT ? link->count : 0;
    if (!b->all) {
        unsigned n = link->playing <= count ? link->playing : 0;
        /* A multi-page filter needs space for Show All as well as both
           page commands, heading and Back in the nine-row native list. */
        return (FriendSlice){.count = n,
                             .width = n > TC_FRIEND_PAGE ? TC_FRIEND_PAGE - 1 : TC_FRIEND_PAGE};
    }
    FriendSlice span = {.count = count, .width = TC_FRIEND_PAGE, .ranges = count > FRIEND_LEAF};
    const WingFriend *first = wing_friend(link, friend_index(link, 0));
    if (span.ranges && first && first->id && first->id == link->previous) {
        span.pinned = true;
        span.start++;
        span.count--;
    }
    for (unsigned j = 0; j < b->depth; j++) {
        if (!span.ranges || j >= sizeof b->branch / sizeof *b->branch
            || b->branch[j] >= FRIEND_BRANCHES) {
            b->depth = j;
            menu->offset = menu->cursor = 0;
            break;
        }
        span = friend_child(span, b->branch[j]);
    }
    return span;
}

static void friend_reset_rows(CoMenu *menu) {
    menu->offset = menu->cursor = 0;
    memset(menu->choice, 0, sizeof menu->choice);
}

static bool turn(CoMenu *menu, const WingLink *link, bool forward) {
    if (!menu_friends(menu))
        return false;
    FriendSlice span = friend_slice(menu, link);
    if (span.ranges || span.count <= span.width)
        return false;
    unsigned last = ((span.count - 1) / span.width) * span.width;
    unsigned pos = menu->offset / span.width * span.width;
    friend_reset_rows(menu);
    if (forward)
        menu->offset = pos >= last ? 0 : pos + span.width;
    else
        menu->offset = !pos ? last : pos - span.width;
    return true;
}

bool menu_friend_back(CoMenu *menu, const WingLink *link) {
    FriendBrowser *b = &menu->friends;
    if (!menu_friends(menu) || !b->all)
        return false;
    friend_reset_rows(menu);
    (void)friend_slice(menu, link);
    if (b->depth) {
        unsigned path = b->branch[--b->depth];
        FriendSlice parent = friend_slice(menu, link);
        menu->cursor = path + (unsigned)parent.pinned;
    } else {
        b->all = false;
        FriendSlice home = friend_slice(menu, link);
        if (b->saved_offset < home.count)
            menu->offset = b->saved_offset / home.width * home.width;
        unsigned remaining = home.count - menu->offset;
        menu->cursor = remaining < home.width ? remaining : home.width;
    }
    return true;
}

static void friend_navigate(CoMenu *menu, const WingLink *link, MenuChoice a) {
    FriendBrowser *b = &menu->friends;
    if (!link->online || link->peer.id || !menu_friends(menu))
        return;
    if (a.op == CHOICE_ALL_FRIENDS && !b->all) {
        *b = (FriendBrowser){.all = true, .saved_offset = menu->offset};
        friend_reset_rows(menu);
    } else if (a.op == CHOICE_NAMES && b->all && a.arg < FRIEND_BRANCHES) {
        FriendSlice span = friend_slice(menu, link);
        if (!span.ranges || b->depth >= sizeof b->branch / sizeof *b->branch)
            return;
        FriendSlice next = friend_child(span, a.arg);
        const WingFriend *first = wing_friend(link, friend_index(link, next.start));
        if (!first || !a.identity || first->id != a.identity)
            return;
        b->branch[b->depth++] = a.arg;
        friend_reset_rows(menu);
    }
}

/* Keep range captions short in both UIs. Clip on complete UTF-8
   boundaries and allow room for surrogate pairs in AC6's label. */
static void friend_prefix(char out[48], const char *s) {
    unsigned n = 0, units = 0;
    while (s[n] && n < 40) {
        unsigned char ch = (unsigned char)s[n];
        if ((ch & 0xc0) != 0x80) {
            units += ch >= 0xf0 ? 2 : 1;
            if (units > 12)
                break;
        }
        ++n;
    }
    while (n && ((unsigned char)s[n] & 0xc0) == 0x80)
        --n;
    memcpy(out, s, n);
    if (s[n]) {
        memcpy(out + n, "\xe2\x80\xa6", 3);
        n += 3;
    }
    out[n] = 0;
}

static void friend_row(CoMenu *menu, WingPanel *panel, const WingLink *link, unsigned i) {
    const WingFriend *p = wing_friend(link, i);
    if (!p || !p->id || (!menu->friends.all && !p->playing))
        return;
    const char *presence = p->playing ? "In AC6" : p->online ? "Online" : "Offline";
    char detail[60];
    FILL(detail, "%s%s", p->id == link->previous ? "Last wingman: " : "", presence);
    row(menu, panel, p->name, detail, CHOICE_PICK, i, p->id);
}

static void friend_draw(CoMenu *menu, WingPanel *panel, const WingLink *link, MenuChoice old,
                        bool pad) {
    FriendSlice span = friend_slice(menu, link);
    bool all = menu->friends.all;
    unsigned n = span.count, w = span.width;
    if (!n || span.ranges)
        menu->offset = 0;
    else
        menu->offset = ((menu->offset < n ? menu->offset : n - 1) / w) * w;
    panel->friend_pages = span.ranges ? 1 : (n + w - 1) / w;
    panel->friend_page = menu->offset / w + 1;
    panel->pages = panel->friend_pages > 1;
    FILL(panel->head, "%s", menu->page == WING_HOST ? "Select wingman" : "Select host");
    const char *caption = all ? "All friends" : "Playing AC6";
    bool available =
        link->online && (link->count || link->last_list) && !(link->scanning && !link->count);
    if (!link->online)
        FILL(panel->summary, "Steam offline");
    else if (!available)
        FILL(panel->summary, "Checking Steam friends...");
    else if (!n)
        FILL(panel->summary, "%s", all ? "No Steam friends listed" : "No friends in AC6");
    else if (span.ranges)
        FILL(panel->summary, "All friends");
    else if (panel->pages)
        FILL(panel->summary, "%s: %u of %u", caption, panel->friend_page, panel->friend_pages);
    else
        FILL(panel->summary, "%s", caption);
    if (span.ranges) {
        if (span.pinned)
            friend_row(menu, panel, link, friend_index(link, 0));
        for (unsigned j = 0; j < FRIEND_BRANCHES; j++) {
            FriendSlice child = friend_child(span, j);
            const WingFriend *first = wing_friend(link, friend_index(link, child.start));
            const WingFriend *last =
                wing_friend(link, friend_index(link, child.start + child.count - 1));
            if (!first || !last)
                continue;
            char left[48], right[48], label[96], detail[60];
            friend_prefix(left, first->name);
            friend_prefix(right, last->name);
            FILL(label, "%s  -  %s", left, right);
            FILL(detail, "Names %u - %u", child.start + 1, child.start + child.count);
            row(menu, panel, label, detail, CHOICE_NAMES, j, first->id);
        }
    } else {
        for (unsigned j = menu->offset; j < n && j < menu->offset + w; j++) {
            unsigned pos = j + span.start;
            friend_row(menu, panel, link, all ? friend_index(link, pos) : pos);
        }
    }
    /* Even when Steam reports nobody in AC6, private or invisible
       friends must still be reachable by intentional manual selection. */
    unsigned fallback = panel->rows;
    if (!all && available)
        row(menu, panel, "Show all friends", "", CHOICE_ALL_FRIENDS, 0, 0);
    row(menu, panel, "Back", "", CHOICE_OPEN, WING_HOME, 0);
    if (old.op == CHOICE_PICK) {
        menu->cursor = fallback;
        for (unsigned j = 0; j < panel->rows; j++)
            if (menu->choice[j].op == CHOICE_PICK && menu->choice[j].identity == old.identity) {
                menu->cursor = j;
                break;
            }
    } else if (old.op == CHOICE_ALL_FRIENDS && available && !all && menu->cursor)
        menu->cursor = fallback;
    if (!link->online)
        FILL(panel->hint, "Connect to Steam to select a friend.");
    else if (!available)
        FILL(panel->hint, "Waiting for Steam to return your friends list.");
    else if (span.ranges)
        FILL(panel->hint, "Choose a range of Steam names to find your wingman.");
    else if (!all && (!n || menu->cursor == fallback))
        FILL(panel->hint,
             "If Steam doesn't show your friend playing AC6, choose Show all friends.");
    else if (panel->pages)
        FILL(panel->hint, "%s",
             pad ? "Use left and right to change pages."
                 : "Use left and right or click the page arrows.");
    else
        FILL(panel->hint, "Both pilots must select each other. Playing AC6 does not mean hosting.");
}
#endif
