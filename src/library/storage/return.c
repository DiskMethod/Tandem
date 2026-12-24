/* Turn matching story outcomes into a local, read-only copy request. */
#include "library/storage/storage.h"

static void word(uint8_t **dst, uint64_t n) {
    for (unsigned i = 0; i < 8; i++) {
        *(*dst)++ = (uint8_t)n;
        n >>= 8;
    }
}

static bool outcome_key(const TsShelf *shelf, const StoryCapture *story, PointID *id) {
    if (!story->room || !story->host_epoch || !story->wing_epoch || !story->receipt
        || !story->from_cycle || story->from_cycle > 10000 || !ts_book(story->book)
        || story->mission > UINT16_MAX)
        return false;
    uint64_t bit = td_progress_bit((int32_t)story->mission);
    if (!bit)
        return false;
    if (story->rollover) {
        if (story->passage || story->book.cycle != story->from_cycle + (story->from_cycle < 10000))
            return false;
    } else if (story->book.cycle != story->from_cycle || !(bit & story->book.cleared)
               || (story->passage
                   && (!(bit & story->passage) || (story->passage & ~story->book.cleared))))
        return false;
    /* Both sides already validated these facts via story_read_capture.
       No private file hash, local clock, index or host account in the ID.
       Omit the local head so repeated garage samples cannot manufacture
       another point after the same one commits. The parent is checked
       separately when the peers compare their stored receipts. */
    uint8_t raw[16 + 16 + 64 + 8 * 13] = {"Tandem/return/1"}, hash[32], *p = raw + 16;
    memcpy(p, shelf->current.b, 16);
    p += 16;
    memcpy(p, shelf->pilot.content.gameplay, 32);
    p += 32;
    memcpy(p, shelf->pilot.content.registry, 32);
    p += 32;
    word(&p, story->room);
    word(&p, story->host_epoch);
    word(&p, story->wing_epoch);
    word(&p, story->passage);
    word(&p, story->receipt);
    word(&p, story->mission);
    word(&p, story->from_cycle);
    word(&p, story->rollover);
    word(&p, story->book.cleared);
    word(&p, story->book.locked);
    word(&p, story->book.available);
    word(&p, story->book.chapter);
    word(&p, story->book.cycle);
    if (p != raw + sizeof raw || !shelf->pilot.hash(raw, sizeof raw, hash))
        return false;
    memcpy(id->b, hash, 16);
    return !point_empty(*id);
}

static bool associated(TsShelf *shelf, TlPort *p) {
    return shelf && p && shelf->db && shelf->entered && shelf->bound && !point_empty(shelf->current)
           && point_equal(shelf->pilot.session, p->session)
           && !memcmp(shelf->pilot.local, p->local, 32)
           && !memcmp(shelf->pilot.owner, p->member, 32)
           && !memcmp(&shelf->pilot.content, &p->trusted, sizeof p->trusted);
}

