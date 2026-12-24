/* The game requests recovery points; an external worker owns the save files.
   Only the worker's reply can report a new point as saved. */
#include "recovery/bridge.h"
#include "campaign/campaign.h"
#if defined(_WIN32) && !defined(POINTS_TEST)
#include "recovery/files.h"
#endif

typedef struct {
    PointPanel panel;
    PointWire peer, local;
    uint64_t first_book, epoch, peer_epoch, expired_through;
    PointRequest next;
    PointResponse reply;
    uint64_t room, user, partner, serial, requested, accepted, first, rx, tx, response;
    uint64_t command, operation, armed, away, announce, missing_peer, saved_at;
    uint64_t gap_log;
    unsigned gap_count, gap_max;
    PointID choice, notified;
    unsigned action, announced, facts, partner_facts, leg;
    bool deliver, dirty, stopped, revoked;
} PointRelay;

static PointRelay points;

static bool recent_point(uint64_t now, uint64_t stamp, uint64_t window) {
    return stamp && now >= stamp && now - stamp < window;
}

static void set_room(uint64_t room, uint64_t user, uint64_t partner, uint64_t now) {
    points = (PointRelay){.room = room,
                          .user = user,
                          .partner = partner,
                          .serial = points.serial,
                          .operation = points.operation,
                          .first = now,
                          .announced = UINT32_MAX};
}

bool points_receive(const Campaign *campaign, const void *bytes, size_t size) {
    PointWire incoming;
    if (!bytes || size != sizeof incoming || !campaign->linked || !campaign->room)
        return false;
    memcpy(&incoming, bytes, sizeof incoming);
    if (!point_wire(&incoming, campaign->room))
        return false;
    if (points.room != campaign->room || points.stopped || incoming.serial <= points.peer.serial)
        return true;
    if (incoming.echo > points.serial)
        return false;
    points.peer = incoming;
    points.rx = campaign->now;
    return true;
}

static bool valid_display(const PointResponse *r) {
    const PointDisplay *d = &r->ui;
    if (r->magic != POINT_MAGIC || r->code > P_RETRACTED || r->room != points.room
        || r->serial > points.serial || r->serial <= points.accepted
        || r->serial <= points.expired_through || r->serial != r->wire.serial
        || r->command > points.operation || !point_wire(&r->wire, r->room) || d->count > POINT_LIMIT
        || d->current > TD_COUNT_CONTRACTS || d->listed > d->count || (d->flags & ~31u))
        return false;
    for (unsigned i = 0; i < d->count; i++) {
        if (point_empty(d->rows[i].id) || d->rows[i].count > TD_COUNT_CONTRACTS
            || d->rows[i].cycle > 10000 || d->rows[i].pad
            || (d->rows[i].last && (!td_mission_at(d->rows[i].last - 1u) || !d->rows[i].count))
            || !memchr(d->rows[i].when, 0, sizeof d->rows[i].when))
            return false;
        bool found = false;
        for (unsigned j = 0; j < POINT_LIMIT; j++)
            if (point_equal(r->wire.history[j], d->rows[i].id))
                found = true;
        if (!found)
            return false;
    }
    return true;
}

