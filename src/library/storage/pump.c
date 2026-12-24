/* Service the catalog independently of snapshots. Only new return evidence
   can start a capture. Repeated statements carry facts, never instructions. */
#include "library/storage/pump.h"
#include "library/storage/storage.h"

static void put(uint8_t *p, uint64_t n, unsigned bytes) {
    for (unsigned i = 0; i < bytes; i++) {
        p[i] = (uint8_t)n;
        n >>= 8;
    }
}

static uint64_t take(const uint8_t *p, unsigned bytes) {
    uint64_t v = 0;
    while (bytes)
        v = (v << 8) | p[--bytes];
    return v;
}

static bool meaningful(const TsProof *v) {
    const TsReceipt *k = &v->key;
    return v->phase >= TPOINT_STORED && v->phase <= TPOINT_JOINT && !point_empty(k->campaign)
           && !point_empty(k->receipt) && !point_equal(k->previous, k->receipt)
           && !point_equal(k->campaign, k->receipt) && ts_book(k->book)
           && !ts_zero(k->content.gameplay) && !ts_zero(k->content.registry)
           && (!k->mission || (k->mission <= UINT16_MAX && td_progress_bit(k->mission)));
}

bool ts_notice_encode(const TsProof *proof, TsNotice *out) {
    if (!out)
        return false;
    *out = (TsNotice){0};
    if (!proof || !meaningful(proof))
        return false;
    uint8_t *p = out->bytes;
    const TsReceipt *k = &proof->key;
    memcpy(p, "TSP1", 4);
    memcpy(p + 4, k->campaign.b, 16);
    memcpy(p + 20, k->receipt.b, 16);
    memcpy(p + 36, k->previous.b, 16);
    memcpy(p + 52, k->content.gameplay, 32);
    memcpy(p + 84, k->content.registry, 32);
    put(p + 116, k->book.cleared, 8);
    put(p + 124, k->book.locked, 8);
    put(p + 132, k->book.available, 8);
    put(p + 140, k->book.chapter, 4);
    put(p + 144, k->book.cycle, 4);
    put(p + 148, k->mission, 4);
    put(p + 152, proof->phase, 4);
    return true;
}

bool ts_notice_decode(const void *src, size_t bytes, TsProof *out) {
    if (!out)
        return false;
    *out = (TsProof){0};
    if (!src || bytes != TS_NOTICE_SIZE || memcmp(src, "TSP1", 4))
        return false;
    const uint8_t *p = src;
    uint64_t state = take(p + 152, 4);
    if (state < TPOINT_STORED || state > TPOINT_JOINT)
        return false;
    TsProof proof = {.phase = (TsPhase)state};
    TsReceipt *k = &proof.key;
    memcpy(k->campaign.b, p + 4, 16);
    memcpy(k->receipt.b, p + 20, 16);
    memcpy(k->previous.b, p + 36, 16);
    memcpy(k->content.gameplay, p + 52, 32);
    memcpy(k->content.registry, p + 84, 32);
    k->book = (PointBook){take(p + 116, 8), take(p + 124, 8), take(p + 132, 8),
                          (uint32_t)take(p + 140, 4), (uint32_t)take(p + 144, 4)};
    k->mission = (uint32_t)take(p + 148, 4);
    if (!meaningful(&proof))
        return false;
    *out = proof;
    return true;
}

static bool consistent(const TsPump *p) {
    const TsAccount *account = &p->store->pilot;
    return p->store->db && point_equal(p->port->session, account->session)
           && !memcmp(account->owner, p->port->member, 32)
           && !memcmp(account->local, p->port->local, 32)
           && !memcmp(&account->content, &p->port->trusted, sizeof account->content);
}

bool ts_pump_open(TsPump *p, TsShelf *shelf, TlPort *port, const TsImages *fs, TsClock clock,
                  void *ctx) {
    if (!shelf || !p || !port || !fs || !clock)
        return false;
    TsPump next = {.store = shelf, .port = port, .local = fs, .clock = clock, .time_context = ctx};
    if (!consistent(&next))
        return false;
    *p = next;
    return true;
}

