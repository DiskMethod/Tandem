#include "pilot/weapons/batch.h"
#include "pilot/streams/actions.h"

typedef struct {
    uintptr_t actor, act, sync, parts[CG_MODELS];
    uint64_t handle;
    float parameter;
} CActor;

/* Rebuild the small local ownership map, never a pointer map from the
   sender. The fixed AC parts list can contain duplicate or unloaded entries.
   Refuse ambiguous selectors without losing the rest of the character. */
static bool actor(const Campaign *campaign, uintptr_t ac, CActor *out) {
    TandemRead read = campaign->read;
    uintptr_t vt, modules, model, eq, owner, h[CG_MODELS];
    uint64_t id;
    uint8_t gate;
    float delay;
    *out = (CActor){.actor = ac};
    if (!GET(ac, 0, vt) || vt != campaign->image + AC6_PLAYER_TYPE || !GET(ac, 8, out->handle)
        || (uint32_t)out->handle == UINT32_MAX || !GET(ac, 0x320, modules)
        || !GET(modules, 0x28, out->act)
        || !tandem_action_owner(campaign->image, read, out->act, ac, 0x37ff2d8)
        || !GET(modules, 0x30, out->sync)
        || !tandem_action_owner(campaign->image, read, out->sync, ac, 0x37ff820)
        || !GET(out->sync, 0x238, gate) || gate != 1 || !GET(out->sync, 0x10, delay)
        || !(delay <= 0) || !GET(out->act, 0x1c4, out->parameter) || !isfinite(out->parameter))
        return false;
    if (GET(ac, 0x47f8, eq) && GET(ac, 0x58, model) && valid(model) && GET(eq, 0, vt)
        && vt == campaign->image + 0x39f8b10 && GET(eq, 8, owner) && owner == model
        && GET(eq, 0xa8, h)) {
        for (unsigned i = 0; i < CG_MODELS; i++)
            if (h[i]) {
                uint32_t n;
                uintptr_t items[16];
                if (!GET(h[i], 0x88, n) || !n || n > 16 || !field(read, h[i], 8, items, n * 8))
                    continue;
                for (unsigned j = 0; j < n; j++) {
                    uintptr_t item = items[j], part;
                    uint32_t key, confirm;
                    if (!item || !GET(item, 0x170, key) || key >= CG_MODELS
                        || !GET(item, 0x1e0, part) || !valid(part)
                        || !tandem_action_owner(campaign->image, read, part, ac, 0x3802300)
                        || !GET(part, 0x30, confirm) || key != confirm)
                        continue;
                    uintptr_t p = out->parts[key];
                    out->parts[key] = !p || p == part ? part : UINTPTR_MAX;
                }
            }
    }
    return GET(ac, 8, id) && id == out->handle;
}

static bool graph(const Campaign *campaign, const CActor *a, unsigned group, unsigned index,
                  unsigned slot, TandemActionView *view, NativeActionRow *r) {
    TandemRead read = campaign->read;
    if (cg_lane(group, index, slot) < 0)
        return false;
    uint8_t selected;
    uintptr_t p;
    bool body = false;
    uint32_t pulse = 0;
    switch (group) {
        case CG_BODY:
            p = a->act + 0x20;
            body = true;
            pulse = 0x38;
            break;
        case CG_PART:
            p = a->act + 0x2700 + index * 0x1340u;
            if (!GET(p, 0x88, selected) || selected != index)
                return false;
            pulse = 0x18b;
            break;
        case CG_MODEL:
            if (!valid(a->parts[index]))
                return false;
            p = a->parts[index] + 0x40;
            body = true;
            break;
        default: {
            uint32_t select;
            if (!valid(a->parts[index]))
                return false;
            p = a->parts[index] + 0x1330 + slot * 0x12b0u;
            if (!GET(p, 0x15c, select) || select != index || !GET(p, 0x68, selected)
                || selected != slot)
                return false;
            break;
        }
    }
    return tandem_action_row(read, p, body, pulse, 0, view, r);
}

