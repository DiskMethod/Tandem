#ifndef TANDEM_STORY_PROTOCOL_H
#define TANDEM_STORY_PROTOCOL_H

/* Peer controls are observations and ballots, not instructions to
   mutate a remote process. A fresh local menu owner is still mandatory. */
static void set_pause_state(const Campaign *campaign, bool desired) {
    StoryFrame *local = &story.me;
    local->revision = (local->revision & ~1u) + 2u;
    if (!local->revision)
        local->revision = 2;
    local->revision |= (unsigned)campaign->host;
    local->pause = (uint8_t)desired;
    local->opened = PAUSE_OPENING;
    story.pause_back = story.pause_since = 0;
    atomic_store(&control.resume, 0);
    story.urgent = true;
    trace(campaign, "story.pause", local->live, local->revision, desired);
}

static void cancel_controls(const Campaign *campaign) {
    StoryFrame *local = &story.me;
    if (local->pause)
        set_pause_state(campaign, false);
    if (local->clip)
        story.urgent = true;
    local->scene = local->clip = local->skip = 0;
    story.pause_token = story.clip_token = 0;
    story.skippable = false;
    release_controls();
}

static void skip_tick(const Campaign *campaign, bool eligible) {
    StoryFrame *local = &story.me, *peer = &story.peer;
    uint64_t probe = eligible ? atomic_load(&control.probe) : 0;
    bool done = story.clip_token && atomic_load(&control.skipped) == story.clip_token;
    if (done && !story.clip_at) {
        story.clip_at = campaign->now;
        trace(campaign, "story.skip", local->live, local->scene, 2);
        story.urgent = true;
    }
    /* Retain a just-sent receipt after AC6 starts fading. The other
       screen can still consume its own vote. Never match a new movie. */
    if (probe != story.clip_token
        && (probe || !eligible || !done || !recent(campaign->now, story.clip_at, 2200))) {
        story.clip_token = probe;
        story.clip_at = 0;
        local->scene = (uint32_t)probe;
        local->clip = (uint32_t)(probe >> 32);
        local->skip = 0;
        done = false;
        story.urgent = true;
        atomic_store(&control.skip, 0);
        if (probe)
            trace(campaign, "story.clip", local->live, local->scene, local->clip);
    }
    if (local->skip && (!peer->clip || peer->scene != local->scene || local->skip != peer->clip)) {
        local->skip = 0;
        story.urgent = true;
    }
    story.skippable = probe && !done && peer->clip && peer->scene == local->scene;
    if (!story.skippable) {
        if (campaign->action == CAMPAIGN_SKIP)
            note(campaign, "Both pilots need to be in the same skippable cutscene.");
        atomic_store(&control.skip, 0);
        return;
    }
    if (campaign->action == CAMPAIGN_SKIP && !local->skip
        && (!campaign->action_clip || campaign->action_clip == story_skip_ticket())) {
        local->skip = peer->clip;
        story.urgent = true;
        trace(campaign, "story.skip", local->live, local->scene, 1);
    } else if (local->skip && campaign->action == CAMPAIGN_DECLINE && peer->skip != local->clip) {
        local->skip = 0;
        story.urgent = true;
    }
    if (local->skip == peer->clip && peer->skip == local->clip) {
        atomic_store(&control.skip, probe);
        say("Both chose Skip. Waiting for AC6.");
    } else {
        atomic_store(&control.skip, 0);
        if (local->skip)
            say("Skip requested. Waiting for your wingmate. Decline cancels.");
        else if (peer->skip == local->clip)
            say("Your wingmate voted to skip. Choose Skip to agree.");
    }
}

