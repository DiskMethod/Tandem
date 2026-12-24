/* Only the transport worker owns Steam's interface and its single live
   friend picker. Enumerate a bounded slice per turn, never on the render
   thread. The native UI and F2 see the same completed snapshot throughout
   a refresh, never a half-filled page. Neither large array goes on a stack. */
enum { ROSTER_BATCH = 128, ROSTER_KEYS = TC_FRIEND_LIMIT * 2 };

_Static_assert(TC_FRIEND_LIMIT < UINT16_MAX && !(ROSTER_KEYS & (ROSTER_KEYS - 1)), "roster index");

static struct {
    WingFriend row[TC_FRIEND_LIMIT];
    uint16_t seen[ROSTER_KEYS], order[TC_FRIEND_LIMIT];
    unsigned total, cursor, count;
    uint64_t previous;
} roster_scan;

static struct {
    WingFriend extra[TC_FRIEND_LIMIT - TC_FRIENDS];
    uint16_t by_name[TC_FRIEND_LIMIT];
} roster_page;

static void roster_clear(WingLink *link) {
    link->count = link->playing = link->hosting = 0;
    link->scanning = false;
    link->last_list = 0;
    link->overflow = NULL;
    link->by_name = NULL;
}

/* Steam may reorder entries during enumeration. A duplicated ID must
   not create two choices or make two different presence queries. */
static bool roster_unique(uint64_t id) {
    if (!id || id == api.self || id == UINT64_MAX)
        return false;
    uint32_t hash = (uint32_t)(id ^ (id >> 32));
    hash ^= hash >> 16;
    hash *= 0x9e3779b1u;
    hash ^= hash >> 16;
    unsigned slot = hash & (ROSTER_KEYS - 1);
    while (roster_scan.seen[slot]) {
        if (roster_scan.row[roster_scan.seen[slot] - 1].id == id)
            return false;
        slot = (slot + 1) & (ROSTER_KEYS - 1);
    }
    roster_scan.seen[slot] = (uint16_t)(roster_scan.count + 1);
    return true;
}

/* Do not alter display text or depend on AC6's process locale. Names
   identical after ASCII folding always have the same ID tie-break. */
static unsigned roster_fold(unsigned char c) {
    return c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c;
}

static int roster_compare(const void *left, const void *right) {
    const WingFriend *a = &roster_scan.row[*(const uint16_t *)left];
    const WingFriend *b = &roster_scan.row[*(const uint16_t *)right];
    if (a->id == b->id)
        return 0;
    if (a->id == roster_scan.previous)
        return -1;
    if (b->id == roster_scan.previous)
        return 1;
    for (unsigned i = 0; i < sizeof a->name; i++) {
        unsigned x = roster_fold((unsigned char)a->name[i]);
        unsigned y = roster_fold((unsigned char)b->name[i]);
        if (x != y)
            return x < y ? -1 : 1;
        if (!x)
            break;
    }
    return a->id < b->id ? -1 : 1;
}

static unsigned roster_bucket(const WingFriend *friend_info) {
    if (friend_info->opening)
        return 0;
    if (friend_info->playing)
        return 1;
    if (friend_info->id == roster_scan.previous)
        return 2;
    return friend_info->online ? 3 : 4;
}

static void roster_publish(WingLink *link) {
    unsigned n = roster_scan.count, offset[5] = {0};
    roster_scan.previous = link->previous;
    /* Sort the small indices once. Stable partition into AC6, previous
       partner, online, other; the reverse map keeps the all-friends
       directory alphabetical even when someone's activity changes. */
    for (unsigned i = 0; i < n; i++) {
        roster_scan.order[i] = (uint16_t)i;
        ++offset[roster_bucket(&roster_scan.row[i])];
    }
    unsigned hosting = offset[0], playing = offset[0] + offset[1];
    for (unsigned j = 1; j < 5; j++)
        offset[j] += offset[j - 1];
    for (unsigned j = 4; j; j--)
        offset[j] = offset[j - 1];
    offset[0] = 0;
    qsort(roster_scan.order, n, sizeof roster_scan.order[0], roster_compare);
    for (unsigned i = 0; i < n; i++) {
        const WingFriend *friend_info = &roster_scan.row[roster_scan.order[i]];
        unsigned dst = offset[roster_bucket(friend_info)]++;
        if (dst < TC_FRIENDS)
            link->roster[dst] = *friend_info;
        else
            roster_page.extra[dst - TC_FRIENDS] = *friend_info;
        roster_page.by_name[i] = (uint16_t)dst;
    }
    link->overflow = n > TC_FRIENDS ? roster_page.extra : NULL;
    link->by_name = n ? roster_page.by_name : NULL;
    link->count = n;
    link->playing = playing;
    link->hosting = hosting;
    link->service.refresh = false;
    link->last_list = link->now;
    link->scanning = false;
}

static void friends(WingLink *link) {
    int n = api.Count(api.friends, STEAM_FRIENDS);
    if (n <= 0 || n > TC_FRIEND_LIMIT) {
        roster_clear(link);
        link->last_list = link->now;
        link->service.refresh = false;
        return;
    }
    if (!link->scanning || roster_scan.total != (unsigned)n) {
        memset(roster_scan.seen, 0, sizeof roster_scan.seen);
        roster_scan.total = (unsigned)n;
        roster_scan.count = roster_scan.cursor = 0;
        link->scanning = true;
    }
    uint32_t stamp = api.Seconds ? api.Seconds(api.utils) : 0;
    for (unsigned j = 0; j < ROSTER_BATCH && roster_scan.cursor < roster_scan.total; j++) {
        uint64_t id = api.Id(api.friends, (int)roster_scan.cursor++, STEAM_FRIENDS);
        if (!roster_unique(id))
            continue;
        if (!link->previous && link->match_previous && link->match_previous(id))
            link->previous = id;
        FriendGame game = {0};
        WingFriend friend_info = {.id = id};
        friend_info.playing = api.Game(api.friends, id, &game) && (game.game & 0xffffffu) == APP_ID;
        friend_info.opening =
            session_listing(link, id, friend_info.playing, stamp, &friend_info.gameplay);
#if defined(_WIN32) || defined(TANDEM_LIBRARY_FIXTURE)
        if (friend_info.opening)
            (void)member_key(id, friend_info.member);
#endif
        if (friend_info.opening)
            friend_info.playing = true; /* Includes a private, explicit Steam invite. */
        friend_info.online = friend_info.playing || api.State(api.friends, id) != 0;
        friendly_label(friend_info.name, sizeof friend_info.name, api.Name(api.friends, id));
        roster_scan.row[roster_scan.count++] = friend_info;
    }
    if (roster_scan.cursor == roster_scan.total)
        roster_publish(link);
}