/* The body, each arm and every attached part use separate authored
   graphs. Match the row in the receiver's OWN table. A hash collision
   or an unrecognized graph is a rejection, never a numeric fallback. */
static uint32_t label(uint32_t rows, uint32_t row, uint32_t authored) {
    uint32_t code = (rows * 0x9e3779b1u) ^ (row * 0x85ebca6bu) ^ authored;
    code ^= code >> 16;
    code *= 0x7feb352du;
    code ^= code >> 15;
    return code ? code : 1;
}

static bool identify(TandemRead read, const TandemActionView *id, unsigned group, unsigned row,
                     unsigned total, uint16_t *state, uint32_t *stamp) {
    uint32_t value;
    unsigned base = group == CG_BODY || group == CG_MODEL ? 0x100 : 0x60;
    if (row >= total || !GET(id->data, base + row * 0xa0, value) || (uint16_t)value == UINT16_MAX)
        return false;
    *state = (uint16_t)value;
    *stamp = label(total, row, value);
    return true;
}

static int resolve(const Campaign *campaign, const CActor *a, const CAction *e) {
    NativeActionRow local = {0};
    TandemActionView id = {0};
    if (!graph(campaign, a, e->group, e->index, e->part, &id, &local))
        return -1;
    if (local.pending != -1)
        return -2;
    /* A single, bounded read avoids many per-row calls through Wine. */
    static uint8_t data[1000 * 0xa0];
    unsigned offset = e->group == CG_BODY || e->group == CG_MODEL ? 0x100 : 0x60;
    if (!local.rows || local.rows > 1000
        || !field(campaign->read, id.data, offset, data, local.rows * 0xa0))
        return -1;
    int found = -1;
    for (unsigned i = 0; i < local.rows; i++) {
        uint32_t code;
        memcpy(&code, data + i * 0xa0, 4);
        if ((uint16_t)code != e->state || label(local.rows, i, code) != e->label)
            continue;
        if (found != -1)
            return -1;
        if (e->group == CG_BODY && (data[i * 0xa0 + 0x70] & 1))
            return -1;
        found = (int)i;
    }
    if (found >= 0) {
        NativeActionRow after = {0};
        TandemActionView again = {0};
        if (!graph(campaign, a, e->group, e->index, e->part, &again, &after)
            || after.rows != local.rows || memcmp(&again, &id, sizeof(id)) || after.pending != -1)
            return -2;
    }
    return found;
}

static bool send_pulse(const Campaign *campaign, const CPulse *p, bool reference) {
    return campaign->send(reference ? CP_REFERENCE : CP_EDGE, p,
                          sizeof(uint32_t) + sizeof(CAction) * p->n, !reference);
}

/* A local queue refusing admission is not the same thing as a lost
   packet or an unread animation. Only a refused edge can be resubmitted
   here. A periodic snapshot must never overtake this small backlog. */
static void advance_output(const Campaign *campaign, CGestures *gestures) {
    unsigned used = 0;
    while (used < gestures->backlog) {
        CQueued *q = gestures->unsent + used;
        if (campaign->now < q->at || campaign->now - q->at > NR_TTL)
            ++gestures->abandoned;
        else if (!send_pulse(campaign, &q->pulse, false))
            break;
        else
            ++gestures->reposted;
        ++used;
    }
    if (used) {
        gestures->backlog -= used;
        if (gestures->backlog)
            memmove(gestures->unsent, gestures->unsent + used,
                    gestures->backlog * sizeof(*gestures->unsent));
    }
}