static void inform(const Campaign *campaign) {
    uint32_t code = points.panel.code;
    /* The shared list can fill in over several replies with the same
       status. Returning to a point already seen at title is not a save. */
    if (code == P_TITLE && !campaign->world && campaign->mission < 0 && points.panel.ui.count
        && !point_empty(points.panel.ui.rows[0].id))
        points.notified = points.panel.ui.rows[0].id;
    if (points.announced == code)
        return;
    if (!points.announce)
        points.announce = campaign->now;
    if ((code == P_DIFFER || code == P_UNAVAILABLE || code == P_BAD_COPY || code == P_UNPAIRED
         || code == P_RETRACTED)
        && recent_point(campaign->now, points.announce, 2300))
        return;
    unsigned previous = points.announced;
    points.announced = code;
    points.announce = 0;
    const char *msg = NULL;
    switch (code) {
        case P_SAFE: {
            /* Announce a new receipt once, not an existing point at the title. */
            const PointDisplay *d = &points.panel.ui;
            if ((previous == P_SETTLE || previous == P_SAVE) && d->count
                && (d->flags & (PV_PROTECTED | PV_CURRENT)) == (PV_PROTECTED | PV_CURRENT)
                && !point_empty(d->rows[0].id) && !point_equal(points.notified, d->rows[0].id)) {
                points.notified = d->rows[0].id;
                points.saved_at = campaign->now;
                if (campaign->report)
                    campaign->report("recovery.receipt", d->rows[0].count, d->count,
                                     d->listed == 1);
                if (!campaign->point_advice && campaign->notice)
                    campaign->notice("Point saved. Both campaign records match.", 2400);
            }
            break;
        }
        case P_DIFFER:
            msg = "Records differ. Check Load Earlier Save in CO-OP.";
            break;
        case P_UNAVAILABLE:
            msg = "Recovery unavailable. Check the launcher report.";
            break;
        case P_LOCAL_QUIET:
            msg = "Your backup service stopped responding. New shared backups are unavailable.";
            break;
        case P_PEER_QUIET:
            msg = "No backup reply from your wingmate. No new shared backup confirmed.";
            break;
        case P_REVIEW_INTERRUPTED:
            msg = "Recovery interrupted. Check both campaigns before deploying.";
            break;
        case P_BAD_COPY:
            msg = "That recovery point failed verification. Choose an earlier point.";
            break;
        case P_DAMAGED:
            msg = "Co-op file verification failed. No new point saved.";
            break;
        case P_INVITE:
            msg = "Wingmate requested an earlier save. Review it in CO-OP.";
            break;
        case P_CONFLICT:
            msg = "Different saves chosen. Withdraw and choose the same save.";
            break;
        case P_EXIT:
            msg = "Both pilots: quit AC6 normally. Tandem will reopen it.";
            break;
        case P_CHANGED:
            msg = "Recovery request canceled or changed. No save was restored.";
            break;
        case P_RECHECK:
            msg = "Different progress loaded. Check Load Earlier Save in CO-OP.";
            break;
        case P_UNPAIRED:
            msg = "Recovery unconfirmed. Both select the same point again.";
            break;
        case P_RETRACTED:
            msg = "Previous point kept. Check both mission lists.";
            break;
        case P_LOADED:
            msg = "Recovery checked. Both campaign records match the selected point.";
            break;
    }
    if (msg && campaign->notice
        && (!campaign->point_advice || code == P_CHANGED || code == P_LOADED))
        campaign->notice(msg, 6300);
    if (campaign->report)
        campaign->report("recovery.state", code, points.panel.ui.count, points.panel.ui.flags);
}

static void consume_display(const Campaign *campaign) {
    PointResponse *r = &points.reply;
    if (!points.deliver)
        return;
    points.deliver = false;
    if (!valid_display(r) || points.serial - r->serial > 14
        || !!points.away != !!(r->wire.flags & PW_AWAY))
        return;
    points.accepted = r->serial;
    points.response = campaign->now;
    points.local = r->wire;
    if (points.command && r->command == points.command) {
        points.action = 0;
        points.command = 0;
        points.choice = (PointID){0};
    }
    if (campaign->send && campaign->send(POINT_KIND, &r->wire, sizeof r->wire, points.away != 0)
        && points.away)
        points.revoked = true;
    /* A restarted worker can report fresh recovery choices before the
       campaign is safe to continue. Show those choices without treating
       the heartbeat or the title list as a resolution. */
    PointPanel p = {.ui = r->ui, .code = r->code};
    if (points.panel.code == P_REVIEW_INTERRUPTED && !point_blocks_sortie(r->code)
        && r->code != P_SAFE && r->code != P_LOADED && r->code != P_CHANGED
        && r->code != P_ADVANCED) {
        p.code = P_REVIEW_INTERRUPTED;
        p.ui.flags &= PV_CHOOSE | PV_CANCEL;
    }
    if (points.panel.code != p.code)
        points.announce = campaign->now;
    if ((!campaign->world || campaign->mission == AC6_GARAGE_MISSION) && campaign->point_title)
        for (unsigned j = 0; j < p.ui.count; j++) {
            const PointRow *row = p.ui.rows + j;
            if (!row->last)
                continue;
            int old = point_slot(&points.panel.ui, row->id);
            if (old >= 0 && points.panel.ui.rows[old].last == row->last
                && points.panel.title[old][0])
                memcpy(p.title[j], points.panel.title[old], sizeof p.title[j]);
            else if (!campaign->point_title(campaign, row->last, p.title[j]))
                p.title[j][0] = 0;
        }
    points.panel = p;
}

