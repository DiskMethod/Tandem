/* Actual title flight and network model. Inert AC6 / Steam doubles, account-
   local databases. No game, launcher, network or user save involved. */
#include "tests/library/library_pair.inc"
#include "library/storage/shelf.h"
#include "content/load_evidence.h"

typedef struct {
    sqlite3 *db;
    TsShelf shelf;
    TsAccount pilot;
    TlPort port;
    TsSlot slots[32];
    unsigned hits[TL_DELETE + 1];
} Stand;

static Stand local[2];

static bool digest(const void *p, size_t n, uint8_t out[32]) {
    return n <= UINT32_MAX && point_hash(p, (unsigned)n, out);
}

static TsSlot inspect_slot(void *p, uint32_t slot) {
    Stand *side = p;
    return slot < 32 ? side->slots[slot] : TSLOT_UNKNOWN;
}

static void attach_storage(unsigned which, TlLibrary *v) {
    Stand *p = local + which;
    TDContentStamp trusted = td_content_stamp();
    TDRules rules = {.content = trusted};
    TDRelease release = {.engine = {1}, .native = {2}, .rules = &rules, .count = 1};
    TDView selected = {.complete = true,
                       .offline = true,
                       .foyer = true,
                       .first = 2,
                       .last = 2,
                       .engine = {1},
                       .native = {2}};
    TDView observed = {.complete = true,
                       .offline = true,
                       .foyer = true,
                       .first = 7,
                       .last = 7,
                       .engine = {1},
                       .native = {2}};
    p->pilot = (TsAccount){.session = {{88, which}},
                           .local = {98, which},
                           .slot = inspect_slot,
                           .context = p,
                           .hash = digest,
                           .content = trusted};
    OK(member_key(ident(which), p->pilot.owner));
    OK(ts_shelf_open(&p->shelf, p->db, &p->pilot));
    OK(!ts_shelf_connect(&p->shelf, &(TDSelection){0}, &p->port));
    v->selection = tdv_reconcile(&release, &selected, NULL);
    OK(!ts_shelf_connect(&p->shelf, &v->selection, &p->port));
    v->selection = tdv_reconcile(&release, &selected, &observed);
    OK(ts_shelf_connect(&p->shelf, &v->selection, &p->port));
    v->port = &p->port;
}

static void pump_storage(unsigned which, TlLibrary *v) {
    Stand *side = local + which;
    if (atomic_load(&v->port->phase) != TL_PORT_WAITING)
        return;
    const TlRequest *request = &v->port->request;
    const TlResponse *reply = &v->port->response;
    ++side->hits[request->op];
    if (request->op == TL_BOUND && !request->page) {
        unsigned slot = pilot[owner].library.flight.card.slot;
        OK(slot > 0 && slot < 32 && side->slots[slot] == TSLOT_UNUSED);
        side->slots[slot] = TSLOT_VALID; /* only the simulated AC creates a file */
    }
    bool ok = ts_shelf_service(&side->shelf, v->port);
    if (!ok || reply->code)
        fprintf(stderr, "Request failed: side=%u op=%u serial=%llu code=%u db=%s\n", owner,
                request->op, (unsigned long long)request->serial, reply->code,
                sqlite3_errmsg(side->db));
    OK(ok);
    TlResponse duplicate;
    OK(ts_shelf_request(&side->shelf, request, &duplicate)
       && !memcmp(reply, &duplicate, sizeof duplicate));
    /* The live launcher can additionally attest the prior destination. */
    if (request->op == TL_SELECT && garage_confirmed[which])
        v->port->response.selected.flags |= TL_GARAGE_READY;
}

static void interrupted_title(void) {
    Steam saved_api = api;
    PointFiles saved_files = library_files;
    api.self = ident(0);
    WingLink link = {.online = true, .now = 5000, .library = {.enabled = true}};
    /* A stopped worker can leave its session marker and its last answer.
       Even a structurally correct first-page reply predates our first request. */
    library_files = (PointFiles){.response = {.magic = TL_MAGIC, .serial = 1, .session = {{88}}}};
    OK(tl_catalog(&library_files.response));
    wing_library(&link, true);
    OK(!link.library.loaded && !link.library.io.op && !library_files.ready);
    OK(link.library.error == TL_UNAVAILABLE && !link.library.flight.job.ticket);

    /* A response left by another run is normal. The current worker will
       answer with the fresh session, not the previous run's listing. */
    library_files.response.session.b[0] = 17;
    link.now += 2000;
    wing_library(&link, true);
    OK(library_files.ready && !link.library.loaded && link.library.io.op == TL_LIST);
    OK(!point_equal(library_files.response.session, link.library.io.session));
    library_files = saved_files;
    api = saved_api;
}

int main(int argc, char **argv) {
    OK(argc == 3);
    interrupted_title();
    for (unsigned side = 0; side < 2; side++) {
        Stand *v = local + side;
        OK(sqlite3_open(argv[side + 1], &v->db) == SQLITE_OK);
        for (unsigned j = 1; j < 32; j++)
            v->slots[j] = (j <= side ? TSLOT_INVALID : TSLOT_UNUSED);
    }
    OK(!shelf_flow());
    for (unsigned side = 0; side < 2; side++) {
        Stand *v = local + side;
        OK(v->hits[TL_CREATE] == 3 && v->hits[TL_SELECT] >= 3 && v->hits[TL_ENTERED] >= 3);
        OK(sqlite3_close(v->db) == SQLITE_OK);
        OK(sqlite3_open(argv[side + 1], &v->db) == SQLITE_OK);
        v->pilot.session.b[1]++;
        TsShelf resumed;
        OK(ts_shelf_open(&resumed, v->db, &v->pilot));
        TlRequest q = {.magic = TL_MAGIC, .op = TL_LIST, .session = v->pilot.session, .serial = 1};
        memcpy(q.owner, v->pilot.local, 32);
        TlResponse r;
        OK(ts_shelf_request(&resumed, &q, &r) && !r.code && tl_catalog(&r));
        OK(r.total == 3 && r.count == 3 && !point_empty(r.last)
           && point_equal(r.last, pilot[side].library.shelf.last));
        for (unsigned j = 0; j < 3; j++) {
            OK((r.cards[j].flags & (TL_REPEATED | TL_STARTED)) == (TL_REPEATED | TL_STARTED));
        }
        TsAccount foreign = v->pilot;
        foreign.content.gameplay[5] ^= 1;
        TsShelf changed;
        OK(ts_shelf_open(&changed, v->db, &foreign));
        OK(ts_shelf_request(&changed, &q, &r) && !r.code && tl_catalog(&r));
        OK(r.total == 3 && point_empty(r.last));
        for (unsigned j = 0; j < 3; j++)
            OK(r.cards[j].flags & TL_FOREIGN);
        q.op = TL_SELECT;
        q.id = r.cards[0].id;
        q.serial++;
        OK(ts_shelf_request(&changed, &q, &r) && r.code == TL_DIFFERENT
           && point_empty(changed.current));
        foreign.owner[1] ^= 1;
        OK(!ts_shelf_open(&changed, v->db, &foreign));
        OK(sqlite3_close(v->db) == SQLITE_OK);
    }
    puts("Two reopened local catalogs; foreign profiles visible but not playable. No old-Duo "
         "import.");
    return 0;
}
