#include "tests/campaign/fixture/moments.h"
#include "tests/campaign/presentation/chord_pairs.inc"

static void late_echo_test(void) {
    unsigned matches = 0, refused = 0;
    for (unsigned first = 0; first < 2; first++)
        for (unsigned fault = 0; fault < 9; fault++) {
            unsigned slow = !first, i = moment_site(2010, MOMENT_HEALTH, 2241, 0);
            moment_live(2010);
            assert(!check_moment(first, i, true, true) && !check_moment(slow, i, true, false));
            for (unsigned j = 1; j <= 19; j++) {
                spin(1);
                assert(check_moment(first, i, false, true) == (j == 19));
                assert(!check_moment(slow, i, false, false));
            }
            Fixture *fast = &rigs[first];
            MomentNode *s = &fast->mail.moments.sites[i];
            assert((s->consumed & 255) == (1 | MOMENT_LOCAL));
            switch (fault) {
                case 1:
                    s->owner = 0;
                    break;
                case 2:
                    s->event = 0;
                    break;
                case 3:
                    fast->c.synced = false;
                    spin(1);
                    fast->c.synced = true;
                    break;
                case 4:
                    spin(151);
                    break; /* >18s from the local fallback */
                case 5:
                    s->signal = 0;
                    break;
                case 6:
                    assert(!check_moment(first, i, true, false));
                    break;
                case 7:
                    assert(!check_moment(slow, i, true, false));
                    break;
                case 8:
                    fast->drops = 1;
                    break;
            }
            spin(1);
            assert(!check_moment(slow, i, false, false)); /* no remote success */
            assert(!check_moment(slow, i, false, true));
            bool passed = false;
            for (unsigned j = 0; j < 5; j++) {
                spin(1);
                assert(!moment_fresh(&fast->cache.me.moments, i));
                assert(!check_moment(slow, i, false, false)); /* AP never comes from a receipt */
                if (check_moment(slow, i, false, true)) {
                    passed = true;
                    break;
                }
            }
            if (!fault || fault == 8) {
                assert(passed && moment_echo(&fast->cache.me.moments, i)
                       && (s->consumed & 255) == 17);
                assert((rigs[slow].mail.moments.sites[i].consumed & 255) == 1);
                ++matches;
            } else {
                assert(!passed);
                ++refused;
            }
        }
    assert(matches == 4 && refused == 14);
    puts("Late receipt: four confirmed local completions, fourteen stale/foreign/withdrawn cases; "
         "no projection.");
}

