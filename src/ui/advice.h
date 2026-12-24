#ifndef TANDEM_PILOT_ADVICE_H
#define TANDEM_PILOT_ADVICE_H

/* An issue is a current fact, not a delayed sentence. The producer
   decides when it is real; the UI decides how to describe it. Keys are
   local and short enough for diagnostics, never user-facing error codes. */
typedef struct {
    unsigned id;
    const char *brief, *line;
} PilotAdvice;

enum {
    ADVICE_POINT = 32,
    ADVICE_OFFLINE = 64,
    ADVICE_RETRY,
    ADVICE_RESTART,
    ADVICE_ROUTE,
    ADVICE_CHOICE,
    ADVICE_SPLIT,
    ADVICE_REVIEW,
    ADVICE_MAP,
    ADVICE_PARAMS,
    ADVICE_PARTS,
    ADVICE_MISSION,
    ADVICE_PICK,
    ADVICE_CONNECTED
};

_Static_assert(ISSUE_COUNT < ADVICE_POINT && ADVICE_POINT + P_REVIEW_INTERRUPTED < ADVICE_OFFLINE,
               "advisory domains");

static PilotAdvice story_advice(enum StoryIssue problem) {
    static const PilotAdvice table[ISSUE_COUNT] = {
#define EVENT(code, brief, line) [code] = {code, brief, line}
        EVENT(ISSUE_RECORDS, "PROGRESS DIFFERS",
              "Campaign progress differs. Check both mission lists before deploying."),
        EVENT(ISSUE_UNLOCKS, "MISSIONS DIFFER",
              "Different missions unlocked. Compare both lists before deploying."),
        EVENT(ISSUE_CONTINUATION, "MISSION TRANSITION",
              "Missions did not advance together. Check both lists before deploying."),
        EVENT(ISSUE_CYCLE, "CYCLE UNCONFIRMED",
              "New cycle not confirmed. Check both campaigns before deploying."),
        EVENT(ISSUE_UNREADABLE, "RECORD UNAVAILABLE",
              "Campaign record unavailable. Reopen Missions on both screens."),
        EVENT(ISSUE_UNCREDITED, "RESULT UNCONFIRMED",
              "Mission clear unconfirmed. Check both mission lists before deploying."),
        EVENT(ISSUE_CHAIN_GAP, "MISSION TRANSITION",
              "Still on different missions? Return to title and pair again together."),
        EVENT(ISSUE_STARTS, "CHECKPOINTS DIFFER",
              "Different starting points. Restart the mission together or return to garage."),
        EVENT(ISSUE_ONE_FAILED, "WINGMAN FAILED",
              "Wingman failed. Choose the same restart on both AC6 menus."),
        EVENT(ISSUE_CHECKPOINT, "WINGMAN FAILED",
              "Wingman failed. Both choose Restart from Checkpoint in AC6."),
        EVENT(ISSUE_CHOICE_MISSING, "DECISION PENDING",
              "Missing a choice prompt? Wait for AC6 or restart together."),
        EVENT(ISSUE_CHOICE_WAIT, "DECISION PENDING",
              "Choice not confirmed by both games. If stuck, restart together."),
        EVENT(ISSUE_CHOICE_VETO, "CHOICE DECLINED",
              "Choice declined. Restart together to choose again."),
        EVENT(ISSUE_REGROUP, "REGROUP",
              "Contact interrupted. Agree on a restart or return to the garage."),
        EVENT(ISSUE_MOTION, "RESTORING CONTACT", "Waiting for both ACs to reconnect."),
        EVENT(ISSUE_NO_PAUSE, "PAUSE UNAVAILABLE",
              "Local pause unavailable. Hold position until both pilots regroup."),
        EVENT(ISSUE_ROUTE, "PROGRESS DIFFERS",
              "Campaign progress differs. Compare results before continuing.")
#undef EVENT
    };
    return (unsigned)problem < ISSUE_COUNT ? table[problem] : (PilotAdvice){0};
}

