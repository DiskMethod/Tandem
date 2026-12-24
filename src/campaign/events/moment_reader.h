#ifndef TANDEM_MOMENT_READER_H
#define TANDEM_MOMENT_READER_H

/* A MAIN wait is evaluated once before its result group is assigned, then polled again. Neither
 * pass may perform I/O, block, advance clocks or execute script commands. */
enum { MOMENT_FIRST = 0xa99bcf, MOMENT_POLL = 0xa96def };

static bool moment_test(MomentRule *q, uint8_t test, uint8_t selector, uint8_t ratio) {
    if (test > 5 || selector > 5 || ratio > 1)
        return false;
    q->test = (uint8_t)(test | (selector << 3) | (ratio << 6));
    return true;
}

static bool moment_key(const Area *area, uintptr_t node, MomentRule *q, uint32_t initial_time) {
    switch (q->kind) {
        case MOMENT_RESIDENT:
            if (node_u8(node, 0x28) || node_u8(node, 0x29) != 1 || node_u8(node, 0x38)
                || node_u32(node, 0x3c) != 0x3f800000 || node_u8(node, 0x40))
                return false;
            q->subject = local_id(area, node_u32(node, 0x2c));
            q->test = 1;
            q->value = 0x3f800000;
            return q->subject >= 200 && q->subject < 5000;
        case MOMENT_CLOCK:
            if (node_u32(node, 0x28) > 5)
                return false;
            q->test = node_u8(node, 0x28);
            q->operand = node_u32(node, 0x2c);
            return true;
        case MOMENT_GROUP: {
            int32_t group = (int32_t)node_u32(node, 0x2c);
            if (node_u8(node, 0x28) || node_u8(node, 0x29) != 1 || !group || group < -128
                || group > 127)
                return false;
            q->test = 1;
            q->subject = (uint8_t)group;
            return true;
        }
        case MOMENT_DELAY:
            if (node_u8(node, 0x2c) != 1)
                return false;
            q->operand = initial_time;
            return true;
        case MOMENT_BREAK:
            if (node_u8(node, 0x28) != 1 || node_u8(node, 0x38) || node_u8(node, 0x40))
                return false;
            q->test = 1;
            q->subject = node_u32(node, 0x2c);
            q->value = node_u32(node, 0x3c);
            return true;
        case MOMENT_REGION:
        case MOMENT_RANGE:
            if (node_u8(node, 0x28) || node_u8(node, 0x29) != 1
                || node_u32(node, q->kind == MOMENT_REGION ? 0x44 : 0x48) != 0x3f800000
                || node_u8(node, q->kind == MOMENT_REGION ? 0x48 : 0x4c))
                return false;
            q->test = 1;
            q->subject = local_id(area, node_u32(node, 0x2c));
            q->operand = local_id(area, node_u32(node, 0x38));
            q->value = node_u32(node, 0x44);
            return q->subject && q->operand;
        case MOMENT_DEAD:
            if (node_u8(node, 0x28) || node_u8(node, 0x29) > 1
                || !moment_test(q, node_u8(node, 0x29), node_u8(node, 0x38), node_u8(node, 0x40)))
                return false;
            q->subject = local_id(area, node_u32(node, 0x2c));
            q->value = node_u32(node, 0x3c);
            return q->subject != 0;
        case MOMENT_EFFECT:
            if (node_u8(node, 0x28) || node_u8(node, 0x29) != 1 || node_u8(node, 0x3c)
                || node_u8(node, 0x44))
                return false;
            q->test = 1;
            q->subject = local_id(area, node_u32(node, 0x2c));
            q->operand = node_u32(node, 0x38);
            q->value = node_u32(node, 0x40);
            return q->subject != 0;
        case MOMENT_POINTS:
        case MOMENT_HEALTH:
        case MOMENT_SHIELD:
            if (!moment_test(q, node_u8(node, 0x34), node_u8(node, 0x3c), node_u8(node, 0x44)))
                return false;
            q->subject = local_id(area, node_u32(node, 0x28));
            q->operand = node_u32(node, 0x38);
            q->value = node_u32(node, 0x40);
            return q->subject != 0;
        default:
            return false;
    }
}

#include "campaign/presentation/chord_reader.h"

/* Missing and empty groups can both report success. Reproduce AND/OR only to corroborate the game's
 * own evaluation when membership is exact. Unknown results stay local. */
static bool moment_group(TandemRead read, const Area *area, uintptr_t event, const MomentRule *rule,
                         bool native, bool *eligible) {
    uintptr_t next;
    if (!GET(event, 0x38, next) || rule->operand < 2 || rule->operand > 10)
        return false;
    for (unsigned j = 0; next && j < 32; j++) {
        uintptr_t group[3];
        if (!GET(next, 0, group))
            return false;
        if ((uint8_t)group[0] != rule->subject) {
            next = group[2];
            continue;
        }
        uintptr_t leaf = group[1];
        if (phase_actor(rule) || rule->lead == MOMENT_TIMED_WAVE)
            return chord_group(read, area, rule, leaf, native, eligible);
        bool either = rule->subject >= 128, positive = !either;
        for (unsigned k = 0; k < rule->operand; k++) {
            uint8_t raw[0x28];
            if (!GET(leaf, 0, raw) || raw[0x19] != rule->subject || (raw[0x24] & 1))
                return false;
            bool result = (raw[0x18] & 1) != 0;
            positive = either ? (positive || result) : (positive && result);
            memcpy(&leaf, raw + 8, sizeof leaf);
        }
        return !leaf && positive == native;
    }
    return false;
}