static void moment_catalog_test(void) {
    unsigned seen[MOMENT_RESIDENT + 1] = {0}, slots = 0, repairs = 0, alerts = 0,
                                    areas_with_clock = 0;
    for (unsigned j = 0; j < AREAS; j++) {
        const Area *a = &areas[j];
        unsigned id = 0;
        for (unsigned k = 0; k < CONTRACTS; k++)
            if (contracts[k].area == j) {
                id = contracts[k].id;
                break;
            }
        assert(id);
        moment_live(id);
        const MomentSpan *area = moment_span(a);
        assert(area->count && area->count <= MOMENT_LIMIT && area->first == slots);
        MomentWire w = {0};
        assert(moment_valid(a, &w, true));
        if (area->count < MOMENT_LIMIT) {
            moment_offer(&w, area->count, 1, false);
            assert(!moment_valid(a, &w, true));
        }
        w = (MomentWire){0};
        moment_offer(&w, 0, 0, true);
        assert(!moment_valid(a, &w, true)); /* no empty echo */
        bool clock = false;
        for (unsigned i = 0; i < area->count; i++, slots++) {
            const MomentRule *r = &moments[area->first + i];
            assert((unsigned)moment_find(area, r, true) == i && r->event
                   && r->kind <= MOMENT_RESIDENT);
            assert(!r->lead
                   || (r->lead == MOMENT_CODA       ? r->kind == MOMENT_EFFECT
                       : r->lead == MOMENT_WAYPOINT ? r->kind == MOMENT_REGION
                                                    : r->kind == MOMENT_GROUP));
            seen[r->kind]++;
            repairs += r->lead == MOMENT_WAYPOINT;
            alerts += r->lead == MOMENT_ALERT;
            w = (MomentWire){0};
            moment_publish(&w, i, true);
            assert(!moment_valid(a, &w, true)); /* source without a receipt */
            moment_offer(&w, i, 1, false);
            assert(!moment_fresh(&w, i));
            moment_publish(&w, i, true);
            assert(moment_valid(a, &w, false) == (r->lead == MOMENT_ALERT));
            assert(moment_valid(a, &w, true) == (r->lead == MOMENT_ALERT));
            if (r->lead == MOMENT_WAYPOINT) {
                unsigned channel = waypoint_channel(area, i);
                assert(channel < PASSAGE_CHANNEL);
                for (unsigned k = 0; k < area->count; k++) {
                    const MomentRule *other = moments + area->first + k;
                    assert(other->lead != MOMENT_CODA && !phase_actor(other));
                }
                w.ending[channel] = 13;
                assert(moment_valid(a, &w, true) && !moment_valid(a, &w, false));
                moment_publish(&w, i, false);
                assert(!moment_valid(a, &w, true));
            }
            if (r->kind == MOMENT_CLOCK)
                clock = true;
            unsigned first = i % 2, second = !first;
            assert(!check_moment(first, i, true, true));
            assert(!check_moment(second, i, true, false));
            cycle(0, 0);
            /* No fabricated success and a single edge can't commit. */
            assert(!check_moment(second, i, false, false));
            assert(!check_moment(first, i, false, true));
            assert(!check_moment(second, i, false, true));
            spin(2);
            for (unsigned side = 0; side < 2; side++) {
                const MomentWire *sent = &rigs[side].cache.me.moments;
                assert(moment_edge(sent, i) == 1 && moment_echo(sent, i));
                if (!moment_transient(r) && r->kind != MOMENT_RESIDENT)
                    assert(!check_moment(side, i, false, false)); /* even after permission */
                assert(check_moment(side, i, false, true));
                assert((rigs[side].mail.moments.sites[i].consumed & 255) == 1);
                assert(!check_moment(side, i, false, false)); /* no second release */
            }
            cycle(0, 0);
        }
        if (clock)
            areas_with_clock++;
    }
    assert(slots == sizeof moments / sizeof *moments && slots == 2946 && alerts == 22
           && seen[MOMENT_RESIDENT] == 132);
    assert(seen[MOMENT_CLOCK] == 64 && seen[MOMENT_DELAY] == 280 && areas_with_clock == 7
           && seen[MOMENT_GROUP] == 527 && seen[MOMENT_HEALTH] == 764 && seen[MOMENT_POINTS] == 97
           && seen[MOMENT_DEAD] == 140 && seen[MOMENT_EFFECT] == 431 && seen[MOMENT_REGION] == 462
           && seen[MOMENT_RANGE] == 7 && seen[MOMENT_BREAK] == 42 && repairs == 28);
    printf("scene catalog: %u typed waits across %u areas; each held, confirmed and consumed on "
           "both sides\n",
           slots, AREAS);
}

