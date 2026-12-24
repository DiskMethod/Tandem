/* Tandem's use of the native command API. The legacy F2 menu and AC6 use
   independent cursors, but never independent definitions of an action. */
#include "ui/squad.h"
#include "ui/advice.h"
#include "pilot/pilot.h"
#include "campaign/progress/departure_state.h"
#include <stdio.h>
#include <string.h>

enum { KEY_NEXT = CO_ROWS + 1, KEY_PREV, KEY_BACK };

static uint64_t advance(uint64_t *n) {
    if (!++*n)
        ++*n;
    return *n;
}

static bool live(const WingLink *link, const Campaign *campaign) {
    return campaign->linked && campaign->room && campaign->room == link->flow.room
           && tc_alive(&link->flow, campaign->now);
}

static void close_page(SquadUi *ui) {
    menu_page(&ui->menu, 0);
    ui->automatic_review = false;
    ui->owner = 0;
    ui->screen = 0;
    ui->from_page = 0;
    ui->shown = (WingPanel){0};
    ui->frame.page = (AcPage){0};
}

static unsigned home_page(const WingLink *link, const Campaign *campaign) {
    return link->peer.id || story_exit_state(campaign) != EXIT_NONE ? WING_ACTIVE : WING_HOME;
}

static void backpage(SquadUi *ui, WingLink *link, const Campaign *campaign) {
    CoMenu *menu = &ui->menu;
    if (menu_friend_back(menu, link) || menu_session_back(menu, link))
        return;
    unsigned page = menu->page;
    /* Return to the command that opened this child, not a remembered
       ordinal. An earlier save must match the complete receipt. */
    ui->from_page = page;
    ui->from_point = menu->point;
    if (page == WING_CONFIRM_POINT && ui->automatic_review)
        close_page(ui);
    else if (page == WING_CONFIRM_POINT)
        menu_page(menu, WING_POINTS);
    else if (page == WING_CONFIRM_RETURN && menu->exit_state == EXIT_NONE
             && story_exit_state(campaign) == EXIT_NONE && live(link, campaign))
        menu_page(menu, WING_MISSION);
    else if (page == WING_MISSION || page == WING_CONFIRM_LEAVE || page == WING_CONFIRM_RETURN
             || page == WING_POINTS)
        menu_page(menu, WING_ACTIVE);
    else
        menu_page(menu, page == home_page(link, campaign) ? 0 : home_page(link, campaign));
}

static void uppercase(char *p) {
    for (; *p; p++)
        if (*p >= 'a' && *p <= 'z')
            *p = (char)(*p - 'a' + 'A');
}

/* AC_LABEL is a storage limit, not the width of a garage submenu.
   At 1440p the native disclosure glyph starts ~350 px from the text.
   Budget conservative glyph advances at that same design scale. Never
   truncate the UTF-8 mission name mid-character to make a row fit. */
static bool point_fits(const char *label) {
    uint16_t text[AC_LABEL + 2];
    ac_text(text, AC_LABEL + 2, label);
    unsigned cost = 0;
    for (unsigned i = 0; text[i]; i++) {
        unsigned c = text[i];
        cost += c == ' ' || c == ':' || c == '.'                                              ? 9
                : c == 'I' || c == '/' || c == '\'' || c == '"' || c == 0x201c || c == 0x201d ? 11
                : c == 'W' || c == 'M'                                                        ? 29
                : c > 127                                                                     ? 34
                                                                                              : 21;
        if (cost > 334)
            return false;
    }
    return cost != 0;
}