static bool moment_observe(uintptr_t node, uintptr_t event, unsigned kind, uint32_t table,
                           uintptr_t caller, uint32_t initial_time) {
    bool first = caller == MOMENT_FIRST;
    if (!kind || (!first && caller != MOMENT_POLL))
        return false;
    MomentReader *reader = &bridge.moments;
    uint64_t token = atomic_load(&bridge.active);
    if (!token)
        return false;
    uint64_t now = callback_now();
    bool armed = atomic_load(&reader->armed) == token && now < atomic_load(&reader->expires);
    if (now >= atomic_load(&bridge.expires))
        return false;
    const Area *a = bridge_area(token);
    TandemRead read = atomic_load(&bridge.read);
    uint32_t map, raw;
    uint16_t slot;
    MomentRule q = {.kind = (uint8_t)kind};
    if (!a || !node || !read || !is_node(node, table) || (!first && node_u8(node, 0x19))
        || !moment_key(a, node, &q, initial_time) || !GET(event, 0x88, map) || !map_key(a, map)
        || !GET(event, 0x28, raw) || !GET(event, 0x2c, slot) || slot > 255)
        return false;
    q.event = (uint16_t)local_id(a, raw);
    q.slot = (uint8_t)slot;
    if (!q.event)
        return false;
    const MomentSpan *area = moment_span(a);
    int i = moment_find(area, &q, first);
    if (i < 0)
        return false;
    const MomentRule *rule = &moments[area->first + i];
    MomentNode *s = reader->sites + i;
    if (first && !armed) {
        /* A new registration at an old address invalidates any withheld
           pulse, even during pause. Don't inherit the prior occurrence. */
        if ((atomic_load(&s->occurrence) >> 8) == token)
            atomic_store(&s->owner, 0);
        return false;
    }
    if (!armed && !moment_transient(rule))
        return false;
    const Passage *walk = kind == MOMENT_EFFECT ? passage_for(a) : NULL;
    bool crossing = passage_site(walk, (unsigned)i);
    if (moment_count_edge(rule) || moment_component(rule) || crossing || rule->lead == MOMENT_CODA
        || ((unsigned)i + 1 < area->count && rule[1].lead == MOMENT_CODA)) {
        unsigned off =
            (kind == MOMENT_DEAD || kind == MOMENT_BREAK || kind == MOMENT_EFFECT) ? 0x2c : 0x28;
        if (node_u32(node, off + 4) || (node_u32(node, off + 8) & 0xffffu) != 0xffffu
            || (node_u8(node, 0x24) & 1))
            return false;
    }
    bool eligible = false;
    if (kind == MOMENT_GROUP
        && ((node_u8(node, 0x24) & 1)
            || !moment_group(read, a, event, rule, (node_u8(node, 0x18) & 1) != 0, &eligible)))
        return false;
    uint64_t old = atomic_load(&s->occurrence), id = old;
    if (!armed && ((old >> 8) != token || atomic_load(&s->signal) != old))
        return false;
    if ((old >> 8) != token || first) {
        if (!first && kind == MOMENT_DELAY)
            return true; /* no initial duration */
        unsigned n = (old >> 8) == token ? (unsigned)(old & 255) + 1 : 1;
        if (n > MOMENT_ORDINAL || ((old >> 8) == token && !(old & 255)))
            n = 0;
        id = (token << 8) | n;
        atomic_store(&s->owner, node);
        atomic_store(&s->event, event);
        atomic_store(&s->started, 0);
        atomic_store(&s->occurrence, id);
    }
    if (!(id & 255) || atomic_load(&s->owner) != node || atomic_load(&s->event) != event
        || (atomic_load(&s->consumed) & ~UINT64_C(0xf0)) == id)
        return true;
    uint64_t seen = atomic_load(&s->observed);
    if (old != id || !seen || now < seen || now - seen > 450)
        atomic_store(&s->run_since, now);
    atomic_store(&s->observed, now);
    if (phase_actor(rule))
        atomic_store(&s->eligible, eligible ? id : 0);
    /* Keep a raw sample for a direct passive AP endpoint. A previously
       withheld result in signal is not another independent observation. */
    if (moment_component(rule))
        atomic_store(&s->eligible, armed && (node_u8(node, 0x18) & 1) ? now : 0);
    volatile uint8_t *result = (volatile uint8_t *)(node + 0x18);
    bool local = (*result & 1) != 0;
    bool direct = false;
    if ((ed_direct(rule) || ed_level(rule)) && (id & 255) == 1) {
        unsigned off = kind == MOMENT_DEAD ? 0x2c : 0x28;
        direct = armed && !node_u8(node, 0x19) && !(node_u8(node, 0x24) & 1)
                 && !node_u32(node, off + 4) && (node_u32(node, off + 8) & 0xffffu) == 0xffffu;
        atomic_store(&s->native_result, direct ? id | (local ? MOMENT_CAPTURE : 0) : 0);
    }
    if (av_site(a, rule, (unsigned)i) < AV_WAITS) {
        /* A real, current, single-body level. Never infer it from signal,
           which can be a previously withheld result. */
        bool valid = armed && (id & 255) == 1 && !node_u8(node, 0x19) && !(node_u8(node, 0x24) & 1)
                     && !node_u32(node, 0x2c) && (node_u32(node, 0x30) & 0xffffu) == 0xffffu;
        atomic_store(&s->eligible, valid ? (local ? id | MOMENT_CAPTURE : id) : 0);
    }
    bool seeded = !moment_timed(rule) || atomic_load(&reader->clock) == token;
    bool held = atomic_load(&s->signal) == id;
    if (!local && held && av_site(a, rule, (unsigned)i) < AV_WAITS) {
        /* A real negative cannot spend a grant. Withdraw the public offer
           on the next service turn. A fresh TRUE reread within this same
           turn may still use the original, unexpired bilateral grant. */
        atomic_store(&s->signal, 0);
        atomic_store(&s->started, 0);
        return true;
    }
    if (kind == MOMENT_RESIDENT && !local && held) {
        /* AC6 can release and re-load a staged body in the same wait.
           A past positive is never permission to mark it loaded again. */
        atomic_store(&s->grant, 0);
        atomic_store(&s->until, 0);
        atomic_store(&s->signal, 0);
        /* A later loaded body gets its own corroboration window. Do
           not reuse time spent unloaded as time already waited. */
        atomic_store(&s->started, 0);
        return true;
    }
    if (!local && !held && moment_timed(rule))
        atomic_store(&s->started, 0);
    if (local && !held && armed) {
        if (!atomic_load(&s->started))
            atomic_store(&s->started, now);
        if (seeded) {
            atomic_store(&s->signal, id);
            held = true;
        }
    }
    uint64_t since = atomic_load(&s->started);
    bool prior = held && moment_transient(rule);
    bool expired = !armed || (since && now >= since && now - since >= moment_window(rule));
    uint64_t grant = atomic_load(&s->grant);
    bool permit = now < atomic_load(&s->until);
    uint64_t decision =
        direct && now < atomic_load(&s->decision_until) ? atomic_load(&s->decision) : 0;
    if (decision == id && held && atomic_load(&s->occurrence) == id
        && atomic_load(&reader->armed) == token && atomic_load(&bridge.active) == token) {
        if (local)
            *result &= (uint8_t)~1u;
        return true;
    }
    bool repair =
        armed && !held && permit
        && (decision == (id | MOMENT_REPAIR) || rule->lead == MOMENT_WAYPOINT
            || rule->lead == MOMENT_ALERT || (phase_actor(rule) && eligible && (id & 255) == 1)
            || (crossing && (id & 255) == 1
                && atomic_load(&reader->sites[walk->arm].consumed) == id)
            || (rule->lead == MOMENT_CODA && i > 0 && (id & 255) == 1
                && atomic_load(&s[-1].consumed) == id && atomic_load(&s[-1].event) == event))
        && grant == (id | MOMENT_REPAIR);
    if (!local && !prior && !repair)
        return true;
    if (atomic_load(&s->occurrence) != id || (armed && atomic_load(&reader->armed) != token)
        || atomic_load(&bridge.active) != token || atomic_load(&s->owner) != node
        || atomic_load(&s->event) != event)
        return true;
    /* A peer cannot supply a count or threshold. A live direct ratio
       requires our own independently observed crossing. A closed cohort can consume its own
       independently observed terminal receipts at an exact host poll.
       Otherwise preserve a short original pulse
       (including an exact positive group count we withheld ourselves)
       on this very node if the coordinator drops readiness mid-wait.
       Other repairs are limited to AI crossings, wake-ups, or an isolated
       after-effect AFTER both games already confirmed the same defeat,
       or a matched transition pulse behind a bilateral component gate. */
    if ((permit && grant == id && held && seeded) || repair || expired) {
        uint64_t done = id;
        if (expired)
            done |= MOMENT_LOCAL;
        if (!seeded)
            done |= MOMENT_EMPTY;
        if (!local) {
            if (!prior && !repair)
                return true;
            done |= prior ? MOMENT_CAPTURE : MOMENT_REPAIR;
            *result |= 1;
        }
        atomic_store(&s->finished, now);
        atomic_store(&s->consumed, done);
    } else if (local)
        *result &= (uint8_t)~1u;
    return true;
}
#endif
