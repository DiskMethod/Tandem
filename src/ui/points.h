#ifndef TANDEM_UI_POINTS_H
#define TANDEM_UI_POINTS_H

/* Included by menu.c after its row builder. No storage, actor, or network
   access here. Human-readable labels never identify a save. The
   launcher checks the full receipt and both explicit votes. */
const char *menu_point_status(unsigned code) {
    switch (code) {
        case P_SAVE:
            return "Saving";
        case P_SAFE:
            return "Point saved";
        case P_LOADED:
            return "Match verified";
        case P_ADVANCED:
            return "New progress";
        case P_RECHECK:
            return "Check restore";
        case P_UNPAIRED:
            return "Check both PCs";
        case P_RETRACTED:
            return "Progress missing";
        case P_DIFFER:
            return "Check progress";
        case P_VOTE:
            return "Waiting for wingmate";
        case P_INVITE:
            return "Review request";
        case P_CONFLICT:
            return "Different saves";
        case P_LOCK:
            return "Confirming";
        case P_EXIT:
            return "Ready to quit";
        case P_BAD_COPY:
        case P_UNAVAILABLE:
            return "Check backup";
        case P_LOCAL_QUIET:
            return "Service offline";
        case P_PEER_QUIET:
            return "Check partner";
        case P_REVIEW_INTERRUPTED:
            return "Check interrupted";
        case P_DAMAGED:
            return "Check save";
        case P_TITLE:
            return "Earlier saves";
        default:
            return "Checking";
    }
}

static const char *point_help(unsigned code) {
    switch (code) {
        case P_TITLE:
            return "Choose a save to review. Nothing changes until both pilots agree and quit.";
        case P_SETTLE:
            return "Checking both saves. Wait a few seconds in the garage or on the mission lists.";
        case P_SAVE:
            return "Making a recovery point. Wait for Point saved on both PCs.";
        case P_SAFE:
            return "Current campaign progress backed up. Choose a row only to review a restore.";
        case P_DIFFER:
            return "Progress differs. Check the last shared point before the next sortie.";
        case P_NO_FILE:
            return "No stable co-op file yet. New pilots get a point in the garage.";
        case P_UNAVAILABLE:
            return "Cannot verify local recovery data. Keep the launcher and profiles intact.";
        case P_LOCAL_QUIET:
            return "Your backup service stopped responding. No new point confirmed. Check your "
                   "Tandem installation.";
        case P_PEER_QUIET:
            return "No backup reply from your wingmate. Check Tandem on their PC before deploying.";
        case P_REVIEW_INTERRUPTED:
            return "The backup service stopped during a recovery check. Resolve it on both PCs "
                   "before deploying.";
        case P_VOTE:
            return "Waiting for your wingmate to accept. No files changed.";
        case P_INVITE:
            return "Your wingmate wants to load an earlier save. Review the request.";
        case P_CONFLICT:
            return "Different saves selected. Withdraw and select the same save.";
        case P_LOCK:
            return "Confirming both votes. Stay connected until both say ready to quit.";
        case P_EXIT:
            return "When both PCs are ready, quit AC6 normally within 10 minutes. Tandem will "
                   "reopen AC6.";
        case P_BAD_COPY:
            return "This copy failed verification. Choose an earlier point.";
        case P_DAMAGED:
            return "A co-op file failed its checks. No new point was made. Review earlier points.";
        case P_BUSY:
            return "AC6 is saving. Waiting for both files to settle.";
        case P_NO_JOURNAL:
            return "Waiting for both results. Both open Sortie > Missions after AC6 finishes "
                   "saving.";
        case P_CHANGED:
            return "Request canceled or changed. Check both screens before choosing again.";
        case P_RECHECK:
            return "AC6 loaded a different campaign record. Review the shared point before "
                   "continuing.";
        case P_UNPAIRED:
            return "Recovery not confirmed as a pair. Select the same point again on both PCs.";
        case P_RETRACTED:
            return "Missing clear or earlier game cycle. Previous point kept. Check both mission "
                   "lists.";
        case P_LOADED:
            return "AC6 loaded the expected campaign. Both pilots' records agree.";
        case P_ADVANCED:
            return "Both records agree and have advanced since recovery. Checking the new point.";
        default:
            return "Pair at the title or return to the garage to check shared points.";
    }
}