static void point_label(char label[128], const PointRow *r, const char *name, bool requested) {
    if (requested) {
        snprintf(label, 128, "REQUESTED: %.5s", r->when + 10);
        return;
    }
    if (*name) {
        char text[POINT_CAPTION];
        snprintf(text, sizeof text, "%s", name);
        uppercase(text);
        const char *part = text;
        for (unsigned pass = 0; pass < 2; pass++) {
            int n = snprintf(label, 128, "%.5s  %s", r->when + 10, part);
            if (n > 0 && n < 128 && point_fits(label))
                return;
            n = snprintf(label, 128, "%s", part);
            if (n > 0 && n < 128 && point_fits(label))
                return;
            if (pass)
                break;
            /* Preserve the distinctive part of longer mission titles.
               Prefer a subtitle; never drop a number from a named run. */
            static const char *const sep[] = {":", " - ", " \xe2\x80\x93 ", " \xe2\x80\x94 "};
            for (unsigned j = 0; j < sizeof sep / sizeof *sep; j++) {
                const char *tail = strstr(text, sep[j]);
                if (tail) {
                    part = tail + strlen(sep[j]);
                    break;
                }
            }
            if (part != text) {
                while (*part == ' ')
                    part++;
                if (!*part)
                    break;
                continue;
            }
            static const char *const verbs[] = {
                "DESTROY ", "ELIMINATE ", "INVESTIGATE ", "INTERCEPT ", "ATTACK ",
                "DEFEND ",  "SURVEY ",    "RETRIEVE ",    "ESCORT ",    "REACH "};
            for (unsigned i = 0; i < sizeof verbs / sizeof *verbs; i++) {
                size_t len = strlen(verbs[i]);
                if (!strncmp(text, verbs[i], len)) {
                    part = text + len;
                    if (!strncmp(part, "THE ", 4))
                        part += 4;
                    break;
                }
            }
            if (part == text || !*part)
                break;
        }
    }
    /* The display row contains "02 Jan 06 15:04". Keep the full date
       in help and confirmation; no clock or translated title is an ID. */
    if (r->when[6] == ' ' && r->when[9] == ' ' && r->when[12] == ':') {
        snprintf(label, 128, "%.6s %.5s", r->when, r->when + 10);
        uppercase(label);
        if (point_fits(label))
            return;
    }
    snprintf(label, 128, "EARLIER SAVE");
}

static bool garage_root(const SquadUi *ui, const Campaign *campaign, uint64_t now) {
    enum StoryLobby page = story_lobby();
    return campaign->mission == AC6_GARAGE_MISSION && !campaign->mission_view
           && (page == LOBBY_GARAGE
               || (page == LOBBY_UNKNOWN && ts_fresh(now, ui->feedback.garage_at, 350)))
           && !story_reading() && !story_wait_ticket() && !story_paused()
           && story_exit_state(campaign) == EXIT_NONE;
}

/* The peer proposes a shared save, not a command to open an arbitrary
   menu. A local ticket only asks AC6 to display a cancellable review.
   Dismissing it suppresses repeats until the invitation changes. */
static void save_offer(SquadUi *ui, const Campaign *campaign, uint64_t now, bool connected,
                       bool blocked) {
    const PointPanel *p = campaign->points;
    bool invite = connected && p && p->code == P_INVITE && (p->ui.flags & PV_CHOOSE)
                  && !point_empty(p->ui.other) && point_slot(&p->ui, p->ui.other) >= 0;
    PointID next = invite ? p->ui.other : (PointID){0};
    if (!point_equal(ui->offered_save, next)) {
        if (ui->automatic_review)
            close_page(ui);
        ui->offered_save = next;
        ui->offer_since = ui->frame.save_review = 0;
        ui->save_reviewed = false;
    }
    if (!invite || blocked || ui->owner || ui->save_reviewed || !garage_root(ui, campaign, now)
        || story_issue() != ISSUE_NONE || story_decision(campaign).kind) {
        ui->frame.save_review = ui->offer_since = 0;
        return;
    }
    if (!ui->offer_since)
        ui->offer_since = now;
    if (!ui->frame.save_review && now >= ui->offer_since + 350)
        ui->frame.save_review = advance(&ui->serial);
}

#include "ui/questions.inc"
#include "ui/pages.inc"
#include "ui/navigation.inc"
#include "ui/guidance.inc"

