#include "pilot/movement/replica.h"

enum { PART = 0x47a00, OTHER_PART = 0x47b00, SEAT_GUEST = 0x47c00 };

static unsigned wrong_site, copy_writes;
static bool switchable;

static bool replica_fixture(uintptr_t p, void *out, size_t n) {
    for (unsigned i = 0; i < sizeof fall_sites / sizeof *fall_sites; i++)
        if (p == BASE + fall_sites[i].rva) {
            uint64_t word = fall_sites[i].value ^ (i == wrong_site);
            CHECK(n == 8);
            memcpy(out, &word, 8);
            return true;
        }
    return rd(p, out, n);
}

static bool change_copy(uintptr_t p, uint8_t before, uint8_t after) {
    CHECK(p == PART && before != after && after <= 1 && before <= 1);
    if (!switchable || mem[p + 0x16] != before)
        return false;
    mem[p + 0x16] = after;
    copy_writes++;
    return true;
}

static inline void copy_falls(void) {
    unsigned sites = sizeof fall_sites / sizeof *fall_sites, no = 0;
    for (unsigned role = 0; role < 2; role++)
        for (unsigned failure = 0; failure <= 31 + sites; failure++) {
            GuestSeat p = {.manager = CHARS,
                           .world = WORLD,
                           .actor = HOME,
                           .local_handle = 101,
                           .slot = SEAT_GUEST,
                           .roster = CHARS + 0x80,
                           .session = SESSION,
                           .primary = SEAT_GUEST + 100};
            CandidateIdentity g = {.actor = WING,
                                   .handle = 102,
                                   .data = SEAT_GUEST,
                                   .roster = p.roster,
                                   .data_id = 1,
                                   .binding = {.kind = BIND_NUMBERED},
                                   .controller = {.control = WING + CTRL,
                                                  .shape = CONTROL_NUMBERED,
                                                  .local_effective = HOME + CTRL}};
            TandemState field = {.gate = GATE_INACTIVE};
            Campaign test = {.image = BASE,
                             .read = replica_fixture,
                             .self = &me,
                             .guest = &g,
                             .pin = &p,
                             .state = &field,
                             .host = !!role,
                             .world = true,
                             .engine = true,
                             .linked = true,
                             .synced = true,
                             .mission = 7920,
                             .peer_mission = 7920,
                             .epoch = 8,
                             .peer_epoch = 9,
                             .room = 17};
            init(HOME, false);
            init(WING, true);
            put(CHARS + 0xa5a0, 8, HOME);
            put(SESSION + 8, 4, 0);
            put(SESSION + 16, 4, 0);
            put(WING + 0x90, 4, 1);
            put(WING + 0x366, 1, 0);
            put(HOME + MODULE + 0x70, 8, OTHER_PART);
            put(WING + MODULE + 0x70, 8, PART);
            put(WING + 0x4700, 8, SEAT_GUEST);
            put(PART, 8, BASE + 0x3817850);
            put(PART + 8, 8, WING);
            put(PART + 0x10, 8, 0);
            put(OTHER_PART + 0x16, 1, 0);
            copy_writes = 0;
            switchable = true;
            wrong_site = sites;
            ReplicaFall held = {0};
            switch (failure) {
                case 0:
                    break;
                case 1:
                    test.engine = false;
                    break;
                case 2:
                    test.synced = false;
                    break;
                case 3:
                    test.linked = false;
                    break;
                case 4:
                    test.peer_epoch = 0;
                    break;
                case 5:
                    test.mission = 9100;
                    test.peer_mission = 9100;
                    break;
                case 6:
                    test.duel = true;
                    break;
                case 7:
                    test.peer_mission++;
                    break;
                case 8:
                    field.gate = GATE_PENDING;
                    break;
                case 9:
                    g.actor = HOME;
                    break;
                case 10:
                    g.handle = 101;
                    break;
                case 11:
                    g.controller.control = HOME + CTRL;
                    break;
                case 12:
                    g.data_id = 0;
                    break;
                case 13:
                    g.data = p.primary;
                    break;
                case 14:
                    put(CHARS + 0xa5a0, 8, WING);
                    break;
                case 15:
                    put(SESSION + 8, 4, 1);
                    break;
                case 16:
                    put(SESSION + 16, 4, 1);
                    break;
                case 17:
                    put(WING + 8, 8, 103);
                    break;
                case 18:
                    put(WING + 0x90, 4, 0);
                    break;
                case 19:
                    put(WING + MODULE + 0x70, 8, OTHER_PART);
                    break;
                case 20:
                    put(PART + 8, 8, HOME);
                    break;
                case 21:
                    put(PART, 8, BASE);
                    break;
                case 22:
                    put(WING + DATA + 0x278, 4, 0);
                    break;
                case 23:
                    put(WING + 0x366, 1, 1);
                    break;
                case 24:
                case 25:
                case 26:
                case 27:
                    put(PART + 0x12 + failure - 24, 1, 1);
                    break;
                case 28:
                    put(PART + 0x16, 1, 1);
                    break;
                case 29:
                    put(PART + 0x16, 1, 2);
                    break;
                case 30:
                    switchable = false;
                    break;
                case 31:
                    put(WING + CTRL + 0x170, 8, HOME);
                    break;
                default:
                    wrong_site = failure - 32;
                    break;
            }
            int status = replica_fall(&test, &p, &g, &held, true, change_copy);
            CHECK(!mem[OTHER_PART + 0x16]);
            if (failure) {
                CHECK((failure == 28 ? status == 2 : status < 0) && !held.part && !copy_writes);
                CHECK(replica_fall(&test, &p, &g, &held, false, change_copy) < 0 && !copy_writes);
                no++;
            } else {
                CHECK(status == 1 && held.part == PART && copy_writes == 1
                      && mem[PART + 0x16] == 1);
                CHECK(replica_fall(&test, &p, &g, &held, true, change_copy) < 0);
                g.handle++;
                CHECK(replica_fall(&test, &p, &g, &held, false, change_copy) < 0);
                g.handle--;
                put(PART + 8, 8, HOME);
                CHECK(replica_fall(&test, &p, &g, &held, false, change_copy) < 0);
                put(PART + 8, 8, WING);
                CHECK(!replica_fall(&test, &p, &g, &held, false, change_copy));
                CHECK(!held.part && !mem[PART + 0x16] && copy_writes == 2
                      && !mem[OTHER_PART + 0x16]);
            }
        }
    printf("PASS numbered replica fall policy: two loans and returns, %u refusals, no primary "
           "writes\n",
           no);
}