static void moment_failure_test(void) {
    unsigned load = moment_site(2140, MOMENT_RESIDENT, 2500, 0);
    moment_live(2140);
    assert(!check_moment(0, load, true, true) && !check_moment(1, load, true, true));
    cycle(0, 0);
    assert(!check_moment(0, load, false, false));
    assert(!check_moment(1, load, false, true));
    cycle(0, 0);
    assert(!moment_edge(&rigs[0].cache.me.moments, load));
    assert(!check_moment(0, load, false, false));
    assert(!check_moment(0, load, false, true));
    bool resumed[2] = {0};
    for (unsigned it = 0; it < 5; it++) {
        cycle(0, 0);
        for (unsigned side = 0; side < 2; side++)
            if (!resumed[side])
                resumed[side] = check_moment(side, load, false, true);
    }
    assert(resumed[0] && resumed[1]);
    moment_live(2140);
    assert(!check_moment(0, load, true, true));
    assert(!check_moment(1, load, true, false));
    cycle(0, 0);
    assert(!check_moment(0, load, false, false));
    spin(22);
    assert(!check_moment(0, load, false, true)); /* an old, withdrawn signal isn't a timeout */
    assert(!check_moment(1, load, false, true));
    spin(3);
    assert(check_moment(0, load, false, true) && check_moment(1, load, false, true));
    unsigned i = moment_site(2010, MOMENT_HEALTH, 2241, 0);
    moment_live(2010);
    MomentNode *n = &rigs[0].mail.moments.sites[i];
    for (unsigned turn = 1; turn <= MOMENT_ORDINAL; turn++) {
        assert(!check_moment(0, i, true, true));
        assert(!check_moment(1, i, true, false));
        cycle(0, 0);
        assert(!check_moment(0, i, false, true)); /* stale prior echo */
        assert(!check_moment(1, i, false, true));
        spin(2);
        assert(check_moment(0, i, false, true) && check_moment(1, i, false, true));
        assert((n->consumed & 255) == turn);
    }
    assert(check_moment(0, i, true, true) && check_moment(0, i, true, true));
    assert(!(n->occurrence & 255)); /* no ordinal wrap */
    moment_live(2010);
    assert(!check_moment(0, i, true, true));
    assert(!check_moment(1, i, true, false));
    for (unsigned k = 0; k < 18; k++) {
        cycle(0, 0);
        assert(!check_moment(0, i, false, true));
        assert(!check_moment(1, i, false, false));
    }
    cycle(0, 0);
    assert(check_moment(0, i, false, true));
    assert((n->consumed & 255) == (1 | MOMENT_LOCAL));
    assert(!check_moment(1, i, false, false)); /* silence is never a defeat */
    moment_live(2010);
    entity_ok = false;
    for (unsigned j = 0; j < 2; j++)
        assert(!check_moment(j, i, true, true));
    spin(2);
    for (unsigned j = 0; j < 2; j++)
        assert(!moment_edge(&rigs[j].cache.me.moments, i));
    entity_ok = true;
    select_rig(0);
    const Area *a = story_map(2010);
    const MomentRule *r = &moments[moment_span(a)->first + i];
    uintptr_t node = (uintptr_t)active->moment_node, event = (uintptr_t)active->sensor_event;
    build_moment(a, r, true);
    assert(!moment_observe(node, event, r->kind, moment_tables[r->kind], 0x1234, 0));
    put8(active->moment_node, 0x19, 1);
    assert(!moment_observe(node, event, r->kind, moment_tables[r->kind], MOMENT_POLL, 0));
    put8(active->moment_node, 0x19, 0);
    put8(active->moment_node, 0x44, 2);
    assert(!moment_observe(node, event, r->kind, moment_tables[r->kind], MOMENT_POLL, 0));
    build_moment(a, r, true);
    put32(active->sensor_event, 0x88, 0x01065000);
    assert(!moment_observe(node, event, r->kind, moment_tables[r->kind], MOMENT_POLL, 0));
    build_moment(a, r, true);
    put16(active->sensor_event, 0x2c, 0x100);
    assert(!moment_observe(node, event, r->kind, moment_tables[r->kind], MOMENT_FIRST, 0));
    build_moment(a, r, true);
    callback_clock += 400;
    assert(!moment_observe(node, event, r->kind, moment_tables[r->kind], MOMENT_POLL, 0));
    callback_clock = clock_ms;
    reset_inputs();
    assert(!moment_observe(node, event, r->kind, moment_tables[r->kind], MOMENT_POLL, 0));
    assert((active->moment_node[0x18] & 1) && !moment_edge(&story.me.moments, i));
    puts("scene proof: occurrence saturation, local-only timeout, actor/slot/owner/lease and "
         "restart fences");
}

static void moment_clock_test(void) {
    unsigned id = 5010;
    unsigned i = moment_site(id, MOMENT_CLOCK, 3130, 0);
    moment_live(id);
    for (unsigned j = 0; j < 2; j++)
        put64(rigs[j].profiles, 0x48, 0);
    spin(1);
    for (unsigned j = 0; j < 2; j++) {
        assert(!rigs[j].mail.moments.clock);
        assert(!check_moment(j, i, true, true)); /* native missing-owner zero */
    }
    spin(2);
    for (unsigned j = 0; j < 2; j++) {
        assert(!moment_edge(&rigs[j].cache.me.moments, i));
        ptr(rigs[j].profiles, 0x48, rigs[j].countdown);
        assert(!check_moment(j, i, false, false));
    }
    spin(2);
    for (unsigned j = 0; j < 2; j++)
        put32(rigs[j].countdown, 0x94, 0);
    spin(1);
    for (unsigned j = 0; j < 2; j++) {
        assert(rigs[j].mail.moments.clock);
        assert(!check_moment(j, i, false, true));
    }
    spin(2);
    assert(check_moment(0, i, false, true) && check_moment(1, i, false, true));
    /* Losing a countdown while the final timed wave is withheld must
       revoke authority, not turn a missing timer into a success. */
    i = moment_site(id, MOMENT_GROUP, 3810, 0);
    moment_live(id);
    assert(!check_moment(0, i, true, true));
    cycle(0, 0);
    assert(moment_edge(&rigs[0].cache.me.moments, i));
    put64(rigs[0].profiles, 0x48, 0);
    cycle(0, 0);
    assert(!moment_edge(&rigs[0].cache.me.moments, i));
    assert(!check_moment(0, i, false, true));
    assert(!check_moment(1, i, true, false));
    ptr(rigs[0].profiles, 0x48, rigs[0].countdown);
    put32(rigs[0].countdown, 0x94, 0);
    spin(1);
    assert(!moment_edge(&rigs[0].cache.me.moments, i));
    put32(rigs[0].countdown, 0x94, 0x41f00000);
    spin(1);
    assert(!moment_edge(&rigs[0].cache.me.moments, i));
    assert(!check_moment(0, i, false, true)); /* new local observation on the restored timer */
    assert(!check_moment(1, i, false, true));
    spin(2);
    assert(check_moment(0, i, false, true) && check_moment(1, i, false, true));
    puts("countdown: missing owner cannot announce zero; real owner + elapsed threshold can");
}

