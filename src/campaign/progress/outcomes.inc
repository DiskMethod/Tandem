#ifndef TANDEM_STORY_OUTCOME_TICK_H
#define TANDEM_STORY_OUTCOME_TICK_H
#include "campaign/progress/tally.h"

/* This receipt follows the last admitted attempt into the garage even
   after the pilot and map objects have gone. It is NOT a save checkpoint. */
static uint32_t outcome_stamp(uint64_t room, const DuoArrival *anchor) {
    uint64_t v = room;
    const uint64_t parts[] = {anchor->host, anchor->wing, anchor->ticket};
    for (unsigned i = 0; i < 3; i++) {
        v ^= parts[i];
        v *= UINT64_C(0x9e3779b97f4a7c15);
        v ^= v >> 29;
    }
    uint32_t stamp = (uint32_t)(v ^ (v >> 32));
    return stamp ? stamp : 1;
}

static unsigned outcome_route(const OutcomeWire *r) {
    if (r->edges & ESD_CYCLE)
        return 4;
    if (r->edges & ESD_FOLLOW)
        return 3;
    if (r->edges & ESD_OTHER)
        return 2;
    return r->edges & ESD_RESULTS ? 1 : 0;
}

static void outcome_observe(const Campaign *campaign, OutcomeWork *outcome, OutcomeWire *r,
                            uint64_t raw) {
    if (!outcome->token || raw >> 8 != outcome->token || (uint8_t)raw == r->edges)
        return;
    uint8_t before = r->edges;
    r->edges = (uint8_t)raw;
    story.urgent = true;
    trace(campaign, "story.sequence", r->id, r->mode, r->edges);
    tally_trace(campaign, outcome, r, (uint8_t)(r->edges & ~before), 0);
    /* Only local evidence can create or settle a receipt. A result
       request is NOT proof of an updated journal, a successor load or
       even that the queued ending callback has run yet. */
    if (r->mode == MODE_STORY) {
        if ((r->edges & ESD_CLEAR) && !(before & (ESD_CLEAR | ESD_CYCLE))) {
            if (!outcome->required)
                outcome->expected_cycle = outcome->origin;
            outcome->required |= bit_for(r->id);
            outcome->expected |= bit_for(r->id);
            /* A later clear can explain a skipped post-restore garage
               only for a locally admitted, originally uncleared sortie.
               Never credit a departure, replay or incoming claim. */
            if (outcome->entered_uncleared && outcome->claim_cycle == outcome->origin) {
                outcome->fresh_claims |= bit_for(r->id);
                if (outcome->chain_leg == r->id)
                    outcome->chain_claims |= bit_for(r->id);
            }
        }
        if ((r->edges & ~before) & (ESD_FOLLOW | ESD_CYCLE)) {
            story.me.handoff = r->edges & ESD_CYCLE ? NEXT_CYCLE : NEXT_CHAIN;
            outcome->source = r->id;
            outcome->from_cycle = outcome->origin;
            outcome->from_chapter = outcome->chapter;
        }
    }
}

enum {
    BOOK_NONE,
    BOOK_AGREE,
    BOOK_PENDING,
    BOOK_SPLIT,
    BOOK_UNCREDITED,
    BOOK_BRANCH,
    BOOK_AVAILABLE,
    BOOK_CYCLE,
    BOOK_CHAIN,
    BOOK_UNPROVEN
};

static bool matching_books(const StoryFrame *a, const StoryFrame *b) {
    return a->book && b->book && a->cycle && a->cycle == b->cycle && a->chapter == b->chapter
           && a->cleared == b->cleared && a->locked == b->locked && a->available == b->available;
}

static bool result_disputed(const StoryFrame *local, const StoryFrame *peer) {
    const OutcomeWire *a = &local->outcome, *b = &peer->outcome;
    if (a->mode != MODE_STORY || !same_outcome(a, b)
        || (story.outcome.rolled && story.outcome.source == a->id)
        || ((a->edges | b->edges) & (ESD_CYCLE | ESD_FOLLOW)))
        return false;
    /* A missing callback cannot impeach a real, shared award. Conversely
       the results screen by itself isn't an award, even on both PCs. */
    return ((a->edges | b->edges) & ESD_RESULTS)
           && !((local->cleared & peer->cleared) & bit_for(a->id));
}

