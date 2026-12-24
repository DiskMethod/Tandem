/* Real script dispatcher, paired in memory. The game supplies a positive
   threshold on the host. Both clocks can advance independently. */
#include "tests/campaign/fixture.h"
#include "tests/campaign/fixture/moments.h"
static unsigned time_step, disturb, offers;
static ScorePacket score_message;
static size_t length_note;

static bool unused_team(const Campaign *c, uint16_t id, WorldCohort *v) {
    (void)c;
    (void)id;
    (void)v;
    return false;
}

static bool pilot_step(const Campaign *c, uint16_t subject, uint16_t placement, WorldStep *v) {
    assert(subject == 800 && placement == UINT16_MAX);
    *v = (WorldStep){.life = 11,
                     .incarnation = c->host ? 11 : 25,
                     .frame = 100 + time_step,
                     .observed_ms = c->now,
                     .edge = 100,
                     .phase = 99,
                     .fields = 5,
                     .ap = time_step < 2 ? 100 : 46,
                     .maximum = 100};
    if (!c->host) {
        if (disturb == 1)
            v->frame = 100; /* same lifetime but no applied progress */
        if (disturb == 2)
            v->life++;
        if (disturb == 3 && time_step > 2)
            v->ap = 86;
        if (disturb == 4)
            v->phase = 90;
        if (disturb == 5 && time_step >= 2)
            v->incarnation++;
        if (disturb == 6)
            v->ap = 0;
        if (disturb == 8)
            v->frame--; /* a sustained one-update delay */
        if (disturb == 10) {
            v->phase = 109;
            v->fields = 4;
        } /* missing shield, newer status */
    }
    return true;
}

static bool check_now(const Campaign *c, const WorldStep *v) {
    assert(!c->host && v->ap == 46 && v->life == 11);
    return disturb != 9;
}

static bool post(uint16_t type, const void *data, size_t len, bool reliable) {
    if (type != SC_PACKET)
        return send_frame(type, data, len, reliable);
    assert(!reliable && len <= sizeof score_message && active == rigs);
    memcpy(&score_message, data, len);
    length_note = len;
    ++offers;
    return true;
}

static void run_level(unsigned changed) {
    disturb = changed;
    offers = 0;
    length_note = 0;
    time_step = 0;
    moment_live(2010);
    const unsigned site = 5;
    assert(ed_level(moments + moment_span(story_map(2010))->first + site));
    for (unsigned j = 0; j < 2; j++) {
        rigs[j].c.step = pilot_step;
        rigs[j].c.step_current = check_now;
        rigs[j].c.cohort = unused_team;
        rigs[j].c.send = post;
        assert(!check_moment(j, site, true, false));
    }
    bool closed = false;
    for (time_step = 1; time_step <= 16; time_step++) {
        clock_ms += 60;
        step(0, 0);
        if (length_note) {
            select_rig(1);
            active->c.now = clock_ms;
            active->c.pose_data = clock_ms;
            active->c.pose_sender = score_message.stamp;
            assert(!story_receive(&active->c, SC_PACKET, &score_message, length_note - 1));
            if (disturb == 7)
                score_message.ticket++;
            assert(story_receive(&active->c, SC_PACKET, &score_message, length_note));
            save_rig();
            length_note = 0;
        }
        step(1, 0);
        check_moment(0, site, false, time_step >= 2);
        if (check_moment(1, site, false, false)) {
            closed = true;
            break;
        }
    }
    assert(offers >= 2 && closed == (!changed || changed == 8));
    if (closed)
        assert((rigs[1].mail.moments.sites[site].consumed & 255) == (1 | MOMENT_REPAIR));
}

static void inventory(void) {
    unsigned levels = 0, effects = 0, orders = 0, phases = 0, level_areas = 0, effect_areas = 0,
             order_areas = 0;
    for (unsigned m = 0; m < AREAS; m++) {
        const Area *a = areas + m;
        unsigned l = levels, e = effects, w = orders;
        const MomentSpan *s = moment_span(a);
        for (unsigned j = 0; j < s->count; j++) {
            const MomentRule *r = moments + s->first + j;
            levels += ed_level(r);
            effects += sc_effect(r);
            assert(!(ed_level(r) && ed_direct(r)));
        }
        const WaveSpan *v = wave_span(a);
        if (v)
            for (unsigned j = 0; j < v->length; j++)
                orders += sc_order(wave_rules + wave_arms[v->base + j].rule);
        if (a->mst == 680 || a->mst == 1090)
            for (unsigned j = 0; j < a->n_input; j++)
                phases += ep_rule(sensors + a->input + j);
        level_areas += l != levels;
        effect_areas += e != effects;
        order_areas += w != orders;
    }
    printf("Compiled sites only: live ratio %u/%u maps, effect %u/%u, orders %u/%u, native phase "
           "%u.\n",
           levels, level_areas, effects, effect_areas, orders, order_areas, phases);
}

static WorldStep ordered;

static bool clock_order(const Campaign *c, uint16_t entity, uint16_t at, WorldStep *out) {
    (void)c;
    (void)entity;
    (void)at;
    *out = ordered;
    return true;
}

static void test_wave(void) {
    moment_live(2010);
    const Area *a = story_map(2010);
    const WaveSpan *s = wave_span(a);
    unsigned i = 0;
    while (i < s->length && !sc_order(wave_rules + wave_arms[s->base + i].rule))
        i++;
    assert(i < s->length);
    const WaveArm *arm = wave_arms + s->base + i;
    const WaveRule *r = wave_rules + arm->rule;
    for (unsigned side = 0; side < 2; side++) {
        rigs[side].c.step = clock_order;
        rigs[side].c.cohort = unused_team;
    }
    select_rig(0);
    ordered = (WorldStep){.incarnation = 1,
                          .life = 1,
                          .placement = arm->placement,
                          .frame = 12,
                          .phase = 11,
                          .fields = 9,
                          .maximum = 100,
                          .ap = 70,
                          .observed_ms = clock_ms - 11};
    active->c.send = post;
    length_note = 0;
    sc_wave_match(&active->c, r, arm, i);
    sc_publish(&active->c);
    assert(!length_note); /* the last observation predated the order */
    active->c.now = clock_ms += 56;
    ordered.frame = 13;
    ordered.observed_ms = clock_ms;
    sc_publish(&active->c);
    assert(length_note && score_message.row[0].frame == 13);
    select_rig(1);
    active->c.now = clock_ms;
    active->c.pose_sender = score_message.stamp;
    active->c.pose_data = clock_ms;
    assert(story_receive(&active->c, SC_PACKET, &score_message, length_note));
    ordered.incarnation = 7;
    ordered.frame = 12;
    assert(!sc_wave_retry(&active->c, r, arm, i));
    ordered.frame = 13;
    ordered.phase = 15;
    ordered.fields = 8;
    assert(!sc_wave_retry(&active->c, r, arm, i)); /* later, but not the requested evidence */
    ordered.fields = 15;
    assert(sc_wave_retry(&active->c, r, arm, i)); /* a superset is sufficient */
    ordered.life++;
    assert(!sc_wave_retry(&active->c, r, arm, i));
    sc_reset();
    ordered.life--;
    assert(!sc_wave_retry(&active->c, r, arm, i));
}

int main(void) {
    install_test();
    inventory();
    test_wave();
    for (unsigned i = 0; i <= 10; i++)
        run_level(i);
    puts("Score: verified live crossing only; stale, replacement, repair, shield lag, zero and "
         "wrong attempt stay local.");
}