static void moment_route_test(void) {
    const unsigned id = 2140;
    unsigned i = moment_site(id, MOMENT_REGION, 2700, 1);
    for (unsigned scenario = 0; scenario < 4; scenario++) {
        moment_live(id);
        test_controller[0] = test_controller[1] = 51;
        unsigned source = scenario == 2;
        /* 0: missed waypoint. 1: pose diverged. 2: wrong role.
           3: actor returned too late for a waypoint repair. */
        aligned_ok = scenario == 0 || scenario == 2;
        assert(!check_moment(source, i, true, true));
        assert(!check_moment(!source, i, true, false));
        bool result[2] = {false, false};
        for (unsigned tick = 0; tick < 7; tick++) {
            cycle(0, 0);
            if (scenario == 3 && tick == 5)
                aligned_ok = true;
            for (unsigned j = 0; j < 2; j++)
                if (!result[j])
                    result[j] =
                        check_moment(j, i, false, false); /* original pulse already passed */
        }
        assert(result[source] && result[!source] == (scenario == 0));
        assert((rigs[source].mail.moments.sites[i].consumed & MOMENT_CAPTURE) != 0);
        if (!scenario)
            assert((rigs[1].mail.moments.sites[i].consumed & 255) == (1 | MOMENT_REPAIR));
    }
    puts("escort: one missed waypoint repaired only from a current host and a live, matching "
         "aligned actor");
}

