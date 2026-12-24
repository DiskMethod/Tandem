/* Run only with the disposable fixture directories provided by the storage test driver.
   Exercise the production opaque-file adapter with synthetic data. */
#include "tests/library/restore_fixture.h"
#include "library/storage/images.h"
#include "library/storage/pump.h"
#include <stdint.h>
#include <string.h>

typedef struct {
    Host p;
    TsImages *fs;
    const char *path;
    unsigned signals, damage;
    uint64_t now;
    TlPort port;
    TsPump worker;
} Pilot;

enum { FULL_IMAGE = 30819552 };

static void name(char out[4096], const Pilot *p, unsigned index, bool spare) {
    int size = snprintf(out, 4096, "%s/AC60000.tc%04u%s", p->path, index, spare ? ".bak" : "");
    assert(index && index <= 9999 && size > 0 && size < 4096);
}

static FILE *open_test(Pilot *p, unsigned index, bool spare, const char *mode) {
    char label[4096];
    name(label, p, index, spare);
    FILE *f = fopen(label, mode);
    assert(f);
    return f;
}

static void generated(Pilot *p, unsigned index, bool spare, unsigned n) {
    FILE *f = open_test(p, index, spare, "wbx");
    for (unsigned j = 0; j < (spare ? 12 : 24); j++)
        assert(fputc(n + 10 * p->p.side + 50 * spare, f) != EOF);
    assert(!fclose(f));
}

static void synthetic_update(Pilot *p, unsigned index, bool spare, unsigned n) {
    FILE *f = open_test(p, index, spare, "r+b");
    assert(fputc(n + 10 * p->p.side + 50 * spare, f) != EOF);
    assert(!fclose(f));
}

static void unchanged(Pilot *p, unsigned index, bool spare, unsigned n) {
    FILE *f = open_test(p, index, spare, "rb");
    for (unsigned j = 0; j < (spare ? 12 : 24); j++)
        assert(fgetc(f) == (int)(n + 10 * p->p.side + 50 * spare));
    assert(fgetc(f) == EOF && !fclose(f));
}

static bool observe_copy(void *ctx, uint32_t slot_id, TsSample *out) {
    Pilot *p = ctx;
    *out = p->p.sample;
    if (slot_id != out->slot)
        return false;
    p->signals++;
    if (p->damage == 1 && p->signals == 2)
        synthetic_update(p, slot_id, true, 6);
    if (p->damage == 2 && p->signals == 3)
        out->generation++;
    if (p->damage == 3)
        out->idle = false;
    if (p->damage == 4)
        out->owner[0]++;
    if (p->damage == 5 && p->signals == 2) {
        FILE *f = open_test(p, slot_id, true, "r+b");
        assert(!fseek(f, FULL_IMAGE - 1, SEEK_SET) && fputc(82, f) != EOF && !fclose(f));
    }
    return true;
}

static void init(Pilot *p, const char *db, const char *folder, unsigned side) {
    assert(strstr(folder, "Tandem fixture "));
    *p = (Pilot){.path = folder, .now = 900};
    prepare(&p->p, db, side);
    TsLocation where = {
        .primary_bytes = 24, .backup_bytes = 12, .sample = observe_copy, .context = p};
    memcpy(where.owner, p->p.pilot.owner, 32);
    assert(!ts_images_open(".", &where));
    p->fs = ts_images_open(folder, &where);
    assert(p->fs && ts_images_state(p->fs, 0) == TSI_UNKNOWN);
    unsigned home = p->p.original;
    assert(ts_images_state(p->fs, home) == TSI_UNUSED);
    generated(p, home, false, 5);
    assert(ts_images_state(p->fs, home) == TSI_PRIMARY_ONLY);
    generated(p, home, true, 5);
    assert(ts_images_state(p->fs, home) == TSI_BOTH);
    /* The runner supplies a symlink and a hardlink, neither is an image. */
    for (unsigned i = 35; i <= 36; i++) {
        TsImageState shape = ts_images_state(p->fs, i);
        assert(shape == TSI_UNKNOWN || shape == TSI_INCOMPLETE);
    }
}