TsDecision ts_plan_capture(TsShelf *shelf, TlPort *p, uint64_t now, TsPlan *out) {
    if (!out)
        return TS_WAIT;
    *out = (TsPlan){0};
    TlReturn r;
    if (!associated(shelf, p) || !tl_read_return(p, now, &r)
        || !point_equal(r.campaign, shelf->current))
        return TS_WAIT;
    PointID id = {0};
    if (!outcome_key(shelf, &r.story, &id))
        return TS_WAIT;
    PointBook book;
    TlCard card;
    if (!ts_shelf_read(shelf, shelf->current, &card, &book) || card.slot != r.slot
        || !(card.flags & TL_STARTED) || (card.flags & (TL_FOREIGN | TL_MISSING | TL_EMPTY))
        || card.mission != r.story.mission || memcmp(&book, &r.story.book, sizeof book))
        return TS_WAIT; /* TL_ADVANCE must land first. */
    sqlite3_stmt *statement = NULL;
    bool ok = sqlite3_prepare_v2(shelf->db,
                                 "SELECT receipt,phase,parent FROM copies WHERE run=? "
                                 "ORDER BY n DESC LIMIT 1",
                                 -1, &statement, NULL)
                  == SQLITE_OK
              && ts_id(statement, 1, shelf->current);
    int rc = ok ? sqlite3_step(statement) : SQLITE_ERROR;
    PointID prior = {0}, parent = {0};
    int phase = 0;
    if (rc == SQLITE_ROW) {
        ok = ts_bytes(statement, 0, prior.b, 16) && !point_empty(prior)
             && ts_bytes(statement, 2, parent.b, 16);
        phase = sqlite3_column_int(statement, 1);
    } else
        ok = rc == SQLITE_DONE;
    if (sqlite3_finalize(statement) != SQLITE_OK || !ok)
        return TS_DEFER;
    if (point_equal(prior, id))
        return TS_ALREADY; /* not a success notification */
    if (rc == SQLITE_ROW && phase == TPOINT_STORED) {
        /* A later earned clear may recover from one pilot having missed
           the previous capture. Never unilaterally discard even a staged
           copy. Any existing witnessed point must be reconciled first. */
        out->unresolved = prior;
        prior = parent;
    } else if (rc == SQLITE_ROW && phase != TPOINT_JOINT)
        return TS_DEFER;
    out->key = (TsReceipt){shelf->current, id, prior, shelf->pilot.content, book, card.mission};
    out->witness = r;
    return point_empty(out->unresolved) ? TS_PLANNED : TS_NEED_PEER_COPY;
}

typedef struct {
    const TsCapture *cap;
    TsShelf *shelf;
    TlPort *port;
    const TsPlan *plan;
    TsClock clock;
    void *time_context;
} Recheck;

static bool same_window(const Recheck *v) {
    const TlReturn *then = &v->plan->witness;
    TlReturn now;
    return associated(v->shelf, v->port) && point_equal(v->shelf->current, then->campaign)
           && tl_read_return(v->port, v->clock(v->time_context), &now) && now.since == then->since
           && now.generation >= then->generation && now.slot == then->slot
           && point_equal(now.campaign, then->campaign)
           && story_same_capture(&now.story, &then->story);
}

static bool final_sample(void *state, TsSample *out) {
    const Recheck *v = state;
    return v->cap->after(v->cap->context, out) && same_window(v);
}

static bool perform(TsShelf *shelf, TlPort *p, const TsPlan *plan, const TsCapture *cap,
                    TsClock clock, void *time_context, const uint8_t *peer, const TsProof *proof) {
    if (!plan || !cap || !cap->after || !clock)
        return false;
    Recheck v = {cap, shelf, p, plan, clock, time_context};
    PointID id = {0};
    if (!same_window(&v) || !outcome_key(shelf, &plan->witness.story, &id)
        || !point_equal(id, plan->key.receipt) || plan->key.mission != plan->witness.story.mission
        || memcmp(&plan->key.book, &plan->witness.story.book, sizeof plan->key.book))
        return false;
    TsCapture protected = *cap;
    protected.after = final_sample;
    protected.context = &v;
    return ts_stage_transaction(shelf, &plan->key, &protected, plan->unresolved, peer, proof);
}

bool ts_capture_return(TsShelf *shelf, TlPort *p, const TsPlan *plan, const TsCapture *cap,
                       TsClock clock, void *time_context) {
    return plan && point_empty(plan->unresolved)
           && perform(shelf, p, plan, cap, clock, time_context, NULL, NULL);
}

bool ts_join_capture(TsShelf *shelf, TlPort *p, const TsPlan *plan, const TsCapture *cap,
                     TsClock clock, void *time_context, const uint8_t peer[32],
                     const TsProof *proof) {
    return plan && !point_empty(plan->unresolved) && peer && proof
           && perform(shelf, p, plan, cap, clock, time_context, peer, proof);
}