static void moment_alert_test(void) {
    unsigned cases = 0;
    for (unsigned j = 0; j < AREAS; j++) {
        const MomentSpan *area = moment_span(&areas[j]);
        for (unsigned i = 0; i < area->count; i++) {
            const MomentRule *r = &moments[area->first + i];
            if (r->lead != MOMENT_ALERT)
                continue;
            unsigned id = 0;
            for (unsigned k = 0; k < CONTRACTS; k++)
                if (contracts[k].area == j) {
                    id = contracts[k].id;
                    break;
                }
            assert(id && r->kind == MOMENT_GROUP && r->subject >= 128 && r->guard);
            for (unsigned source = 0; source < 2; source++) {
                moment_live(id);
                assert(!check_moment(source, i, true, true));
                assert(!check_moment(!source, i, true, false));
                bool original = false, activated = false;
                for (unsigned t = 0; t < 5; t++) {
                    cycle(0, 0);
                    const MomentWire *mine = &rigs[source].cache.me.moments;
                    assert(moment_fresh(mine, i) == (t < 4));
                    assert(!moment_fresh(&rigs[!source].cache.me.moments, i));
                    if (!original)
                        original = check_moment(source, i, false, false);
                    if (!activated)
                        activated = check_moment(!source, i, false, false);
                }
                assert(original && activated);
                assert((rigs[source].mail.moments.sites[i].consumed & 255) == (1 | MOMENT_CAPTURE));
                assert((rigs[!source].mail.moments.sites[i].consumed & 255) == (1 | MOMENT_REPAIR));
                assert(!check_moment(!source, i, false, false)); /* not a new hit */
                cases++;
            }
        }
    }
    assert(cases == 44);
    unsigned i = moment_site(2010, MOMENT_GROUP, 2253, 0);
    for (unsigned scenario = 0; scenario < 4; scenario++) {
        /* Mutual silence, actor mismatch, missing source proof and source
           down. A bare, echoed occurrence is never combat evidence. */
        moment_live(2010);
        assert(!check_moment(1, i, true, false));
        select_rig(1);
        if (scenario)
            moment_offer(&story.peer.moments, i, 1, true);
        if (scenario == 1 || scenario == 3)
            moment_publish(&story.peer.moments, i, true);
        if (scenario == 1)
            aligned_ok = false;
        if (scenario == 3)
            active->c.peer_down = true;
        const Area *a = story_map(2010);
        moment_tick(&active->c, a);
        assert(!moment_edge(&story.me.moments, i) && !bridge.moments.sites[i].grant);
        save_rig();
        assert(!check_moment(1, i, false, false));
    }
    /* The wing sees the alert, but an actor correction or an expired
       source just before the next poll invalidates an unused grant. */
    for (unsigned scenario = 0; scenario < 4; scenario++) {
        moment_live(2010);
        assert(!check_moment(1, i, true, false));
        select_rig(1);
        moment_offer(&story.peer.moments, i, 1, true);
        moment_publish(&story.peer.moments, i, true);
        moment_tick(&active->c, story_map(2010));
        assert(bridge.moments.sites[i].grant);
        if (scenario == 0)
            aligned_ok = false;
        if (scenario == 1)
            moment_publish(&story.peer.moments, i, false);
        if (scenario == 2)
            story.input.moments.peer_at[i] = callback_clock - 500;
        if (scenario == 3)
            story.peer.pause = 1;
        moment_tick(&active->c, story_map(2010));
        assert(!bridge.moments.sites[i].grant);
        if (scenario == 3) {
            assert(!bridge.moments.armed);
            assert(!moment_observe((uintptr_t)active->moment_node, (uintptr_t)active->sensor_event,
                                   MOMENT_GROUP, moment_tables[MOMENT_GROUP], MOMENT_POLL, 0));
            assert(!(active->moment_node[0x18] & 1));
            save_rig();
            continue;
        }
        save_rig();
        assert(!check_moment(1, i, false, false));
    }
    puts("AI wake-up: 44 two-direction alerts, no mirrored source, stale, down or unaligned "
         "wake-up");
}

static void moment_group_test(void) {
    /* AC6 itself can return positive when a group is not present; that
       cannot authorize the other machine to wake an AI or advance. */
    moment_live(2010);
    select_rig(0);
    unsigned i = moment_site(2010, MOMENT_GROUP, 2253, 0);
    const Area *a = story_map(2010);
    const MomentRule *r = &moments[moment_span(a)->first + i];
    uintptr_t node = (uintptr_t)active->moment_node, event = (uintptr_t)active->sensor_event;
    assert(r->operand == 10 && r->lead == MOMENT_ALERT);
    for (unsigned scenario = 0; scenario < 8; scenario++) {
        build_moment(a, r, true);
        switch (scenario) {
            case 0:
                put64(active->sensor_event, 0x38, 0);
                break;
            case 1:
                put64(active->moment_group[1], 8, 0);
                break;
            case 2:
                ptr(active->moment_group[0], 0x10, active->moment_group[0]);
                break;
            case 3:
                put64(active->moment_leaf[7], 8, 0);
                break;
            case 4:
                ptr(active->moment_leaf[9], 8, active->moment_leaf[0]);
                break;
            case 5:
                put8(active->moment_leaf[1], 0x19, 1);
                break;
            case 6:
                put8(active->moment_leaf[0], 0x18, 0);
                break;
            case 7:
                put8(active->moment_leaf[1], 0x24, 3);
                break;
        }
        assert(!moment_observe(node, event, r->kind, moment_tables[r->kind], MOMENT_FIRST, 0));
        assert(!bridge.moments.sites[i].signal && !bridge.moments.sites[i].occurrence);
        assert(active->moment_node[0x18] & 1); /* original is left alone */
    }
    save_rig();
    assert(!check_moment(0, i, true, true));
    assert((rigs[0].mail.moments.sites[i].occurrence & 255) == 1);
    puts("scene groups: reject absent, empty, cyclic, torn, forced or unmatched native groups");
}