static void copy_shadow(Pilot *p) {
    Host *q = &p->p;
    assert(ts_images_prepare(p->fs, &q->reader, point(9)));
    assert(!ts_images_prepare(p->fs, &q->reader, point(9)));
    assert(ts_images_state(p->fs, q->slot) == TSI_BOTH);
    unchanged(p, q->slot, false, 1);
    unchanged(p, q->slot, true, 1);
    q->slots[q->slot].state = TSLOT_VALID;
    bytes(q, q->slot, 1);
    for (p->damage = 1; p->damage <= 4; p->damage++) {
        p->signals = 0;
        assert(!ts_images_verify(p->fs, &q->reader, point(9), NULL));
        status(q, 9, TSM_RESERVED);
        if (p->damage == 1)
            synthetic_update(p, q->slot, true, 1);
    }
    p->damage = 0;
    assert(ts_images_verify(p->fs, &q->reader, point(9), NULL));
}

static uint64_t sample_clock(void *ctx) {
    return ((Pilot *)ctx)->now;
}

static TsProof capture(Pilot *p) {
    Host *q = &p->p;
    reopen(q);
    TDSelection sel = {TDP_MATCH, q->pilot.content};
    assert(ts_shelf_connect(&q->shelf, &sel, &p->port));
    expect(q, TL_SELECT, 0, 0);
    expect(q, TL_BOUND, 0, 0);
    expect(q, TL_ENTERED, 0, 0);
    synthetic_update(p, q->slot, false, 2);
    synthetic_update(p, q->slot, true, 2);
    bytes(q, q->slot, 2);
    expect(q, TL_ADVANCE, 2, 0);
    StoryCapture event = {.book = journal(2),
                          .room = 19,
                          .host_epoch = 3,
                          .wing_epoch = 5,
                          .receipt = 687,
                          .mission = td_mission_at(1),
                          .from_cycle = 1};
    tl_observe_return(&p->port, run, q->slot, &event, p->now);
    TsPlan plan;
    assert(ts_plan_capture(&q->shelf, &p->port, p->now, &plan) == TS_PLANNED);
    assert(point_equal(plan.key.previous, point(9)));
    p->signals = 0;
    p->damage = 1;
    assert(!ts_images_capture(p->fs, &q->shelf, &p->port, &plan, sample_clock, p, NULL, NULL));
    TsProof proof;
    assert(!ts_proof(&q->shelf, plan.key.receipt, &proof));
    synthetic_update(p, q->slot, true, 2);
    p->damage = 0;
    assert(ts_images_capture(p->fs, &q->shelf, &p->port, &plan, sample_clock, p, NULL, NULL));
    assert(ts_proof(&q->shelf, plan.key.receipt, &proof) && proof.phase == TPOINT_STORED);
    return proof;
}

static void start_pump(Pilot *p) {
    Host *q = &p->p;
    ts_images_close(p->fs);
    TsLocation where = {.primary_bytes = FULL_IMAGE,
                        .backup_bytes = FULL_IMAGE,
                        .sample = observe_copy,
                        .context = p};
    memcpy(where.owner, q->pilot.owner, 32);
    p->fs = ts_images_open(p->path, &where);
    assert(p->fs);
    assert(ts_images_state(p->fs, q->slot) == TSI_INCOMPLETE);
    for (unsigned i = 0; i < 2; i++) {
        FILE *f = open_test(p, q->slot, i != 0, "r+b");
        assert(!fseek(f, FULL_IMAGE - 1, SEEK_SET) && fputc(35 + q->side * 2 + i, f) != EOF
               && !fclose(f));
    }
    assert(ts_images_state(p->fs, q->slot) == TSI_BOTH);
    assert(ts_pump_open(&p->worker, &q->shelf, &p->port, p->fs, sample_clock, p));
    TsOutput out;
    assert(ts_pump(&p->worker, q->reader.peer, NULL, 0, &out));
    assert(out.available && out.result != TS_WORK_CONFIRMED);
    TlRequest advance = {.magic = TL_MAGIC,
                         .op = TL_ADVANCE,
                         .session = q->pilot.session,
                         .id = run,
                         .serial = q->shelf.serial + 1,
                         .book = journal(3),
                         .mission = td_mission_at(2)};
    memcpy(advance.owner, q->pilot.local, 32);
    assert(tl_submit(&p->port, &advance));
    assert(ts_pump(&p->worker, NULL, NULL, 0, &out) && out.service && !out.available);
    TlResponse response;
    assert(tl_collect(&p->port, &response) && !response.code);
    StoryCapture e = {.book = journal(3),
                      .room = 19,
                      .host_epoch = 7,
                      .wing_epoch = 9,
                      .receipt = 699,
                      .mission = td_mission_at(2),
                      .from_cycle = 1};
    p->signals = p->damage = 0;
    bytes(q, q->slot, 3);
    tl_observe_return(&p->port, run, q->slot, &e, p->now);
    assert(ts_pump(&p->worker, q->pilot.owner, NULL, 0, &out) && !out.available && !p->signals);
}