static void metrics(const Campaign *campaign, const AcFeedback *old, const AcFeedback *fb) {
    if (!campaign->report)
        return;
    if (old->foyers != fb->foyers)
        campaign->report("campaign.title", fb->foyers, campaign->mission, 0);
    if (old->watching != fb->watching)
        campaign->report("ui.spectator", fb->watching & 1, (fb->watching >> 1) & 31,
                         fb->watching >> 6);
    if (memcmp(old->mounted, fb->mounted, sizeof fb->mounted))
        campaign->report("ui.lists", fb->mounted[AC_TITLE], fb->mounted[AC_GARAGE],
                         fb->mounted[AC_PAUSE]);
    if (old->opened != fb->opened || old->submitted != fb->submitted || old->back != fb->back)
        campaign->report("ui.intent", fb->opened, fb->submitted, fb->back);
    if (old->pages != fb->pages || old->refused != fb->refused || old->dropped != fb->dropped)
        campaign->report("ui.pages", fb->pages, fb->refused, fb->dropped);
    if (old->seen != fb->seen || (!old->toast_at && fb->toast_at))
        campaign->report("ui.views", fb->seen, !!fb->toast_at, 0);
    if (old->toasts != fb->toasts || old->yielded != fb->yielded)
        campaign->report("ui.notice", fb->toasts, fb->yielded, 0);
    if (old->contacts != fb->contacts || old->directions != fb->directions
        || old->occupied != fb->occupied)
        campaign->report("ui.contact", fb->contacts, fb->directions, fb->occupied);
    if (old->contact_slot != fb->contact_slot)
        campaign->report("ui.contact-slot", old->contact_slot, fb->contact_slot, campaign->mission);
}

#include "ui/library.h"