static void moment_pulse_test(void) {
    unsigned i = moment_site(2050, MOMENT_GROUP, 5270, 0);
    moment_live(2050);
    assert(!check_moment(0, i, true, true)); /* local, transient effect group */
    assert(!check_moment(1, i, true, false));
    select_rig(0);
    story.me.pause = 1;
    moment_tick(&active->c, story_map(2050));
    save_rig();
    assert(!rigs[0].mail.moments.armed);
    assert(check_moment(0, i, false, false)); /* release original on interruption */
    assert((rigs[0].mail.moments.sites[i].consumed & 255) == (1 | MOMENT_LOCAL | MOMENT_CAPTURE));
    assert(!check_moment(1, i, false, false));
    assert(!check_moment(0, i, false, false));
    moment_live(2050);
    assert(!check_moment(0, i, true, true));
    rigs[0].c.now += 400; /* callback lease elapsed, same actor and local pulse */
    assert(check_moment(0, i, false, false));
    assert((rigs[0].mail.moments.sites[i].consumed & 255) == (1 | MOMENT_LOCAL | MOMENT_CAPTURE));
    /* A health objective remains local even if the peer saw it and the
       packet includes a claimed AI source at an entirely different site. */
    i = moment_site(2080, MOMENT_HEALTH, 2450, 0);
    moment_live(2080);
    assert(!check_moment(1, i, true, false));
    select_rig(1);
    moment_offer(&story.peer.moments, i, 1, true);
    moment_publish(&story.peer.moments, i, true);
    assert(!frame_valid(&story.peer));
    moment_tick(&active->c, story_map(2080));
    assert(!bridge.moments.sites[i].grant);
    save_rig();
    assert(!check_moment(1, i, false, false));
    puts("scene leases: interrupted original effect retained once; objective activation cannot be "
         "invented");
}

static void moment_count_test(void) {
    unsigned total = 0, missions = 0, traces = 0;
    for (unsigned c = 0; c < CONTRACTS; c++) {
        const Contract *co = contracts + c;
        const Area *a = areas + co->area;
        const MomentSpan *span = moment_span(a);
        bool first = true;
        for (unsigned i = 0; i < span->count; i++) {
            const MomentRule *r = moments + span->first + i;
            if (!moment_count_edge(r))
                continue;
            if (first) {
                missions++;
                first = false;
            }
            total++;
            assert(!moment_lead(r, true) && !moment_lead(r, false));
            MomentRule bad = *r;
            bad.value = 0x3fc00000u;
            assert(!moment_count_edge(&bad));
            bad = *r;
            bad.value = 0;
            assert(!moment_count_edge(&bad));
            bad = *r;
            bad.test |= 64;
            assert(!moment_count_edge(&bad));
            bad = *r;
            bad.subject = 4800;
            assert(!moment_count_edge(&bad));
            bad = *r;
            bad.operand = 1;
            assert(!moment_count_edge(&bad));
            /* Neither game can invent a count it skipped. If both actually
               sampled it in different frames, release exactly once each. */
            moment_live(co->id);
            for (unsigned j = 0; j < 2; j++)
                assert(!check_moment(j, i, true, false));
            spin(2);
            assert(!check_moment(0, i, false, true));
            assert(!check_moment(1, i, false, false));
            spin(1);
            assert(!check_moment(0, i, false, false));
            assert(!check_moment(1, i, false, true));
            spin(2);
            for (unsigned j = 0; j < 2; j++) {
                assert(check_moment(j, i, false, false));
                assert((rigs[j].mail.moments.sites[i].consumed & 255) == (1 | MOMENT_CAPTURE));
                assert(!check_moment(j, i, false, false));
                traces++;
            }
        }
    }
    assert(missions == 14 && total == 60 && traces == 120);
    /* Do not retain a count for a different native event, qualified key,
       forced node, or a second registration in the same memory. */
    unsigned i = moment_site(2020, MOMENT_BREAK, 2600, 0);
    const Area *a = story_map(2020);
    const MomentRule *r = moments + moment_span(a)->first + i;
    for (unsigned f = 0; f < 6; f++) {
        moment_live(2020);
        assert(!check_moment(0, i, true, true));
        assert(!check_moment(1, i, true, true));
        spin(2);
        select_rig(0);
        build_moment(a, r, false);
        uint8_t *node = active->moment_node, *event = active->sensor_event;
        uint8_t other[0x100];
        memcpy(other, event, sizeof other);
        switch (f) {
            case 0:
                event = other;
                break;
            case 1:
                put32(node, 0x30, 1);
                break;
            case 2:
                put16(node, 0x34, 0);
                break;
            case 3:
                put8(node, 0x24, 1);
                break;
            case 4:
                assert(!check_moment(0, i, true, false));
                break;
            case 5:
                story.me.pause = 1;
                moment_tick(&active->c, a);
                assert(!moment_observe((uintptr_t)node, (uintptr_t)event, r->kind,
                                       moment_tables[r->kind], MOMENT_FIRST, 0));
                story.me.pause = 0;
                moment_tick(&active->c, a);
                break;
        }
        moment_observe((uintptr_t)node, (uintptr_t)event, r->kind, moment_tables[r->kind],
                       MOMENT_POLL, 0);
        assert(!(node[0x18] & 1));
    }
    puts("exact counts: 120 original edges retained, 14 contracts; skip, reuse, namespace and "
         "event guards");
}