/* The launcher publishes a point only after the two durable histories
   intersect. Require both launchers to have made that observation for
   THIS book, not just equal numbers of clears or a recent green toast.
   Each side can have a newer unilateral entry. Compare their first
   common IDs in both orders, not the physical slot numbers. */
static PointID first_shared(const PointWire *a, const PointWire *b) {
    for (unsigned i = 0; i < POINT_LIMIT && !point_empty(a->history[i]); i++)
        for (unsigned j = 0; j < POINT_LIMIT && !point_empty(b->history[j]); j++)
            if (point_equal(a->history[i], b->history[j]))
                return a->history[i];
    return (PointID){0};
}

bool points_ready(const Campaign *campaign, const PointBook *book, bool listed) {
    const PointWire *m = &points.local, *p = &points.peer;
    const PointDisplay *d = &points.panel.ui;
    const unsigned need = PW_REST | PW_GARAGE | PW_CAPTURE | PW_STEADY | (listed ? PW_LIST : 0);
    if (!campaign || !book || !book->cycle || !campaign->linked || !campaign->room
        || campaign->room != points.room || campaign->epoch != points.epoch
        || campaign->peer_epoch != points.peer_epoch
        || !!(points.next.flags & PR_HOST) != campaign->host || points.action || points.away
        || points.stopped || !points.first_book || points.accepted < points.first_book
        || p->echo < points.first_book || m->serial != points.accepted || !m->echo
        || m->echo > p->serial || !recent_point(campaign->now, points.response, 2000)
        || !recent_point(campaign->now, points.rx, 2000) || (m->flags & need) != need
        || (p->flags & need) != need || memcmp(book, &m->book, sizeof *book)
        || memcmp(book, &p->book, sizeof *book)
        || (points.panel.code != P_SAFE && points.panel.code != P_LOADED)
        || (d->flags & (PV_CURRENT | PV_PROTECTED)) != (PV_CURRENT | PV_PROTECTED) || !d->count
        || (listed && d->listed != 1) || point_empty(d->rows[0].id))
        return false;
    return point_equal(first_shared(m, p), d->rows[0].id)
           && point_equal(first_shared(p, m), d->rows[0].id);
}