static void publish(const Campaign *campaign, CGestures *gestures, CPulse *p, bool reference) {
    if (!p->n)
        return;
    if ((gestures->backlog || !send_pulse(campaign, p, reference)) && !reference) {
        if (gestures->backlog == CG_TX) {
            memmove(gestures->unsent, gestures->unsent + 1,
                    (CG_TX - 1) * sizeof(*gestures->unsent));
            --gestures->backlog;
            ++gestures->abandoned;
        }
        CQueued *q = gestures->unsent + gestures->backlog++;
        q->pulse = *p;
        q->at = campaign->now;
    }
    p->n = 0;
}

static void capture_lane(const Campaign *campaign, CGestures *gestures, const CActor *ac,
                         unsigned group, unsigned i, unsigned part, CPulse *changed,
                         CPulse *summary, bool keyframe) {
    int lane = cg_lane(group, i, part);
    if (lane < 0)
        return;
    NativeActionRow r = {0};
    TandemActionView id = {0};
    if (!graph(campaign, ac, group, i, part, &id, &r))
        return;
    CCounter *prior = &gestures->tx[lane];
    bool first = !prior->mark;
    bool update =
        first || r.row != prior->row || r.entries != prior->entry || r.rows != prior->count
        || (group == CG_BODY && r.pulse && !prior->edge && campaign->now - prior->at > 35);
    prior->edge = (uint8_t)r.pulse;
    if (update) {
        CAction entry = {.group = (uint8_t)group, .index = (uint8_t)i, .part = (uint8_t)part};
        if (!identify(campaign->read, &id, group, (unsigned)r.row, r.rows, &entry.state,
                      &entry.label))
            return;
        if (group == CG_BODY) {
            double angle = remainder(ac->parameter, 6.283185307179586);
            entry.parameter = (int16_t)lround(32767. * angle / 3.141592653589793);
        }
        entry.ordinal = ++prior->mark;
        prior->row = r.row;
        prior->count = r.rows;
        prior->entry = r.entries;
        prior->sample = entry;
        prior->at = campaign->now;
        if (!first || (group == CG_BODY && r.row > 0) || (group == CG_PART && r.row > 0)
            || (group >= CG_MODEL && r.row > 0)) {
            if (changed->n == CG_LIST)
                publish(campaign, gestures, changed, false);
            changed->change[changed->n++] = entry;
        }
    }
    if (keyframe && prior->mark) {
        /* A sustained body state can turn for seconds without a new
           entry. A reference carries its current parameter, not the one
           seen at the beginning of the boost. No extra attack edges. */
        if (group == CG_BODY) {
            double angle = remainder(ac->parameter, 6.283185307179586);
            prior->sample.parameter = (int16_t)lround(32767. * angle / 3.141592653589793);
        }
        if (summary->n == CG_LIST)
            publish(campaign, gestures, summary, true);
        CAction ref = prior->sample;
        /* A periodic view is not a new pull of the trigger. Preserve
           the time of the actual entry on a mounted action, including
           when the first reliable edge never reached the consumer.
           Initial configuration and the return to row zero still
           describe the standing rig, not a new weapon transition. */
        if (group == CG_MOUNT && prior->mark > 1 && prior->row > 0) {
            uint64_t elapsed = campaign->now >= prior->at ? campaign->now - prior->at : UINT64_MAX;
            ref.age4 = elapsed >= 4u * UINT8_MAX ? UINT8_MAX : (uint8_t)((elapsed + 3) / 4);
        }
        summary->change[summary->n++] = ref;
    }
}