static bool resume(TsPump *p) {
    TsShelf *shelf = p->store;
    TsRound r = {.campaign = shelf->current};
    TlCard card;
    if (!ts_shelf_read(shelf, shelf->current, &card, NULL)
        || (card.flags & (TL_FOREIGN | TL_MISSING | TL_EMPTY)) || !(card.flags & TL_STARTED))
        return false;
    memcpy(r.mate, card.mate, 32);
    sqlite3_stmt *statement = NULL;
    bool ok = sqlite3_prepare_v2(shelf->db, "SELECT 1 FROM copies WHERE run=? LIMIT 1", -1,
                                 &statement, NULL)
                  == SQLITE_OK
              && ts_id(statement, 1, shelf->current);
    int result = ok ? sqlite3_step(statement) : SQLITE_ERROR;
    if (sqlite3_finalize(statement) != SQLITE_OK || (result != SQLITE_ROW && result != SQLITE_DONE))
        return false;
    if (result == SQLITE_ROW && !ts_proof(shelf, (PointID){0}, &r.latest))
        return false;
    p->round = r;
    return true;
}

static bool incoming(const TsPump *p, const uint8_t *peer, const void *src, size_t size,
                     TsProof *v) {
    return peer && !memcmp(peer, p->round.mate, 32) && ts_notice_decode(src, size, v)
           && point_equal(p->round.campaign, v->key.campaign)
           && !memcmp(&v->key.content, &p->store->pilot.content, sizeof v->key.content);
}

static void retry(TsRound *r, uint64_t now) {
    /* Only throttle repeated failed reads of the very same open window.
       No waiting and no impact on accepting title or campaign requests. */
    uint64_t delay = 150u << (r->failures < 4 ? r->failures : 4);
    if (r->failures < 4)
        r->failures++;
    r->retry = now > UINT64_MAX - delay ? UINT64_MAX : now + delay;
}

static TsWork capture(TsPump *p, const TsProof *other) {
    TsRound *r = &p->round;
    TlReturn event;
    uint64_t now = p->clock(p->time_context);
    if (!tl_read_return(p->port, now, &event) || event.since == r->completed)
        return TS_WORK_IDLE;
    if (event.since != r->window) {
        r->window = event.since;
        r->failures = 0;
        r->retry = 0;
    }
    if (now < r->retry)
        return TS_WORK_RETRY;
    TsPlan plan;
    TsDecision step = ts_plan_capture(p->store, p->port, now, &plan);
    if (step == TS_WAIT)
        return TS_WORK_IDLE;
    if (step == TS_ALREADY) {
        if (!r->latest.phase)
            return TS_WORK_DAMAGED;
        r->completed = event.since;
        return TS_WORK_IDLE;
    }
    if (step == TS_DEFER)
        return TS_WORK_RECONCILE;
    bool stranded = step == TS_NEED_PEER_COPY;
    if (stranded
        && (!other || other->phase != TPOINT_STORED || !ts_same_key(&plan.key, &other->key)))
        return TS_WORK_RECONCILE;
    if (!ts_images_capture(p->local, p->store, p->port, &plan, p->clock, p->time_context,
                           stranded ? r->mate : NULL, stranded ? other : NULL)) {
        retry(r, now);
        return TS_WORK_RETRY;
    }
    TsProof stored;
    if (!ts_proof(p->store, plan.key.receipt, &stored) || stored.phase != TPOINT_STORED
        || !ts_same_key(&plan.key, &stored.key))
        return TS_WORK_DAMAGED;
    if (r->latest.phase == TPOINT_JOINT)
        r->preceding = r->latest;
    r->latest = stored;
    r->created = stored.key.receipt;
    r->completed = event.since;
    return TS_WORK_IDLE;
}