static void controls_tick(const Campaign *campaign) {
    StoryFrame *m = &story.me, *peer = &story.peer;
    bool same = same_attempt(campaign);
    bool flow = campaign->state && campaign->state->gate == GATE_INACTIVE;
    bool shared_entry = !m->menu_mode && !peer->menu_mode
                        && ((!m->live && !peer->live && !m->pending && !peer->pending)
                            || (m->pending && peer->pending == m->pending
                                && m->consent == m->pending && peer->consent == m->consent));
    if (m->hall.source || peer->hall.source)
        shared_entry = hall_equal(&m->hall, &peer->hall);
    bool lost = story.departure.anchor.ticket && !story.departure.eligible
                && duo_silence(&story.departure, campaign->now) >= DUO_HICCUP;
    if (lost || story_personal(campaign->mission) || story_personal(campaign->peer_mission) || !flow
        || (!same && !shared_entry)) {
        cancel_controls(campaign);
        return;
    }
    uint64_t now = campaign->now;
    bool here = same && m->mode && !m->pending && !peer->pending && !m->film && !peer->film;
    bool live = here && m->focus && peer->focus;
    /* Only opening the pause or finishing its handoff changes the
       revision. Simultaneous writes tie-break on the host bit. */
    bool displayed = m->pause != 0;
    if (same && peer->revision && (!m->revision || (int32_t)(peer->revision - m->revision) > 0)) {
        m->revision = peer->revision;
        m->pause = peer->pause;
        story.urgent = true;
        story.pause_back = story.pause_since = 0;
        atomic_store(&control.resume, 0);
    }
    unsigned events = atomic_exchange(&control.observations, 0);
    if (events)
        trace(campaign, "story.pause-input", m->live, events, live);
    uint64_t manual = atomic_load(&control.manual);
    bool opened = story.pause_token && atomic_load(&control.opened) == story.pause_token;
    bool closed = story.pause_token && atomic_load(&control.closed) == story.pause_token;
    bool stopped = story.pause_token && atomic_load(&control.pages.pause_ack) == story.pause_token
                   && recent(callback_now(), atomic_load(&control.pages.pause_checked), 330);
    if (m->pause
        && (!here
            || (story.pause_token && !closed && !stopped
                && ((atomic_load(&control.failed) == story.pause_token
                     && !recent(now, story.pause_at, 330))
                    || (!opened && !recent(now, story.pause_at, 5000)))))) {
        if (here && !opened && !closed)
            note(campaign,
                 "AC6 couldn't open the shared pause. Close any active prompt and try again.");
        set_pause_state(campaign, false);
    }
    if (manual && manual != story.pause_manual) {
        story.pause_manual = manual;
        if ((!m->pause || closed)
            && (live
                || (here && story_approved(campaign)
                    && atomic_load(&control.held) == STORY_CAMPAIGN))) {
            /* Esc again while waiting is a new physical pause, not
               another release of the old generation. */
            if (closed) {
                story.pause_token = 0;
                closed = opened = stopped = false;
            }
            set_pause_state(campaign, true);
        }
    }
    if (campaign->action == CAMPAIGN_PAUSE) {
        if (story.input.reader.waiting && !displayed)
            note(campaign, "Play resumes when both pilots finish reading.");
        else if (displayed && m->pause)
            story.pause_back = story.pause_token;
        else if (!displayed && live && !m->pause)
            set_pause_state(campaign, true);
        else if (!displayed && !m->pause)
            note(campaign, "Pause is available while both pilots are in the same mission.");
    }
    /* Before, dismissing either menu revoked both map leases immediately.
       The other pilot could still be editing System or reading a dialog.
       Keep the simulation vote until the other AC6 owner closes too. A
       map-only hold has no owned ticket to release. No timer is a vote. */
    bool asked = here && m->pause && peer->opened == PAUSE_BACK && peer->revision == m->revision
                 && recent(now, story.rx, 450);
    bool local = m->pause && story.pause_token && story.pause_back == story.pause_token;
    bool empty = !opened && !atomic_load(&control.held);
    if (asked && (closed || empty))
        set_pause_state(campaign, false);
    if (story.pause_token && !m->pause)
        story.pause_token = 0;
    if (!story.pause_token && m->pause) {
        story.pause_token = ((uint64_t)serial() << 32) | m->live;
        story.pause_at = now;
        story.pause_back = story.pause_since = 0;
    }
    bool back = m->pause && (closed || (local && empty));
    unsigned was_open = m->opened;
    m->opened = back ? PAUSE_BACK : m->pause && (opened || stopped) ? PAUSE_HELD : PAUSE_OPENING;
    if (was_open != m->opened) {
        trace(campaign, "story.paused", m->live, m->revision, m->opened);
        if (m->opened == PAUSE_HELD && !opened)
            trace(campaign, "story.map-stop", m->live, m->revision, 1);
        story.urgent = true;
    }
    if (!back)
        story.pause_since = 0;
    else if (!story.pause_since)
        story.pause_since = now;
    atomic_store(&control.actor,
                 (live || (here && m->pause)) && campaign->self ? campaign->self->actor : 0);
    atomic_store(&control.activity, (live || (here && m->pause)) ? story_activity(m->live) : 0);
    atomic_store(&control.lease, callback_now() + 900);
    atomic_store(&control.resume, (asked || local) ? story.pause_token : 0);
    atomic_store(&control.pause, story.pause_token);
    if (m->pause && !field_action(m->plan.kind)) {
        if (back) {
            if (!recent(now, story.pause_since, 600)) {
                story.cue = CUE_PAUSE_BACK;
                say("Waiting for your wingmate to finish in the menu.");
            }
        } else if (asked)
            say("Back out to Pause to resume together.");
        else if (!m->opened || !peer->opened)
            say("Synchronizing pause with your wingmate...");
        else if (!opened)
            say("Paused together. Waiting for the pause menu.");
        else
            say("Paused together. Either pilot can resume.");
    }
    skip_tick(campaign, m->cue.phase != CINE_WAIT && !m->pause && (same || shared_entry));
}
#endif