void cg_capture(const Campaign *campaign, CGestures *gestures) {
    CActor owner;
    if (!actor(campaign, campaign->self->actor, &owner))
        return;
    if (gestures->self != owner.actor || gestures->self_handle != owner.handle) {
        /* A different local controller cannot inherit a failed send.
           Keep ordinals monotonic; force a fresh view of the new owner. */
        gestures->self = owner.actor;
        gestures->self_handle = owner.handle;
        gestures->abandoned += gestures->backlog;
        gestures->backlog = 0;
        gestures->reference = 0;
        for (unsigned j = 0; j < CG_BANK; j++)
            gestures->tx[j].count = 0;
    }
    advance_output(campaign, gestures);
    CPulse p = {0}, base = {0};
    bool sync = !gestures->reference || campaign->now - gestures->reference >= 280;
    capture_lane(campaign, gestures, &owner, CG_BODY, 0, 0, &p, &base, sync);
    for (unsigned j = 0; j < CG_PIECES; j++)
        capture_lane(campaign, gestures, &owner, CG_PART, j, 0, &p, &base, sync);
    for (unsigned i = 0; i < CG_MODELS; i++)
        if (valid(owner.parts[i])) {
            capture_lane(campaign, gestures, &owner, CG_MODEL, i, 0, &p, &base, sync);
            for (unsigned j = 0; j < CG_MOUNTS; j++)
                capture_lane(campaign, gestures, &owner, CG_MOUNT, i, j, &p, &base, sync);
        }
    publish(campaign, gestures, &p, false);
    if (sync) {
        publish(campaign, gestures, &base, true);
        if (!gestures->backlog)
            gestures->reference = campaign->now;
    }
}

bool cg_receive(const Campaign *campaign, CGestures *gestures, const TcHead *header,
                const void *bytes, uint64_t due) {
    if (!cg_validate(bytes, header->bytes)
        || (header->kind != CP_EDGE && header->kind != CP_REFERENCE))
        return false;
    if (header->kind == CP_EDGE) {
        const CPulse *p = bytes;
        for (unsigned j = 0; j < p->n; j++)
            if (p->change[j].age4)
                return false;
    }
    if (!campaign->synced || !campaign->guest)
        return true; /* the next reference includes all lanes */
    if (gestures->count == CG_QUEUE) {
        unsigned discard = 0;
        while (discard < gestures->count && !gestures->waiting[discard].periodic)
            ++discard;
        ++gestures->dropped;
        if (discard == gestures->count) {
            if (header->kind == CP_REFERENCE)
                return true;
            discard = 0;
        }
        if (discard + 1 < gestures->count)
            memmove(gestures->waiting + discard, gestures->waiting + discard + 1,
                    (gestures->count - 1 - discard) * sizeof(*gestures->waiting));
        --gestures->count;
    }
    unsigned at = gestures->count++;
    /* Sort the small queue by sender phase; a late reliable edge must
       never replace a more recent committed reference. */
    while (at && gestures->waiting[at - 1].due > due) {
        gestures->waiting[at] = gestures->waiting[at - 1];
        --at;
    }
    CQueued *item = &gestures->waiting[at];
    item->at = campaign->now;
    item->due = due;
    item->sample = header->sample_ms;
    item->periodic = header->kind == CP_REFERENCE;
    memcpy(&item->pulse, bytes, header->bytes);
    return true;
}

/* Keep selected rows in their original packet until the reader reports
   consumption. This preserves the original deadlines across explicit
   unread expirations, including for a repeated row with a new ordinal. */
static bool settle(const Campaign *campaign, CGestures *gestures, const NrBus *bus) {
    if (!gestures->staging.n)
        return true;
    bool read = atomic_load(&bus->last_read) == gestures->staged_serial;
    bool expired = atomic_load(&bus->unread_serial) == gestures->staged_serial;
    if (!read && !expired && campaign->now >= gestures->staged_at
        && campaign->now - gestures->staged_at <= 400)
        return false;
    if (read || !expired) {
        for (unsigned j = 0; j < gestures->staging.n; j++) {
            const CAction *v = &gestures->staging.change[j];
            int lane = cg_lane(v->group, v->index, v->part);
            if (lane < 0)
                continue;
            if (lane == 0 && read) {
                ++gestures->body_reads;
                if (v->ordinal == gestures->restored)
                    ++gestures->realigned;
            }
            uint32_t *through = read ? gestures->rx + lane : gestures->retired + lane;
            if (*through < v->ordinal) {
                *through = v->ordinal;
                if (lane == 0 && read) {
                    gestures->gait = *v;
                    gestures->drift = gestures->last_probe = 0;
                }
            }
        }
        if (read)
            gestures->applied += gestures->staging.n;
        else
            ++gestures->uncertain; /* partial or missing receipt: never replay on a guess */
    } else
        ++gestures->unread;
    gestures->staging.n = 0;
    return true;
}