bool ts_pump(TsPump *p, const uint8_t member[32], const void *statement, size_t length,
             TsOutput *out) {
    if (!out)
        return false;
    *out = (TsOutput){0};
    if (!p || !p->store || !p->port || !consistent(p))
        return false;
    TsShelf *shelf = p->store;
    out->service = ts_shelf_service(shelf, p->port);
    if (!shelf->entered || !shelf->bound || point_empty(shelf->current)) {
        p->round = (TsRound){0};
        return true;
    }
    TsRound *r = &p->round;
    if (!point_equal(shelf->current, r->campaign)) {
        if (!resume(p))
            *r = (TsRound){.campaign = shelf->current, .damaged = true};
    }
    /* Surface damage, but do not repeatedly hash the same damaged file
       or stall the title worker. A new scope or explicit reopen retries. */
    if (r->damaged) {
        out->result = TS_WORK_DAMAGED;
        return true;
    }
    if (!member || memcmp(member, r->mate, 32))
        return true;
    TsProof other;
    bool received = incoming(p, member, statement, length, &other);
    if ((statement || length) && !received)
        return false;
    out->result = capture(p, received ? &other : NULL);
    if (out->result == TS_WORK_DAMAGED) {
        r->damaged = true;
        return true;
    }
    TsProof *local = &r->latest;
    if (!local->phase
        || memcmp(&local->key.content, &shelf->pilot.content, sizeof local->key.content))
        return true;
    if (received && point_equal(other.key.receipt, local->key.receipt)) {
        if (!ts_same_key(&other.key, &local->key))
            return false;
        bool change = local->phase == TPOINT_STORED
                      || (local->phase == TPOINT_WITNESSED && other.phase >= TPOINT_WITNESSED);
        if (change) {
            if (!ts_witness(shelf, member, &other) || !ts_proof(shelf, other.key.receipt, local)) {
                r->damaged = true;
                out->result = TS_WORK_DAMAGED;
                return true;
            }
        }
        /* Never announce a historical point merely because the app reopened.
           Recheck the local image before the first shared success message. */
        if (local->phase == TPOINT_JOINT && other.phase == TPOINT_JOINT
            && point_equal(local->key.receipt, r->created)
            && !point_equal(r->created, r->announced)) {
            TsProof verified;
            if (!ts_proof(shelf, r->created, &verified) || verified.phase != TPOINT_JOINT
                || !ts_same_key(&verified.key, &local->key)) {
                r->damaged = true;
                out->result = TS_WORK_DAMAGED;
                return true;
            }
            TlCard card;
            PointBook book;
            if (!ts_shelf_read(shelf, shelf->current, &card, &book)
                || (card.flags & (TL_FOREIGN | TL_MISSING | TL_EMPTY))) {
                out->result = TS_WORK_DAMAGED;
                r->damaged = true;
                return true;
            }
            r->announced = r->created;
            if (out->result == TS_WORK_IDLE && card.mission == verified.key.mission
                && !memcmp(&book, &verified.key.book, sizeof book))
                out->result = TS_WORK_CONFIRMED;
        }
    } else if (received && other.phase < TPOINT_JOINT
               && point_equal(other.key.receipt, local->key.previous)) {
        /* Peer may be one acknowledgement behind while we already have a
           newer pending point. Answer this older request, without advancing. */
        if (!point_equal(r->preceding.key.receipt, other.key.receipt)
            && !ts_proof(shelf, other.key.receipt, &r->preceding)) {
            /* A stale predecessor cannot substantiate the peer's late
               claim. It cannot invalidate our verified current head. */
            out->result = TS_WORK_RECONCILE;
            return true;
        }
        if (r->preceding.phase != TPOINT_JOINT || !ts_same_key(&other.key, &r->preceding.key))
            return false;
        local = &r->preceding;
    }
    out->available = ts_notice_encode(local, &out->notice);
    return out->available;
}