static bool outcome_pending(const StoryFrame *local, const StoryFrame *peer) {
    return local->due || peer->due || local->handoff || peer->handoff
           || result_disputed(local, peer);
}

static bool next_book_seen(const StoryFrame *local, const OutcomeWork *outcome) {
    if (!outcome->from_cycle || !local->book || !local->cycle)
        return false;
    /* At cycle 9999 the raw counter stops advancing. Require a real return to an earlier chapter
     * with a fresh, playable journal. Equal counters, peer assertions and timeouts are
     * insufficient. */
    return outcome->from_cycle < 10000
               ? local->cycle == outcome->from_cycle + 1
               : local->cycle == 10000 && local->chapter < outcome->from_chapter && local->available
                     && !(local->cleared & bit_for(outcome->source));
}

static void settle_outcome(const Campaign *campaign, OutcomeWork *outcome, StoryFrame *local,
                           bool arrived) {
    const OutcomeWire *r = &local->outcome;
    /* The sole blank-journal admission is a joint new game. Its first
       real book can arrive after the opening mission has ended. */
    if (TD_INITIAL_CONTRACT && !outcome->expected_cycle
        && outcome->required == bit_for(TD_INITIAL_CONTRACT) && local->book && local->cycle)
        outcome->expected_cycle = local->cycle;
    if (!local->handoff && r->mode == MODE_STORY && local->book && local->cycle
        && outcome->origin) {
        const SequenceArea *s = sequence_area(story_map(r->id));
        /* A pilot can miss the queued callback while their own counter
           still genuinely advances. Only accept a local observation on
           one of the three actual ending routes, never an incoming bit. */
        if (s && s->ending && !outcome->rolled && local->cycle == outcome->origin + 1) {
            outcome->source = r->id;
            outcome->from_cycle = outcome->origin;
            outcome->from_chapter = outcome->chapter;
            local->handoff = NEXT_CYCLE;
        } else if (outcome->rolled && !next_book_seen(local, outcome)) {
            trace(campaign, "story.cycle-revert", outcome->source, outcome->from_cycle,
                  local->cycle);
            local->handoff = NEXT_CYCLE;
            outcome->rolled = false;
            story.urgent = true;
        }
    }
    if (local->handoff == NEXT_CYCLE && next_book_seen(local, outcome)) {
        if (!outcome->rolled)
            trace(campaign, "story.cycle-ok", outcome->source, outcome->from_cycle, local->cycle);
        if (outcome->expected_cycle == outcome->from_cycle)
            outcome->expected = outcome->required = outcome->settled = 0;
        outcome->fresh_claims = 0;
        outcome->claim_cycle = 0;
        outcome->entered_uncleared = false;
        outcome->chain_claims = 0;
        outcome->chain_leg = 0;
        local->handoff = NEXT_NONE;
        outcome->rolled = true;
        story.urgent = true;
    }
    if (arrived && local->handoff == NEXT_CHAIN && local->mode == MODE_STORY && outcome->from_cycle
        && local->cycle == outcome->from_cycle) {
        const Contract *src = contract(outcome->source);
        unsigned kind = local->duo.ticket & 255;
        if (src && src->follow == local->live && (kind == DUO_CHAIN || kind == DUO_SORTIE)) {
            trace(campaign, "story.follow-ok", outcome->source, local->live, kind);
            local->handoff = NEXT_NONE;
            story.urgent = true;
        }
    }
    if (local->book && local->cycle && outcome->required
        && local->cycle == outcome->expected_cycle) {
        uint64_t credited = outcome->expected & local->cleared;
        uint64_t retracted = outcome->required & ~outcome->expected & ~local->cleared;
        if (credited || retracted)
            for (unsigned i = 0; i < TD_PROGRESS_COUNT; i++) {
                if ((credited | retracted) & (UINT64_C(1) << i))
                    trace(campaign,
                          credited & (UINT64_C(1) << i) ? "story.verified" : "story.unverified",
                          td_mission_at(i), local->cycle, local->chapter);
            }
        /* A single transient bit while the result is being written must
           not waive the check if it disappears before the next load. */
        outcome->expected = outcome->required & ~local->cleared;
        outcome->settled &= local->cleared;
    } else if (outcome->required && local->book && local->cycle && outcome->expected_cycle) {
        /* A record from another cycle can't attest a previously seen
           clear. The three real rollover routes retire the obligation
           above. A temporary mismatch can heal on the next valid read. */
        outcome->expected = outcome->required;
        outcome->settled = 0;
    }
    uint16_t due = 0;
    if (outcome->expected)
        for (unsigned i = 0; i < TD_PROGRESS_COUNT; i++) {
            if (outcome->expected & (UINT64_C(1) << i)) {
                due = td_mission_at(i);
                break;
            }
        }
    if (due != local->due) {
        local->due = due;
        story.urgent = true;
    }
}