static void draw_points(CoMenu *menu, const Campaign *campaign, bool live, WingPanel *v) {
    const PointPanel *panel = live ? campaign->points : NULL;
    const PointDisplay *d = panel ? &panel->ui : NULL;
    unsigned code = panel ? panel->code : P_WAIT;
    FILL(v->head, "Load earlier save");
    if (!d || d->count > POINT_LIMIT) {
        FILL(v->summary, "Check the connection");
        row(menu, v, "Back", "", CHOICE_OPEN, WING_ACTIVE, 0);
        FILL(v->hint, "%s", point_help(P_WAIT));
        return;
    }
    int at = point_slot(d, menu->point);
    if (menu->page == WING_CONFIRM_POINT) {
        row(menu, v, "Go back", "Keep campaign", CHOICE_OPEN, WING_POINTS, 0);
        if (at < 0 || !(d->flags & PV_CHOOSE)) {
            FILL(v->summary, "Point no longer available");
            FILL(v->hint, "Check your wingmate and review the new list.");
            return;
        }
        const PointRow *r = &d->rows[at];
        FILL(v->head, "Load this save?");
        FILL(v->summary, "%.15s%s%.72s", r->when, *panel->title[at] ? ": " : "", panel->title[at]);
        bool matching = point_equal(r->id, d->other);
        v->points[v->rows] = r->id;
        row(menu, v, matching ? "Accept" : "Request load", "", CHOICE_REQUEST, 0, campaign->room);
        FILL(v->hint, "Both pilots lose later progress and purchases. Once both agree, quit "
                      "normally. Tandem will reopen AC6.");
        v->warning = true;
        return;
    }
    if (code == P_EXIT && (d->flags & PV_EXIT) && !point_empty(d->mine)) {
        if (!point_equal(menu->point, d->mine)) {
            menu->cursor = 0;
            menu->point = d->mine;
        }
        FILL(v->head, "Ready to quit");
        FILL(v->summary, "Both agreed. Quit AC6 normally to load the earlier save.");
        row(menu, v, "Close panel", "Return to AC6", CHOICE_OPEN, 0, 0);
        if (d->flags & PV_CANCEL) {
            v->points[v->rows] = d->mine;
            row(menu, v, "Withdraw request", "Keep progress", CHOICE_WITHDRAW, 0, campaign->room);
        }
        FILL(v->hint, "%s", point_help(code));
        return;
    }
    menu->point = (PointID){0};
    if (d->flags & PV_CANCEL) {
        FILL(v->summary, "%s", menu_point_status(code));
        v->points[v->rows] = d->mine;
        row(menu, v, "Withdraw request", "Keep current save", CHOICE_WITHDRAW, 0, campaign->room);
    } else
        FILL(v->summary, "%s", menu_point_status(code));
    for (unsigned i = 0; i < d->count; i++) {
        const PointRow *r = &d->rows[i];
        char name[84], detail[40];
        bool theirs = point_equal(r->id, d->other);
        FILL(name, "%.62s", *panel->title[i] ? panel->title[i] : r->when);
        FILL(detail, "%s", theirs ? "Requested" : *panel->title[i] ? r->when : "");
        v->points[v->rows] = r->id;
        row(menu, v, name, detail, (d->flags & PV_CHOOSE) ? CHOICE_REVIEW : CHOICE_OFF, 0,
            campaign->room);
    }
    if (!d->count)
        row(menu, v,
            code == P_LOCAL_QUIET || code == P_PEER_QUIET || code == P_REVIEW_INTERRUPTED
                ? "Earlier saves unavailable"
                : "No shared saves yet",
            "", CHOICE_OFF, 0, 0);
    row(menu, v, "Back", "", CHOICE_OPEN, WING_ACTIVE, 0);
    v->warning = code == P_LOCAL_QUIET || code == P_PEER_QUIET || code == P_CONFLICT
                 || code == P_DIFFER || code == P_UNAVAILABLE || code == P_BAD_COPY
                 || code == P_RECHECK || code == P_DAMAGED || code == P_UNPAIRED
                 || code == P_RETRACTED || code == P_REVIEW_INTERRUPTED;
    FILL(v->hint, "%s", point_help(code));
    if (!d->count && code == P_TITLE)
        FILL(v->hint,
             "In the garage, both open Sortie > Missions. Wait for Point saved before selecting.");
}
#endif