static TsOutput transmit(Pilot *p, const TsNotice *other, TsWork goal, TsPhase phase) {
    TsOutput out;
    assert(ts_pump(&p->worker, p->p.reader.peer, other, other ? sizeof *other : 0, &out));
    assert(out.result == goal && out.available);
    TsProof proof;
    assert(ts_notice_decode(out.notice.bytes, TS_NOTICE_SIZE, &proof) && proof.phase == phase);
    return out;
}

static PointID exercise_pump(Pilot *a, Pilot *b) {
    start_pump(a);
    start_pump(b);
    a->damage = 5;
    TsOutput previous = transmit(a, NULL, TS_WORK_RETRY, TPOINT_JOINT);
    unsigned reads = a->signals;
    assert(reads == 2); /* the last byte changed under the reader */
    TsOutput bx = transmit(b, NULL, TS_WORK_IDLE, TPOINT_STORED);
    TsOutput out;
    for (unsigned n = 0; n < TS_NOTICE_SIZE; n++) {
        TsProof wrong;
        assert(!ts_notice_decode(&bx.notice, n, &wrong));
    }
    TsNotice stale = bx.notice;
    stale.bytes[4] ^= 1;
    assert(!ts_pump(&a->worker, a->p.reader.peer, &stale, sizeof stale, &out) && !out.available);
    stale = bx.notice;
    stale.bytes[52] ^= 1;
    assert(!ts_pump(&a->worker, a->p.reader.peer, &stale, sizeof stale, &out) && !out.available);
    transmit(a, &bx.notice, TS_WORK_RETRY, TPOINT_JOINT);
    assert(a->signals == reads);
    /* The synthetic writer completes a *known good* backup generation.
       Stable bytes alone are not a format/owner validation signal. */
    FILE *settled = open_test(a, a->p.slot, true, "r+b");
    assert(!fseek(settled, FULL_IMAGE - 1, SEEK_SET) && fputc(36, settled) != EOF
           && !fclose(settled));
    a->p.sample.generation++;
    a->damage = 0;
    a->now += 180;
    TsOutput ax = transmit(a, &bx.notice, TS_WORK_IDLE, TPOINT_WITNESSED);
    transmit(b, &ax.notice, TS_WORK_IDLE, TPOINT_WITNESSED); /* the first response is dropped */
    bx = transmit(b, &ax.notice, TS_WORK_IDLE, TPOINT_JOINT);
    ax = transmit(a, &bx.notice, TS_WORK_CONFIRMED, TPOINT_JOINT);
    bx = transmit(b, &ax.notice, TS_WORK_CONFIRMED, TPOINT_JOINT);
    assert(!memcmp(&ax.notice, &bx.notice, sizeof ax.notice));
    reads = a->signals;
    for (unsigned i = 0; i < 150; i++)
        transmit(a, &bx.notice, TS_WORK_IDLE, TPOINT_JOINT);
    assert(a->signals == reads); /* repeated statements cannot trigger file captures */
    TsProof earlier, head;
    assert(ts_notice_decode(&previous.notice, sizeof previous.notice, &earlier));
    earlier.phase = TPOINT_WITNESSED;
    assert(ts_notice_encode(&earlier, &stale));
    TsOutput answer = transmit(a, &stale, TS_WORK_IDLE, TPOINT_JOINT);
    assert(!memcmp(&previous.notice, &answer.notice, sizeof answer.notice));
    assert(ts_notice_decode(&ax.notice, sizeof ax.notice, &head));
    assert(point_equal(head.key.previous, earlier.key.receipt));
    assert(ts_pump_open(&a->worker, &a->p.shelf, &a->port, a->fs, sample_clock, a));
    transmit(a, &bx.notice, TS_WORK_IDLE, TPOINT_JOINT);
    assert(a->signals == reads);
    return head.key.receipt;
}