static void retire_scene(CGestures *gestures, const CPulse *p) {
    for (unsigned j = 0; j < p->n; j++) {
        const CAction *a = p->change + j;
        int lane = cg_lane(a->group, a->index, a->part);
        if (lane >= 0 && a->ordinal > gestures->rx[lane] && a->ordinal > gestures->retired[lane])
            gestures->retired[lane] = a->ordinal;
    }
}

/* An origin change isn't a new controller. Acknowledge a completed
   read, retire anything of uncertain disposition (possibly partially
   polled), and drop queued old-scene work. A periodic copy is state,
   not a second entry into a recoil, melee, gait or weapon animation. */
void cg_rebase(const Campaign *campaign, CGestures *gestures, const NrBus *bus) {
    if (!settle(campaign, gestures, bus)) {
        retire_scene(gestures, &gestures->staging);
        ++gestures->uncertain;
    }
    for (unsigned i = 0; i < gestures->count; i++)
        retire_scene(gestures, &gestures->waiting[i].pulse);
    gestures->count = gestures->cursor = gestures->staging.n = 0;
    gestures->drift = gestures->last_probe = 0;
    gestures->watching = gestures->frozen = false;
}

/* Compact old / acknowledged entries first. Only one due action per
   independent lane can enter a native batch. Older ordinals keep priority
   in their own lane, not over a gesture on another limb. */
typedef struct {
    uint32_t ordinal;
    uint16_t packet, index;
} CChoice;

static unsigned choices(const Campaign *campaign, CGestures *gestures, CChoice pick[CG_BANK],
                        uint16_t order[CG_BANK]) {
    unsigned kept = 0, n = 0;
    for (unsigned j = 0; j < gestures->count; j++) {
        CQueued *q = gestures->waiting + j;
        if (campaign->now >= q->due
            && (campaign->now - q->due > CG_PLAYOUT_MS || campaign->now < q->at
                || campaign->now - q->at > 490)) {
            ++gestures->skipped;
            continue;
        }
        unsigned left = 0;
        for (unsigned k = 0; k < q->pulse.n; k++) {
            CAction e = q->pulse.change[k];
            int lane = cg_lane(e.group, e.index, e.part);
            /* A body reference is normally FUTURE-dated by the pose
               buffer + 25 ms. Don't discard it as an acknowledged
               action before sustain_reference can examine it. Preserve
               only this one body observation until due, never another
               limb, action, expired packet or new authority to replay. */
            if (!lane && q->periodic && q->due > campaign->now && q->due - campaign->now <= 360
                && campaign->down && !campaign->peer_down && gestures->watching && e.ordinal
                && q->sample > gestures->last_sample && q->at >= gestures->view_from
                && e.ordinal == gestures->gait.ordinal && e.ordinal == gestures->rx[0]
                && e.ordinal > gestures->retired[0] && e.ordinal != gestures->restored
                && e.label == gestures->gait.label && e.state == gestures->gait.state) {
                q->pulse.change[left++] = e;
                continue;
            }
            if (lane < 0 || e.ordinal <= gestures->rx[lane] || e.ordinal <= gestures->retired[lane])
                continue;
            if (e.age4 && campaign->now >= q->due
                && campaign->now - q->due + 4u * e.age4 > CG_PLAYOUT_MS) {
                gestures->retired[lane] = e.ordinal;
                ++gestures->aged_out;
                continue;
            }
            if (campaign->now >= q->due
                && (!pick[lane].ordinal || e.ordinal < pick[lane].ordinal)) {
                if (!pick[lane].ordinal)
                    order[n++] = (uint16_t)lane;
                pick[lane] = (CChoice){e.ordinal, (uint16_t)kept, (uint16_t)left};
            }
            q->pulse.change[left++] = e;
        }
        if (left) {
            q->pulse.n = left;
            if (kept != j)
                gestures->waiting[kept] = *q;
            ++kept;
        }
    }
    gestures->count = kept;
    return n;
}

