/* On two successive elevators, a single switch press waits for all living pilots. Cover either
 * pilot pressing first in both mission variants. */
static void cabin_position(unsigned k, const AssetCabin *g, int32_t side, int32_t height) {
    Fixture *f = rigs + k;
    f->c.scene = f->c.peer_scene = g->cell;
    const int32_t offset = k ? -215000 : 184000;
    f->c.center[0] = (float)offset * .001f;
    f->state.xyz1000[0] = g->x + offset + side;
    f->state.xyz1000[1] = g->y + height;
    f->state.xyz1000[2] = g->z;
}

static bool cabin_input(unsigned k, unsigned i, bool positive) {
    select_rig(k);
    bool ok = run_probe(story_map(active->c.mission), i, positive);
    save_rig();
    return ok;
}

static void idle_car(unsigned slot, unsigned n) {
    while (n--) {
        for (unsigned k = 0; k < 2; k++)
            assert(!cabin_input(k, slot, false));
        spin(1);
    }
}

static void wait_car(unsigned slot) {
    for (unsigned n = 0; n < 24; n++) {
        if (rigs[0].mail.permit[slot] && rigs[1].mail.permit[slot])
            return;
        for (unsigned k = 0; k < 2; k++)
            if (!rigs[k].mail.permit[slot])
                assert(!cabin_input(k, slot, false));
        spin(1);
    }
    assert(false && "asset cabin did not complete the boarding exchange");
}

static void test_elevators_require_both_living_pilots(void) {
    for (unsigned alt = 0; alt < 2; alt++)
        for (unsigned first = 0; first < 2; first++) {
            const unsigned other = first ^ 1;
            const unsigned id = alt ? 4015 : 4010;
            const Area *a = story_map(id);
            flight(id);
            load_pad();
            unsigned buttons = 0, rides = 0;
            for (unsigned i = 0; i < a->n_input; i++) {
                const InputRule *r = sensors + a->input + i;
                if (r->kind != ASSET_BUTTON)
                    continue;
                if (story_cabin(r))
                    rides++;
                else {
                    assert(!story_travel(r));
                    buttons++;
                }
            }
            assert(rides == 2 && buttons == 5);
            for (unsigned route = 0; route < 2; route++) {
                const AssetCabin *g = asset_cabins + route;
                unsigned i = g->sensor - a->input;
                assert(i < a->n_input && story_cabin(sensors + g->sensor) == g);
                cabin_position(first, g, -5500, 900);
                cabin_position(other, g, g->inside + 4000, 1100);
                spin(2);
                rigs[first].drops = 2;
                assert(!cabin_input(first, i, true));
                idle_car(i, 120);
                assert(rigs[first].out.boarding_stage == BOARDING_PRESENT
                       && rigs[first].out.boarding_site == i + 1);
                assert(!rigs[other].out.boarding_stage);
                assert(rigs[other].cache.input.cabin_note == CAR_OUTSIDE);
                cabin_position(other, g, 0, 110000);
                idle_car(i, 6); /* correct XZ, wrong floor */
                assert(rigs[other].cache.input.cabin_note == CAR_ABOVE);
                cabin_position(other, g, 9000, 1200);
                idle_car(i, 1);
                cabin_position(other, g, 36000, 500);
                idle_car(i, 4);
                cabin_position(other, g, 9000, 1300);
                wait_car(i);
                cabin_position(other, g, g->inside + 150, 700);
                spin(2);
                assert(!rigs[0].mail.permit[i] && !rigs[1].mail.permit[i]);
                cabin_position(other, g, 9000, 1300);
                wait_car(i);
                clock_ms += 210;
                callback_clock = clock_ms;
                assert(!cabin_input(first, i, false)); /* no stale permission */
                spin(1);
                wait_car(i);
                for (unsigned k = 0; k < 2; k++)
                    assert(cabin_input(k ^ first, i, false));
                spin(3);
                for (unsigned k = 0; k < 2; k++) {
                    assert(!cabin_input(k, i, true));
                    assert(rigs[k].out.boarding_stage == BOARDING_DEPARTED
                           && rigs[k].out.boarding_site == i + 1);
                }
            }
            /* A spectator does not have to become a physical passenger. */
            flight(id);
            load_pad();
            const AssetCabin *g = asset_cabins + 1;
            unsigned i = g->sensor - a->input;
            cabin_position(first, g, 2500, 1000);
            cabin_position(other, g, 800000, 0);
            rigs[other].c.down = true;
            rigs[first].c.guest = NULL;
            rigs[first].c.synced = false;
            spin(3);
            assert(!cabin_input(first, i, true));
            for (unsigned n = 0; n < 9; n++) {
                assert(!cabin_input(first, i, false));
                spin(1);
            }
            bool passenger = false, survivor = false;
            for (unsigned n = 0; n < 24 && !survivor; n++) {
                survivor = cabin_input(first, i, false);
                assert(!survivor || passenger);
                if (!passenger)
                    passenger = cabin_input(other, i, false);
                spin(1);
            }
            assert(passenger && survivor);
            spin(3);
            assert(!rigs[other].retries && !rigs[other].pulses && rigs[other].c.down);
        }
    puts("asset cabins: 2 trips, both contracts and roles, outside, wrong floor, fly-through, "
         "withdrawal, passenger and expiry");
}