static void finish(Pilot *p, PointID id) {
    Host *q = &p->p;
    TsProof proof;
    assert(ts_proof(&q->shelf, id, &proof) && proof.phase == TPOINT_JOINT);
    assert(sqlite3_exec(q->db,
                        "BEGIN; UPDATE copies SET mission=0 WHERE n=(SELECT max(n) FROM copies)",
                        NULL, NULL, NULL)
           == SQLITE_OK);
    assert(ts_pump_open(&p->worker, &q->shelf, &p->port, p->fs, sample_clock, p));
    TsOutput bad;
    assert(ts_pump(&p->worker, q->reader.peer, NULL, 0, &bad) && !bad.available
           && bad.result == TS_WORK_DAMAGED);
    assert(sqlite3_exec(q->db, "ROLLBACK", NULL, NULL, NULL) == SQLITE_OK);
    assert(ts_pump(&p->worker, q->reader.peer, NULL, 0, &bad) && !bad.available
           && bad.result == TS_WORK_DAMAGED);
    assert(ts_pump_open(&p->worker, &q->shelf, &p->port, p->fs, sample_clock, p));
    assert(ts_pump(&p->worker, q->reader.peer, NULL, 0, &bad) && bad.available
           && bad.result == TS_WORK_IDLE);
    unchanged(p, q->original, false, 5);
    unchanged(p, q->original, true, 5);
    ts_images_close(p->fs);
    assert(sqlite3_close(q->db) == SQLITE_OK);
}

int main(int argc, char **argv) {
    assert(argc == 5);
    Pilot a, b;
    init(&a, argv[1], argv[3], 0);
    init(&b, argv[2], argv[4], 1);
    seed(&a.p, &b.p);
    vote(&a.p, &b.p, 8);
    /* A foreign file appeared in the destination after reservation. */
    generated(&a, a.p.slot, false, 7);
    unsigned collision = a.p.slot;
    assert(!ts_images_prepare(a.fs, &a.p.reader, point(8)));
    unchanged(&a, collision, false, 7);
    assert(ts_cold_withdraw(&a.p.reader, point(8), NULL));
    assert(ts_cold_withdraw(&b.p.reader, point(8), NULL));
    vote(&a.p, &b.p, 9);
    assert(a.p.slot != collision && !ts_images_prepare(b.fs, &a.p.reader, point(9)));
    copy_shadow(&a);
    copy_shadow(&b);
    TsVote y = status(&b.p, 9, TSM_VERIFIED);
    assert(ts_images_verify(a.fs, &a.p.reader, point(9), &y));
    reopen(&a.p);
    reopen(&b.p);
    TsVote x = status(&a.p, 0, TSM_APPLIED);
    assert(ts_images_verify(b.fs, &b.p.reader, point(9), &x));
    assert(ts_images_verify(b.fs, &b.p.reader, point(9), &x));
    y = status(&b.p, 0, TSM_FINISHED);
    assert(ts_images_verify(a.fs, &a.p.reader, point(9), &y));
    unchanged(&a, collision, false, 7);
    TsProof first = capture(&a), second = capture(&b);
    for (unsigned j = 0; j < 2; j++) {
        assert(ts_witness(&a.p.shelf, b.p.pilot.owner, &second));
        assert(ts_witness(&b.p.shelf, a.p.pilot.owner, &first));
        assert(ts_proof(&a.p.shelf, first.key.receipt, &first));
        assert(ts_proof(&b.p.shelf, second.key.receipt, &second));
    }
    PointID newest = exercise_pump(&a, &b);
    finish(&a, newest);
    finish(&b, newest);
    puts("Worker: full-size paired files, late byte change, lost confirmation, stale receipt, "
         "reopen, one success each.");
    puts("Local files: exclusive slots, independent readback, changed bytes and owner refused, "
         "next shared clear.");
    return 0;
}