static void moment_burst_test(void) {
    /* Saturate the busiest map, far beyond a plausible single game tick.
       10 actor checks per tick, repeated entities and actor-free waits
       cannot starve a later item. Local synthetic time is 60 Hz here. */
    unsigned id = 2220;
    moment_live(id);
    const MomentSpan *span = moment_span(story_map(id));
    bool passed[2][MOMENT_LIMIT] = {0};
    unsigned left = span->count * 2, elapsed = 0;
    assert(span->count == 188);
    while (left && elapsed < 600) {
        for (unsigned side = 0; side < 2; side++) {
            for (unsigned i = 0; i < span->count; i++)
                if (!passed[side][i]) {
                    if (check_moment(side, i, elapsed == 0, true)) {
                        assert((rigs[side].mail.moments.sites[i].consumed & 255) == 1);
                        passed[side][i] = true;
                        --left;
                    }
                }
        }
        if (left) {
            clock_ms += 17;
            elapsed += 17;
            step(0, 0);
            step(1, 0);
        }
    }
    assert(!left);
    printf("scene burst: %u simultaneous waits confirmed on both sides in %u simulated ms\n",
           span->count, elapsed);
}

static void moment_radio_test(unsigned runs) {
    unsigned lost = 0, duplicated = 0, requests = 0, peak = 0;
    for (unsigned j = 0; j < runs; j++) {
        reset();
        memset(&line, 0, sizeof line);
        line.rng = 27449u + j * 84931u;
        entity_ok = true;
        for (unsigned i = 0; i < 2; i++) {
            Fixture *f = &rigs[i];
            f->c.send = radio_send;
            f->c.epoch = 1;
            f->c.guest = &f->guest;
            f->c.synced = true;
            assert(tc_open(&line.flow[i], 63053 + j * 13 + i, i == 0, clock_ms));
        }
        travel(4300, 0, 0);
        for (unsigned i = 0; i < 2; i++)
            enter(&rigs[i], 2010, j * 2 + i + 1);
        travel(2700, 0, 0);
        assert(admitted(0) && admitted(1));
        unsigned index = moment_site(2010, MOMENT_HEALTH, 2241, 0);
        for (unsigned r = 0; r < 3; r++) {
            unsigned early = (j + r) % 2;
            unsigned lateness = 160 + 40 * ((j + r) % 8);
            unsigned passed[2] = {0};
            /* Lose initial notifications in some runs. The repeated
               heartbeat must carry the latest receipt and echo itself. */
            if ((j % 3) == 1)
                line.blocked = 1u << early;
            for (unsigned t = 20; t <= 2600; t += 20) {
                if (t == 120)
                    line.blocked = 0;
                for (unsigned i = 0; i < 2; i++)
                    if (!passed[i]) {
                        bool positive = i == early || t >= lateness;
                        if (check_moment(i, index, t == 20, positive)) {
                            assert(positive && t >= lateness);
                            assert((rigs[i].mail.moments.sites[index].consumed & 255) == r + 1);
                            passed[i] = t;
                        }
                    }
                travel(20, 0, 0);
                if (passed[0] && passed[1])
                    break;
            }
            assert(passed[0] && passed[1]);
            requests++;
            unsigned delta = passed[0] > passed[1] ? passed[0] - passed[1] : passed[1] - passed[0];
            if (delta > peak)
                peak = delta;
        }
        lost += line.drop;
        duplicated += line.duplicate;
    }
    assert(lost && duplicated);
    printf("scene transport: %u paired threshold waits, %u lost/blocked, %u duplicates, peak "
           "release skew %u ms\n",
           requests, lost, duplicated, peak);
}