#include "pilot/combat/sustain.h"

void cg_apply(const Campaign *campaign, CGestures *gestures, NrBus *bus, uint64_t generation) {
    if (!campaign->guest || !settle(campaign, gestures, bus) || !gestures->count
        || gestures->serial == UINT32_MAX)
        return;
    CChoice pick[CG_BANK] = {0};
    uint16_t order[CG_BANK];
    CAction refresh = {0};
    bool probe = sustain_reference(campaign, gestures, &refresh);
    unsigned due = choices(campaign, gestures, pick, order);
    if (!due && !probe)
        return;
    if (!nr_available(bus, generation, gestures->serial + 1)) {
        ++gestures->backpressure;
        return;
    }
    CActor ac;
    if (!actor(campaign, campaign->guest->actor, &ac) || ac.handle != campaign->guest->handle)
        return;
    CAction items[CG_LIST];
    int rows[CG_LIST];
    unsigned sent = 0, per_group[CG_GROUPS] = {0}, inspected = 0;
    /* Oldest due message first, NOT the lowest part number. Otherwise
       sixteen busy selectors can permanently crowd out number 45. For
       very large sets rotate the bounded probe window as well. */
    unsigned start = due > CG_VISITS ? gestures->cursor % due : 0;
    bool blocked = false;
    for (unsigned step = 0; step < due && sent < CG_LIST && inspected < CG_VISITS; step++) {
        unsigned at = (start + step) % due;
        unsigned lane = order[at];
        CChoice q = pick[lane];
        CAction *e = &gestures->waiting[q.packet].pulse.change[q.index];
        if (e->ordinal <= gestures->retired[lane])
            continue;
        if (per_group[e->group] >= 16)
            continue;
        ++inspected;
        gestures->cursor = at + 1;
        int row = resolve(campaign, &ac, e);
        if (e->group == CG_BODY) {
            /* choices() admits only due samples at most 360 ms old.
               Count a busy body separately from every attachment. */
            unsigned age = (unsigned)(campaign->now - gestures->waiting[q.packet].due);
            if (age > gestures->body_delay)
                gestures->body_delay = age;
            if (row == -2)
                ++gestures->body_busy;
        }
        if (row == -2) {
            blocked = true;
            ++gestures->deferred;
            continue;
        }
        if (row < 0) {
            /* Reject this sample, not a later reference to the same
               authored row on a newly resident graph. */
            ++gestures->refused;
            e->ordinal = 0;
            continue;
        }
        ++per_group[e->group];
        rows[sent] = row;
        items[sent++] = *e;
    }
    bool rejoin = false;
    if (probe && !pick[0].ordinal && sent < CG_LIST) {
        int row = sustain_row(campaign, gestures, &ac, &refresh);
        if (row >= 0) {
            rows[sent] = row;
            items[sent++] = refresh;
            rejoin = true;
        }
    }
    if (!sent)
        return;
    if (!native_batch(campaign, bus, items, rows, sent, gestures->serial + 1, generation)) {
        ++gestures->refused;
        return;
    }
    /* Retire a renewal on submission even if the reader goes away;
       only a genuine consumption receipt counts as a realignment. */
    if (rejoin)
        gestures->restored = refresh.ordinal;
    if (blocked)
        gestures->unstalled += sent;
    gestures->staged_serial = ++gestures->serial;
    gestures->staged_at = campaign->now;
    gestures->staging.n = sent;
    memcpy(gestures->staging.change, items, sent * sizeof(*items));
}