void points_sample(Campaign *campaign, uint64_t user, uint64_t partner) {
    campaign->points = NULL;
    if (!campaign->linked || !campaign->room || !user || !partner || user == partner) {
        if (points.room)
            set_room(0, 0, 0, campaign->now);
        return;
    }
    if (campaign->room != points.room || user != points.user || partner != points.partner)
        set_room(campaign->room, user, partner, campaign->now);

    PointBook book;
    bool between = false;
    unsigned flags = story_read_point(campaign, &book, &between);
    if ((flags & PR_AFTER_CLEAR) && points.action) {
        flags = PR_REST;
        book = (PointBook){0};
    }
    /* A hitch isn't an interaction with the title screen. Suppress a
       redundant poll, not a negative observation. No new serial, clock
       refresh, peer echo or permission from an old frame. A different
       book, writer, view, room, load, silence or user choice wins. */
    const PointRequest *last = &points.next;
    bool defer = between && flags == PR_REST && !points.action && !last->action
                 && last->room == campaign->room && !!(last->flags & PR_HOST) == campaign->host
                 && (last->flags & PR_BOOKS) && !(last->flags & PR_LIST)
                 && recent_point(campaign->now, points.tx, 1000)
                 && !memcmp(&last->book, &book, sizeof book);
    if (between)
        book = (PointBook){0};
    if (defer) {
        /* Count distinct polling intervals, not worker iterations. */
        unsigned age = (unsigned)(campaign->now - points.tx);
        if (age > points.gap_max)
            points.gap_max = age;
    } else {
        if (points.gap_max) {
            ++points.gap_count;
            if (!recent_point(campaign->now, points.gap_log, 12000)) {
                if (campaign->report)
                    campaign->report("recovery.cadence", points.gap_count, points.gap_max,
                                     !!(flags & PR_BOOKS));
                points.gap_log = campaign->now;
                points.gap_count = 0;
            }
            points.gap_max = 0;
        }
        if ((points.facts & PR_BOOKS) && !(flags & PR_BOOKS))
            points.tx = 0;
    }
    bool away = (flags & PR_AWAY) != 0;
    /* A response delivered after departing, a writer edge, a new book
       or a new attempt cannot certify a subsequent garage visit. Begin
       with a fresh request; never refresh a witness during a UI gap. */
    if (!defer) {
        if (!(flags & PR_BOOKS) || points.action)
            points.first_book = 0;
        else if (!points.first_book || points.epoch != campaign->epoch
                 || points.peer_epoch != campaign->peer_epoch
                 || !!(last->flags & PR_HOST) != campaign->host
                 || memcmp(&last->book, &book, sizeof book)) {
            points.first_book = points.serial + 1;
            points.epoch = campaign->epoch;
            points.peer_epoch = campaign->peer_epoch;
            points.tx = 0;
        }
    }
    unsigned remote =
        points.peer.flags
        & (PW_REST | PW_GARAGE | PW_CAPTURE | PW_LIST | PW_AWAY | PW_STEADY | PW_RETRACTED);
    if (!defer && (points.facts != flags || points.partner_facts != remote)) {
        points.facts = flags;
        points.partner_facts = remote;
        if (campaign->report && !away)
            campaign->report("recovery.scope", flags, remote, campaign->mission);
    }
    if (away && !points.away) {
        points.away = campaign->now;
        points.tx = 0;
        points.revoked = false;
        points.missing_peer = 0;
        points.panel = (PointPanel){0};
        points.action = 0;
        points.command = 0;
        points.choice = (PointID){0};
    }
    if (!away && points.away) {
        points.first = campaign->now;
        points.tx = 0;
        points.away = 0;
        points.stopped = false;
        points.response = 0;
        points.panel = (PointPanel){0};
    }
    /* Observe metadata once at the admitted successor, not on an early
       "follow" request or an ordinary checkpoint retry. A primary saved
       by the first mission alone must not acquire both clear labels.
       Reopen the local mailbox for this one away notification only. */
    uint16_t leg = away ? story_point_leg() : 0;
    if (flags & PR_GARAGE)
        points.leg = 0;
    if (leg && leg != points.leg) {
        points.leg = leg;
        points.stopped = false;
        points.revoked = false;
        points.deliver = false;
        points.away = campaign->now;
        points.tx = 0;
        if (campaign->report)
            campaign->report("recovery.leg", leg, 0, 0);
    }
    consume_display(campaign);
    if (away && (points.revoked || !recent_point(campaign->now, points.away, 2800))) {
        points.stopped = true;
        return;
    }
    if (!away) {
        /* After a deployment, silence during the entire mission was
           intentional. Start from our first request back, not from the
           age of the last away receipt. Never carry forward a restore
           option or mark old receipts as proof of this sortie. */
        if (!recent_point(campaign->now, points.response, 3300)) {
            uint64_t since = points.response ? points.response : points.first;
            unsigned absent = points.accepted ? P_LOCAL_QUIET : P_UNAVAILABLE;
            unsigned status = recent_point(campaign->now, since, 5800) ? P_WAIT : absent;
            /* Expire every old button and receipt, not the reason we
               refused to fly. A delayed reply to a pre-outage request
               cannot clear that refusal. New requests still flow. */
            if (points.action || point_blocks_sortie(points.panel.code)) {
                if (points.panel.code != P_REVIEW_INTERRUPTED)
                    points.expired_through = points.serial;
                points.action = 0;
                points.command = 0;
                points.choice = (PointID){0};
                status = P_REVIEW_INTERRUPTED;
            }
            points.panel = (PointPanel){.code = status};
        }
        /* A healthy launcher on ONE machine can otherwise wait forever
           on the other. Only diagnose this during uninterrupted mutual
           list evidence, never in combat, a pause, loading or assembly. */
        if ((flags & (PR_BOOKS | PR_LIST)) != (PR_BOOKS | PR_LIST)
            || !recent_point(campaign->now, points.response, 3300)
            || (recent_point(campaign->now, points.rx, 2300) && !(points.peer.flags & PW_AWAY))) {
            points.missing_peer = 0;
            if (points.panel.code == P_PEER_QUIET)
                points.panel = (PointPanel){.code = P_WAIT};
        } else if (!points.missing_peer)
            points.missing_peer = campaign->now;
        else if (!recent_point(campaign->now, points.missing_peer, 8500)
                 && (points.panel.code == P_WAIT || points.panel.code == P_TITLE
                     || points.panel.code == P_SETTLE || points.panel.code == P_NO_JOURNAL)) {
            points.panel.code = P_PEER_QUIET;
            points.panel.ui.flags &= ~PV_CHOOSE;
        }
        if (!(flags & PR_REST))
            points.panel.ui.flags &= ~PV_CHOOSE;
        campaign->points = &points.panel;
        inform(campaign);
        points.panel.advice = points.panel.code == points.announced ? points.announced : 0;
        const PointDisplay *d = &points.panel.ui;
        if (points.panel.advice != P_SAFE || !d->count
            || (d->flags & (PV_PROTECTED | PV_CURRENT)) != (PV_PROTECTED | PV_CURRENT)
            || !point_equal(points.notified, d->rows[0].id))
            points.saved_at = 0;
        points.panel.saved_at = points.saved_at;
    }
    if (points.action && !recent_point(campaign->now, points.armed, 3800)) {
        points.action = 0;
        points.command = 0;
        points.choice = (PointID){0};
        if (campaign->notice)
            campaign->notice("No launcher response. Check recovery status before trying again.",
                             4800);
    }
    if (defer)
        return;
    bool settled =
        points.panel.code == P_TITLE || points.panel.code == P_SAFE || points.panel.code == P_EXIT;
    if (recent_point(campaign->now, points.tx,
                     points.action                        ? 145
                     : points.panel.code == P_LOCAL_QUIET ? 950
                     : settled                            ? 455
                                                          : 215))
        return;
    if (campaign->host)
        flags |= PR_HOST;
    PointRequest *q = &points.next;
    *q = (PointRequest){.magic = POINT_MAGIC,
                        .flags = flags,
                        .room = campaign->room,
                        .serial = ++points.serial,
                        .command = points.command,
                        .action = points.action,
                        .leg = leg,
                        .target = points.choice,
                        .book = book,
                        .campaign = campaign->campaign_id};
    if (flags & PR_BOOKS)
        q->credited = flags & PR_CHAIN ? story_point_passage() : story_point_awards();
    if (!away && recent_point(campaign->now, points.rx, 2300))
        q->peer = points.peer;
    points.requested = q->serial;
    points.tx = campaign->now;
    points.dirty = true;
}

