#ifndef COOP_MENU_H
#define COOP_MENU_H
#include "ui/cockpit.h"

/* Action semantics are shared with the native front end, not inferred from captions. */
enum {
    CHOICE_OFF,
    CHOICE_OPEN,
    CHOICE_PICK,
    CHOICE_GAME,
    CHOICE_EXIT,
    CHOICE_REVIEW,
    CHOICE_REQUEST,
    CHOICE_WITHDRAW,
    CHOICE_MARKER,
    CHOICE_SWITCH_ROLE,
    CHOICE_ALL_FRIENDS,
    CHOICE_NAMES,
    CHOICE_SESSION,
    CHOICE_OPENING,
    CHOICE_CREW
};

typedef struct {
    unsigned op, arg;
    uint64_t identity, token;
} MenuChoice;

enum { TAG_AUTO, TAG_FULL, TAG_HIDDEN, TAG_COUNT };

typedef struct {
    bool all;
    unsigned saved_offset, depth, branch[4];
} FriendBrowser;

typedef struct {
    unsigned page, offset, cursor;
    FriendBrowser friends;
    uint64_t invitee;
    unsigned invite_index;
    bool native, directory_ready;
    uint64_t room, peer, wait_ticket;
    uint64_t edge_since, tag_epoch, exit_epoch, exit_room;
    uint64_t between_worlds, recap_until;
    uint64_t loss_room, loss_epoch, loss_since;
    unsigned loss_side;
    int32_t solo, peer_solo;
    bool solo_pair, quiet_reconnect, recap_pending;
    unsigned exit_state;
    unsigned tag;
    StoryDecision shown;
    PointID point;
    MenuChoice choice[CO_ROWS];
    bool was_linked;
} CoMenu;

enum {
    NAV_OPEN = 1,
    NAV_BACK = 2,
    NAV_NEXT = 4,
    NAV_PREV = 8,
    NAV_UP = 16,
    NAV_DOWN = 32,
    NAV_ACCEPT = 64,
    NAV_MARK = 128,
    NAV_FIRST = 512
};

void menu_page(CoMenu *menu, unsigned p);
bool menu_friends(const CoMenu *menu);
bool menu_friend_back(CoMenu *menu, const WingLink *link);
bool menu_session_back(CoMenu *menu, const WingLink *link);
const char *menu_session_notice(const WingLink *link);
bool menu_contact(const WingLink *link, const Campaign *campaign, WingPanel *panel);
const char *menu_point_status(unsigned code);
void menu_sessions(CoMenu *menu, WingLink *link, const Campaign *campaign);
unsigned menu_input(CoMenu *menu, WingLink *link, const Campaign *campaign, const WingPanel *shown,
                    unsigned keys);
void menu_draw(CoMenu *menu, const WingLink *link, const Campaign *campaign, const char *story,
               const char *status, const char *notice, bool gamepad, WingPanel *panel);
#endif