static bool interactive_garage(const StoryFrame *frame) {
    return !frame->focus && !frame->live && !frame->film && !reel_busy(&frame->reel)
           && !frame->pending
           && (frame->menu_mode || frame->duo.activity == DUO_GARAGE
               || frame->duo.activity == DUO_DESIGN || frame->duo.activity == DUO_STORE
               || frame->duo.activity == DUO_SELECT);
}

/* A delayed frame does not erase a persistent problem, but one's
   absence never constitutes a new settlement or a positive result.
   Only a fresh frame on each side may retire a journal obligation. */
static bool diagnostic_garage(const StoryFrame *frame) {
    return interactive_garage(frame)
           || (frame->duo.activity == DUO_GARAGE_GAP && !frame->focus && !frame->live
               && !frame->film && !reel_busy(&frame->reel) && !frame->pending);
}

/* A split between the forced source and destination is normal for the
   duration of loading. If it persists beyond multiple healthy exchanges,
   say how to regroup. Do NOT restart, attach or warp either pilot. */
static const Contract *chain_behind(const StoryFrame *early, const StoryFrame *late) {
    if (!early->focus || early->mode != MODE_STORY)
        return NULL;
    const Contract *src = NULL;
    if (late->focus && late->mode == MODE_STORY)
        src = contract(late->live);
    else if (diagnostic_garage(late) && late->handoff == NEXT_CHAIN)
        src = contract(late->outcome.id);
    return src && src->follow && src->follow == early->live ? src : NULL;
}

static void chain_diagnostic(const Campaign *campaign, bool fresh, OutcomeWork *outcome,
                             const StoryFrame *local, const StoryFrame *peer) {
    const Contract *src = chain_behind(local, peer);
    if (!src)
        src = chain_behind(peer, local);
    if (!fresh || !src || local->film || peer->film || reel_busy(&local->reel)
        || reel_busy(&peer->reel) || local->pause || peer->pause
        || duo_silence(&story.departure, campaign->now) >= DUO_HICCUP) {
        outcome->chain_at = 0;
        if (!src)
            outcome->chain_warned = false;
        return;
    }
    if (!outcome->chain_at)
        outcome->chain_at = campaign->now;
    if (recent(campaign->now, outcome->chain_at, 30000))
        return;
    story.issue = ISSUE_CHAIN_GAP;
    if (!outcome->chain_warned) {
        trace(campaign, "story.chain-gap", src->id, src->follow, local->live);
        note(campaign, "Still on different missions? Check both screens before continuing.");
        outcome->chain_warned = true;
    }
    say("AC6 has not continued together. If stuck, both return to title and pair again before "
        "Continue.");
}

static void claim_chain_admit(OutcomeWork *outcome, const StoryFrame *local) {
    unsigned kind = local->duo.ticket & 255;
    const Contract *prev = contract(outcome->chain_leg);
    bool eligible = outcome->entered_uncleared && local->cycle == outcome->claim_cycle
                    && local->mode == MODE_STORY;
    bool follow = eligible && prev && kind == DUO_CHAIN && local->handoff == NEXT_CHAIN
                  && prev->id == outcome->source && prev->follow == local->live
                  && outcome->from_cycle == local->cycle
                  && (outcome->chain_claims & bit_for(prev->id))
                  && !(outcome->chain_claims & bit_for(local->live));
    bool retry = eligible && local->live == outcome->chain_leg
                 && (kind == DUO_CHECKPOINT || kind == DUO_RESTART || kind == DUO_NATIVE)
                 && !(outcome->chain_claims & bit_for(local->live));
    if ((!follow && !retry) || (outcome->chain_claims & ~outcome->required))
        outcome->chain_claims = 0;
    outcome->chain_leg = eligible ? local->live : 0;
}