static PilotAdvice point_advice(const Campaign *campaign) {
    const PointPanel *p = campaign->points;
    if (!p || p->code != p->advice || !campaign->point_advice)
        return (PilotAdvice){0};
    const char *line = NULL;
    switch (p->code) {
        case P_SAFE:
            if (p->saved_at && campaign->now >= p->saved_at && campaign->now - p->saved_at < 12000
                && p->ui.count && !point_empty(p->ui.rows[0].id)
                && (p->ui.flags & (PV_CURRENT | PV_PROTECTED)) == (PV_CURRENT | PV_PROTECTED))
                line = "Point saved. Both campaign records match.";
            break;
        case P_DIFFER:
            line = "Progress differs. Compare both mission lists before deploying.";
            break;
        case P_UNAVAILABLE:
            line = "Backups unavailable. Check Load Earlier Save before deploying.";
            break;
        case P_LOCAL_QUIET:
            line = "Your backup service stopped responding. No new shared backup confirmed.";
            break;
        case P_PEER_QUIET:
            line = "No backup reply from your wingman. No new shared backup confirmed.";
            break;
        case P_REVIEW_INTERRUPTED:
            line = "Recovery interrupted. Check both campaigns before deploying.";
            break;
        case P_BAD_COPY:
            line = "Save failed verification. Choose another save in CO-OP.";
            break;
        case P_DAMAGED:
            line = "Co-op save failed verification. No new point saved.";
            break;
        case P_INVITE:
            line = "Wingmate requested an earlier save. Review it in CO-OP.";
            break;
        case P_CONFLICT:
            line = "Different saves selected. Withdraw and choose the same save.";
            break;
        case P_EXIT:
            line = "Quit AC6 normally to load the earlier save. Tandem will reopen AC6.";
            break;
        case P_RECHECK:
            line = "Different progress loaded. Check Load Earlier Save in CO-OP.";
            break;
        case P_UNPAIRED:
            line = "Restore incomplete. Select the same earlier save on both PCs.";
            break;
        case P_RETRACTED:
            line = "Progress missing. Previous point kept. Check both mission lists.";
            break;
    }
    return line ? (PilotAdvice){ADVICE_POINT + p->code, menu_point_status(p->code), line}
                : (PilotAdvice){0};
}

static PilotAdvice pilot_advice(const Campaign *campaign) {
    if (!campaign || !campaign->linked || !campaign->room || story_personal(campaign->mission))
        return (PilotAdvice){0};
    PilotAdvice a = story_advice(story_issue()), p = point_advice(campaign);
    if (p.id
        && (p.id == ADVICE_POINT + P_DAMAGED || p.id == ADVICE_POINT + P_RETRACTED
            || p.id == ADVICE_POINT + P_UNPAIRED || p.id == ADVICE_POINT + P_RECHECK
            || p.id == ADVICE_POINT + P_EXIT || p.id == ADVICE_POINT + P_REVIEW_INTERRUPTED))
        return p;
    if (a.id)
        return a;
    switch (td_current(campaign->content, campaign->room, campaign->epoch, campaign->mission,
                       campaign->now)) {
        case TD_LAYOUT:
        case TD_MAP_SPAN:
            return (PilotAdvice){ADVICE_MAP, "MAP DATA DIFFERS",
                                 "Enemy layout differs from this build. Some enemies cannot sync. "
                                 "Check game files."};
        case TD_PLAYER_SHOTS:
        case TD_NPC_SHOTS:
        case TD_PLAYER_ACTIONS:
        case TD_NPC_ACTIONS:
            return (PilotAdvice){
                ADVICE_PARAMS, "WEAPON DATA DIFFERS",
                "Weapon data differs from this build. Some attacks cannot sync. Check game files."};
        case TD_PART:
            return (PilotAdvice){
                ADVICE_PARTS, "AC PART NOT SUPPORTED",
                "This build cannot share your equipment. Change parts or check game files."};
        case TD_MISSION:
            return (PilotAdvice){ADVICE_MISSION, "MISSION NOT SUPPORTED",
                                 "This campaign mission is not supported by your Tandem build."};
        default:
            return p;
    }
}

const char *squad_warning(const Campaign *campaign) {
    PilotAdvice a = pilot_advice(campaign);
    /* The developer panel retains detailed recovery status. Don't hold
       an ordinary success over the fallback UI's content. */
    if (a.id == ADVICE_POINT + P_SAFE && campaign->now - campaign->points->saved_at >= 2600)
        return NULL;
    return a.line;
}
#endif