bool points_input(const Campaign *campaign, unsigned input) {
    bool cancel = input == CAMPAIGN_NO_ROLLBACK;
    if (!cancel && (input < CAMPAIGN_RECOVER_FIRST || input >= CAMPAIGN_RECOVER_END))
        return false;
    const PointDisplay *d = &points.panel.ui;
    unsigned row = input - CAMPAIGN_RECOVER_FIRST;
    PointBook ignored;
    if (points.action || !campaign->points || !campaign->linked || campaign->room != points.room
        || !(story_point_facts(campaign, &ignored) & PR_REST)
        || !recent_point(campaign->now, points.response, 2000)
        || (cancel ? !(d->flags & PV_CANCEL) : (!(d->flags & PV_CHOOSE) || row >= d->count))) {
        if (campaign->notice)
            campaign->notice("Recovery status changed. Check the point and try again.", 3900);
        return true;
    }
    points.choice = cancel ? (PointID){0} : d->rows[row].id;
    points.command = ++points.operation;
    points.action = cancel ? PO_CANCEL : PO_VOTE;
    points.armed = campaign->now;
    points.tx = 0;
    if (campaign->report)
        campaign->report("recovery.input", points.action, cancel ? 0 : d->rows[row].count, 0);
    return true;
}

#if defined(_WIN32) && !defined(POINTS_TEST)
void points_io(void) {
    static PointFiles mailbox;
    if (!points.dirty)
        return;
    points.dirty = false;
    if (!mailbox.ready)
        mailbox.ready = point_open(&mailbox);
    if (!mailbox.ready || !point_account(&mailbox, points.user, points.partner))
        return;

    /* .duo-display answers an earlier request, not the one about to be posted. */
    PointResponse reply;
    if (point_read(mailbox.read, &reply, sizeof reply) && point_equal(reply.session, mailbox.key)
        && reply.room == points.room && reply.serial > points.accepted) {
        points.reply = reply;
        points.deliver = true;
    }

    PointRequest *request = &points.next;
    request->session = mailbox.key;
    memcpy(request->owner, mailbox.owner, sizeof request->owner);
    memcpy(request->partner, mailbox.partner, sizeof request->partner);
    (void)point_write_request(&mailbox, request);
}
#endif
