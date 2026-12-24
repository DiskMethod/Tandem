/* Developer panel input and selection. */
static void row(CoMenu *, WingPanel *, const char *, const char *, unsigned, unsigned, uint64_t);
#include "ui/friends.h"
#include "ui/campaigns.h"

unsigned menu_input(CoMenu *menu, WingLink *link, const Campaign *campaign, const WingPanel *shown,
                    unsigned k) {
    if (k & NAV_OPEN) {
        menu_page(menu, menu->page ? 0 : home(link, campaign));
        return 0;
    }
    if (!menu->page)
        return 0;
    if (k & NAV_BACK) {
        if (menu_friend_back(menu, link) || menu_session_back(menu, link))
            return 0;
        menu_page(menu, menu->page == WING_CONFIRM_POINT     ? WING_POINTS
                        : menu->page == home(link, campaign) ? 0
                                                             : home(link, campaign));
        return 0;
    }
    if (!shown || shown->page != menu->page || !shown->rows || shown->rows > CO_ROWS
        || shown->hidden)
        return 0;
    if (menu->page == WING_DIRECTORY && (k & (NAV_NEXT | NAV_PREV))) {
        directory_page(menu, link, (k & NAV_NEXT) != 0);
        return 0;
    }
    if ((k & NAV_NEXT) && turn(menu, link, true))
        return 0;
    if ((k & NAV_PREV) && turn(menu, link, false))
        return 0;
    if (k & (NAV_UP | NAV_DOWN)) {
        for (unsigned i = 0; i < shown->rows; i++) {
            menu->cursor = (menu->cursor + (k & NAV_DOWN ? 1 : shown->rows - 1)) % shown->rows;
            if (!(shown->disabled & (1u << menu->cursor)))
                break;
        }
        return 0;
    }
    unsigned choice = CO_ROWS;
    if (k & NAV_ACCEPT)
        choice = shown->selected;
    for (unsigned i = 0; i < CO_ROWS; i++)
        if (k & (NAV_FIRST << i)) {
            if (choice != CO_ROWS)
                return 0; /* ambiguous simultaneous input */
            choice = i;
        }
    if (choice >= shown->rows || (shown->disabled & (1u << choice)))
        return 0;
    MenuChoice a = menu->choice[choice];
    if (a.op == CHOICE_CREW && link->library.enabled && !link->peer.id
        && link->library.flight.detached && campaign->mission == AC6_GARAGE_MISSION
        && !campaign->mission_view && link->online
        && a.identity == link->library.flight.card.slot) {
        if (tl_pair_from_garage(&link->library))
            menu_page(menu, WING_HOME);
        return 0;
    }
    if (session_choice(menu, link, a))
        return 0;
    bool live = connected(link, campaign);
    if (a.op == CHOICE_REVIEW || a.op == CHOICE_REQUEST || a.op == CHOICE_WITHDRAW) {
        if (!live || campaign->room != a.identity || menu->peer != link->peer.id
            || !campaign->points)
            return 0;
        const PointDisplay *d = &campaign->points->ui;
        PointID id = shown->points[choice];
        if (a.op == CHOICE_WITHDRAW) {
            if (!(d->flags & PV_CANCEL) || !point_equal(id, d->mine))
                return 0;
            menu_page(menu, WING_POINTS);
            return CAMPAIGN_NO_ROLLBACK;
        }
        int slot = point_slot(d, id);
        if (slot < 0 || !(d->flags & PV_CHOOSE)) {
            menu_page(menu, WING_POINTS);
            cockpit_note("Available saves changed. Review the list again.", 2900);
        } else if (a.op == CHOICE_REVIEW) {
            menu_page(menu, WING_CONFIRM_POINT);
            menu->point = id;
        } else if (menu->page == WING_CONFIRM_POINT && point_equal(menu->point, id)) {
            menu_page(menu, WING_POINTS);
            return CAMPAIGN_RECOVER_FIRST + (unsigned)slot;
        }
    } else if (a.op == CHOICE_ALL_FRIENDS || a.op == CHOICE_NAMES) {
        friend_navigate(menu, link, a);
    } else if (a.op == CHOICE_PICK && menu_friends(menu) && !link->peer.id) {
        const WingFriend *current = wing_friend(link, a.arg);
        if (link->online && current && current->id == a.identity
            && (menu->friends.all || (a.arg < link->playing && current->playing))
            && wing_connect(link, a.arg, a.identity, menu->page == WING_HOST)) {
            menu->peer = link->peer.id;
            menu_page(menu, 0); /* a persistent waiting strip; no repeating prompt */
        } else
            cockpit_note("Friend list changed. Choose the pilot again.", 2600);
    } else if (a.op == CHOICE_SWITCH_ROLE && menu->page == WING_ACTIVE && !live
               && menu->peer == a.identity && wing_switch(link, a.identity, a.arg != 0)) {
        menu_page(menu, 0);
    } else if (a.op == CHOICE_MARKER && live && campaign->room == a.identity
               && menu->peer == link->peer.id && menu->page == WING_MISSION && a.arg == menu->tag) {
        menu->tag = (menu->tag + 1) % TAG_COUNT;
        menu->edge_since = 0;
    } else if (a.op == CHOICE_OPEN) {
        if (a.arg == WING_HOME && menu_friend_back(menu, link))
            return 0;
        if (a.arg == WING_CONFIRM_LEAVE && !link->peer.id)
            return 0;
        if (confirming_exit(a.arg)) {
            if (shown->local_epoch != campaign->epoch || shown->peer_epoch != campaign->peer_epoch)
                return 0;
            menu->exit_epoch = campaign->epoch;
            menu->exit_room = campaign->room;
            menu->exit_state = story_exit_state(campaign);
        }
        menu_page(menu, a.arg);
    } else if (a.op == CHOICE_EXIT && a.identity && a.identity == link->peer.id
               && (menu->page == WING_CONFIRM_LEAVE || (!live && !link->flow.accepted))) {
        if (story_activity(campaign->mission) == STORY_CAMPAIGN)
            return 0;
        link->library.flight.detached = true;
        wing_leave(link);
        menu_page(menu, 0);
        menu->peer = 0;
        menu->room = 0;
        cockpit_note("Disconnected. Both games stay open.", 2400);
        return CAMPAIGN_LEAVE;
    } else if (a.op == CHOICE_GAME && campaign_turn_back(a.arg)) {
        if (!confirming_exit(menu->page) || !campaign->world
            || story_activity(campaign->mission) != STORY_CAMPAIGN
            || shown->local_epoch != campaign->epoch || shown->peer_epoch != campaign->peer_epoch
            || menu->exit_epoch != campaign->epoch || menu->exit_room != campaign->room
            || menu->exit_state != story_exit_state(campaign) || menu->peer != link->peer.id
            || campaign->room != a.identity
            || (a.arg == CAMPAIGN_DISBAND) != (menu->page == WING_CONFIRM_LEAVE)) {
            cockpit_note("The mission changed. Review the new status.", 2400);
            menu_page(menu, home(link, campaign));
            return 0;
        }
        menu_page(menu, 0);
        return a.arg;
    } else if (a.op == CHOICE_GAME
               && (a.arg == CAMPAIGN_MARK
                   || (live && campaign->room == a.identity && menu->peer == link->peer.id))) {
        if (a.arg != CAMPAIGN_MARK
            && (shown->local_epoch != campaign->epoch
                || shown->peer_epoch != campaign->peer_epoch)) {
            cockpit_note("The mission changed. Check the new controls.", 2600);
            return 0;
        }
        if (a.arg == CAMPAIGN_SKIP
            && (!shown->skip_ticket || shown->skip_ticket != story_skip_ticket()))
            return 0;
        if (a.arg == CAMPAIGN_END_WAIT
            && (!shown->wait_ticket || shown->wait_ticket != story_wait_ticket()))
            return 0;
        if (a.arg == CAMPAIGN_CONFIRM || a.arg == CAMPAIGN_DECLINE) {
            if (story_wait_ticket())
                return 0;
            StoryDecision choice_now = story_decision(campaign);
            if (!story_accepts(&choice_now, a.arg)
                || !story_same_decision(&shown->decision, &choice_now)) {
                cockpit_note("The team request changed. Check the new choice first.", 2600);
                return 0;
            }
            StoryOffer now = {0};
            (void)story_offer(&now);
            if (now.ticket != shown->offer.ticket || now.mission != shown->offer.mission
                || now.stage != shown->offer.stage || now.replay != shown->offer.replay
                || now.cancelable != shown->offer.cancelable) {
                cockpit_note("Mission changed. Check the new selection and confirm again.", 2600);
                return 0;
            }
        }
        if (a.arg == CAMPAIGN_SPECTATE && (!campaign->down || campaign->peer_down))
            return 0;
        if ((a.arg == CAMPAIGN_RETRY || a.arg == CAMPAIGN_RESTART) && !campaign->world)
            return 0;
        if (a.arg == CAMPAIGN_RETRY) {
            StoryDecision now = story_retry_request(campaign);
            if (now.kind != ASK_RETRY || !story_same_decision(&now, &shown->checkpoint)) {
                cockpit_note("Checkpoint unavailable or changed. Review the new status.", 2600);
                return 0;
            }
        }
        menu_page(menu, 0);
        return a.arg;
    }
    return 0;
}