unsigned squad_tick(SquadUi *ui, CoMenu *developer, WingLink *link, const Campaign *campaign,
                    uint64_t wall, const char *story, const char *status, const char *note,
                    bool block) {
    AcFeedback fb;
    AcRequest q;
    if (!ac_receive(&q, &fb))
        return 0;
    metrics(campaign, &ui->feedback, &fb);
    ui->feedback = fb;
    if (link->library.enabled) {
        if (ui->screen == AC_TITLE || (q.serial && q.screen == AC_TITLE))
            ui->frame.save_review = 0;
        unsigned result = 0;
        if (library_controls(ui, developer, link, campaign, wall, &q, block, &result))
            return result;
    }
    received_notice(ui, campaign, wall);
    unsigned response = 0;
    bool connected = live(link, campaign);
    unsigned state =
        (unsigned)connected | ((unsigned)campaign->host << 1) | ((unsigned)campaign->world << 2);
    bool changed = !ui->context || campaign->room != ui->room || campaign->epoch != ui->local
                   || campaign->peer_epoch != ui->peer || state != ui->context_state
                   || link->peer.id != ui->friend_id || campaign->mission != ui->mission;
    if (changed) {
        close_page(ui);
        ui->room = campaign->room;
        ui->local = campaign->epoch;
        ui->peer = campaign->peer_epoch;
        ui->mission = campaign->mission;
        ui->friend_id = link->peer.id;
        ui->context_state = state;
        advance(&ui->context);
        ui->previous[0] = 0;
        ui->tracking = 0;
        ui->advice = 0;
        ui->accepted = 0;
        ui->notice_key = 0;
        ui->offering = (PointID){0};
        ui->offered_save = (PointID){0};
        ui->offer_since = ui->frame.save_review = 0;
    }
    if (block || (ui->owner && (fb.owner != ui->owner || wall > fb.menu_at + 950)))
        close_page(ui);
    bool suspended = block || wing_overlay();
    if (!changed && !q.serial && suspended == ui->frame.suspended && ui->refreshed
        && wall >= ui->refreshed && wall - ui->refreshed < 40)
        return 0;
    if (suspended)
        close_page(ui);
    save_offer(ui, campaign, wall, connected && link->peer.id, suspended || developer->page);
    if (ui->owner)
        redraw(ui, link, campaign, story, status, note);
    if (q.serial) {
        ui->ack = q.serial;
        unsigned refused = ui->rejected;
        bool current = !suspended && q.owner && q.owner == fb.owner && q.context == ui->context
                       && wall + 50 >= q.when && wall <= q.when + 500 && q.screen > 0
                       && q.screen < AC_SCREENS && (ui->frame.screens & (1u << q.screen));
        if (current)
            response = choose(ui, developer, link, campaign, &q);
        else
            ui->rejected++;
        if (ui->rejected != refused && campaign->report)
            campaign->report("ui.stale", q.screen, q.gesture, ui->rejected);
        if (ui->owner)
            redraw(ui, link, campaign, story, status, note);
    }
    AcFrame *frame = &ui->frame;
    frame->until = wall + 850;
    frame->context = ui->context;
    frame->ack = ui->ack;
    frame->suspended = suspended;
    if (!frame->screens)
        ac_register(frame, (1u << AC_TITLE) | (1u << AC_GARAGE) | (1u << AC_PAUSE), "CO-OP",
                    "View your wingmate and manage this campaign session.");
    guidance(ui, link, campaign, wall, story, note);
    WingPanel data;
    bool mark =
        (ui->features & AC_CONTACT) && !suspended && !ui->owner && developer->tag != TAG_HIDDEN;
    if (mark && menu_contact(link, campaign, &data)
        && ac_ally(frame, data.callsign, data.range, data.ap, data.capacity,
                   developer->tag == TAG_AUTO, wall + 170)) {
        if (!ui->tracking)
            ui->tracking = wall;
        ui->label_at = wall;
        ui->label_scene = campaign->scene;
        ui->label_pilot = campaign->guest->handle;
        ui->label_mode = developer->tag;
    } else if (mark && ui->tracking && connected && campaign->world && campaign->state
               && !campaign->down && !campaign->peer_down && ui->label_mode == developer->tag
               && ui->label_pilot && ui->label_scene && campaign->scene == ui->label_scene
               && campaign->peer_scene == campaign->scene
               && campaign->peer_mission == campaign->mission
               && story_activity(campaign->mission) == STORY_CAMPAIGN && !story_paused()
               && !story_quiet() && story_exit_state(campaign) == EXIT_NONE && player_linked()
               && wall >= ui->label_at && wall - ui->label_at < CP_LABEL_MS
               && ((campaign->synced && !campaign->engine && !campaign->guest && !campaign->pin)
                   || (campaign->tag_gap && campaign->guest && campaign->pin
                       && ui->label_pilot == campaign->guest->handle))) {
        /* A background observation deliberately clears guest pointers
           between engine frames. Preserve text only, never a position.
           camera_marker still requires a fresh local projection. */
        frame->ally.until = wall + 170;
        if (frame->ally.until > ui->label_at + CP_LABEL_MS)
            frame->ally.until = ui->label_at + CP_LABEL_MS;
    } else {
        ui->tracking = 0;
        frame->ally = (AcAlly){0};
    }
    ui->refreshed = ac_publish(frame) ? wall : 0;
    return response;
}

/* A stock toast occupied by AC6 does not cause a second layer to pop
   up over it. On an unavailable native interface retain the old route. */
bool squad_compact(const SquadUi *ui, const WingPanel *panel, uint64_t now) {
    if (!panel->compact || panel->page)
        return true;
    if (panel->mark) {
        if (!(ui->features & AC_CONTACT))
            return true;
        /* Allow the game an initial view update. Fall back on a missing
           resource, never because a fresh camera sample is between frames. */
        return ui->tracking && now > ui->tracking + 450 && now > ui->feedback.contact_at + 450;
    }
    if (!panel->connected && !strcmp(panel->hint, "F2 or hold R3"))
        return !(ui->features & AC_LISTS);
    return !(ui->features & AC_TOAST) || !ui->feedback.toast_at || now < ui->feedback.toast_at
           || now - ui->feedback.toast_at > 1400;
}