static void outcome_tick(const Campaign *campaign, bool fresh) {
    StoryFrame *local = &story.me, *peer = &story.peer;
    OutcomeWork *outcome = &story.outcome;
    OutcomeWire *r = &local->outcome;
    const DuoArrival *anchor = &story.departure.anchor;
    bool arrived = local->live && story_approved(campaign) && anchor->host && anchor->wing
                   && anchor->ticket && anchor->ticket == local->duo.ticket
                   && (campaign->host ? anchor->host : anchor->wing) == campaign->epoch
                   && (campaign->host ? anchor->wing : anchor->host) == campaign->peer_epoch;
    bool same = local->live && local->live == r->id && local->mode == r->mode
                && outcome->epoch == local->epoch
                && (!arrived || r->stamp == outcome_stamp(campaign->room, anchor));
    if (outcome->token) {
        uint64_t raw = same ? atomic_load(&bridge.outcome) : atomic_exchange(&bridge.outcome, 0);
        uint64_t path =
            same ? atomic_load(&bridge.result_path) : atomic_exchange(&bridge.result_path, 0);
        uint64_t checks =
            same ? atomic_load(&bridge.loss_reads) : atomic_exchange(&bridge.loss_reads, 0);
        if (checks >> 8 == outcome->token && (uint8_t)checks != outcome->losses) {
            const uint16_t *keys = loss_flags(r->id);
            if (keys)
                for (unsigned n = 0; n < 4 && keys[n]; n++)
                    if ((checks & ~outcome->losses) & (1u << n))
                        trace(campaign, "story.loss-input", r->id, r->stamp, keys[n]);
            outcome->losses = (uint8_t)checks;
        }
        if (path >> 8 == outcome->token && (uint8_t)path != outcome->path) {
            outcome->path = (uint8_t)path;
            trace(campaign, "story.result-path", r->id, r->stamp, outcome->path);
        }
        outcome_observe(campaign, outcome, r, raw);
        if (!same)
            outcome->token = 0;
    }
    if (!same && local->live) {
        *r = (OutcomeWire){0};
        outcome->when = 0;
        outcome->last = 0;
        outcome->warned = false;
    }
    if (!outcome->token && arrived) {
        /* A forced handoff is not a garage settlement. Carry the
           earlier local claims through the successor and its retries:
           even two brief clear bits can disappear during that load. */
        if (local->cycle && local->cycle == outcome->expected_cycle)
            outcome->required &=
                outcome->expected | ~(local->cleared & peer->cleared & outcome->settled);
        outcome->settled = 0;
        outcome->rolled = false;
        outcome->verified_turn = 0;
        if (local->book && local->cycle && outcome->claim_cycle != local->cycle) {
            outcome->fresh_claims = 0;
            outcome->claim_cycle = local->cycle;
            outcome->chain_claims = 0;
            outcome->chain_leg = 0;
        }
        outcome->entered_uncleared = local->mode == MODE_STORY && local->book && local->cycle
                                     && !(local->cleared & bit_for(local->live));
        claim_chain_admit(outcome, local);
        outcome->token = ((uint64_t)serial() << 24) | ((uint64_t)local->mode << 16) | local->live;
        outcome->epoch = local->epoch;
        outcome->origin = local->cycle;
        outcome->chapter = local->chapter;
        *r = (OutcomeWire){outcome_stamp(campaign->room, anchor), local->live, local->mode, 0};
        trace(campaign, "story.sequence-open", local->live, local->mode, local->cycle);
        trace(campaign, "story.receipt", r->id, r->stamp, r->mode);
        tally_trace(campaign, outcome, r, 0, 1);
        outcome->finish_seen = 0;
        outcome->path = 0;
        atomic_store(&bridge.result_path, outcome->token << 8);
        outcome->losses = 0;
        atomic_store(&bridge.loss_reads, outcome->token << 8);
        atomic_store(&bridge.outcome, outcome->token << 8);
        story.urgent = true;
    }
    if (outcome->token)
        atomic_store(&bridge.outcome_until, callback_now() + FRESH);
    if (outcome->token && !outcome->origin && local->cycle
        && !(r->edges & (ESD_CLEAR | ESD_FOLLOW | ESD_CYCLE))) {
        outcome->origin = local->cycle;
        outcome->chapter = local->chapter;
    }
    settle_outcome(campaign, outcome, local, arrived);
    /* A menu-independent snapshot may need to refer to the previous
       journal after AC6 has already replaced it. Never manufacture that
       proof from a new-game counter or an incoming command. */
    if (!outcome->rolled && r->stamp && r->mode == MODE_STORY && local->book && local->cycle
        && local->cycle == outcome->origin && (r->edges & ESD_CLEAR)) {
        uint64_t earned = bit_for(r->id);
        outcome->verified_turn = outcome->entered_uncleared && outcome->claim_cycle == local->cycle
                                         && (local->cleared & outcome->fresh_claims & earned)
                                         && !(outcome->expected & earned)
                                     ? r->stamp
                                     : 0;
    }
    chain_diagnostic(campaign, fresh, outcome, local, peer);
    /* Don't flag normal transition skew. Only present a discrepancy in
       an interactive garage when neither pilot is still in the sortie.
       Never request a flag change, mission replay or file restoration. */
    bool garage = fresh && duo_silence(&story.departure, campaign->now) < DUO_HICCUP
                  && diagnostic_garage(local) && diagnostic_garage(peer);
    if (!garage) {
        outcome->when = 0;
        return;
    }
    if (outcome->required && interactive_garage(local) && interactive_garage(peer)
        && story.writer == WRITER_IDLE && local->cycle == outcome->expected_cycle
        && matching_books(local, peer) && !outcome_pending(local, peer) && !waiting_result())
        outcome->settled = outcome->required & local->cleared;
    bool paired = same_outcome(r, &peer->outcome);
    unsigned here = outcome_route(r), there = paired ? outcome_route(&peer->outcome) : 0;
    unsigned code = !local->book || !peer->book || !local->cycle || !peer->cycle ? BOOK_PENDING
                    : !matching_books(local, peer)
                        ? (local->cleared == peer->cleared && local->locked == peer->locked
                                   && local->chapter == peer->chapter && local->cycle == peer->cycle
                               ? BOOK_AVAILABLE
                               : BOOK_SPLIT)
                    : (local->handoff == NEXT_CYCLE || peer->handoff == NEXT_CYCLE) ? BOOK_CYCLE
                    : (local->handoff == NEXT_CHAIN || peer->handoff == NEXT_CHAIN) ? BOOK_CHAIN
                    : (local->due || peer->due)        ? BOOK_UNCREDITED
                    : result_disputed(local, peer)     ? BOOK_UNPROVEN
                    : (here && there && here != there) ? BOOK_BRANCH
                    : (here && there)                  ? BOOK_AGREE
                                                       : BOOK_NONE;
    if (outcome->last != code) {
        if (outcome->last || code)
            trace(campaign, "story.verdict", r->id, code, here * 10 + there);
        outcome->when = 0;
        outcome->last = code;
        outcome->warned = false;
    }
    if (code < BOOK_PENDING || code == BOOK_BRANCH)
        return;
    if (!outcome->when)
        outcome->when = campaign->now;
    if (recent(campaign->now, outcome->when, code == BOOK_PENDING ? 12000 : 6000))
        return;
    /* Recompute on every sample, not just the first log record. A
       covered view can be shown later; a resolved mismatch must vanish.
       The UI, not this state machine, chooses the words and controls. */
    switch (code) {
        case BOOK_SPLIT:
            story.issue = ISSUE_RECORDS;
            break;
        case BOOK_AVAILABLE:
            story.issue = ISSUE_UNLOCKS;
            break;
        case BOOK_CYCLE:
            story.issue = ISSUE_CYCLE;
            break;
        case BOOK_CHAIN:
            story.issue = ISSUE_CONTINUATION;
            break;
        case BOOK_PENDING:
            story.issue = ISSUE_UNREADABLE;
            break;
        default:
            story.issue = ISSUE_UNCREDITED;
            break;
    }
    if (!outcome->warned) {
        trace(campaign, "story.unsettled", r->id, code, r->edges);
        outcome->warned = true;
    }
}
#endif
