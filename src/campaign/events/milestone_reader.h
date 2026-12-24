#ifndef TANDEM_MILESTONE_READER_H
#define TANDEM_MILESTONE_READER_H

/* AC6 coalesces identical slot, event and variant requests. Distinguish operations 214 and 215 at
 * dispatch because both use variant zero. Record a milestone only if the local command appended
 * exactly one matching request. */
typedef struct {
    uintptr_t first, end, capacity;
} MilestoneQueue;

typedef struct {
    uintptr_t manager;
    uint64_t token;
    unsigned count, index;
    const MilestoneRule *rule;
} MilestoneIntent;

static bool milestone_queue(TandemRead read, uintptr_t manager, MilestoneQueue *q) {
    return read && GET(manager, 0x90, *q)
           && ((!q->first && !q->end && !q->capacity)
               || (valid(q->first) && q->first <= q->end && q->end <= q->capacity
                   && !((q->end - q->first) % 32) && !((q->capacity - q->first) % 32)
                   && q->capacity - q->first <= 32u * 4096u));
}

static MilestoneIntent milestone_start(TandemRead read, const Area *area, uint64_t token,
                                       uintptr_t owner, const StoryTalkCall *call) {
    if (!area || !token || call->argc != 2 || call->known != 3 || call->query
        || (unsigned)call->arg[0] > 255 || (unsigned)call->arg[1] >= 10000)
        return (MilestoneIntent){0};
    const MilestoneSpan *s = milestone_span(area);
    int i = milestone_index(s, call->arg[0] + call->arg[1]);
    if (i < 0)
        return (MilestoneIntent){0};
    const MilestoneRule *r = &milestones[s->first + i];
    uintptr_t mgr;
    MilestoneQueue q;
    if (r->event != call->arg[1] || r->slot != call->arg[0] || r->command != call->code
        || !GET(owner, 8, mgr) || !story_ptr(read, mgr, 0x48, owner)
        || !milestone_queue(read, mgr, &q))
        return (MilestoneIntent){0};
    return (MilestoneIntent){mgr, token, (unsigned)((q.end - q.first) / 32), (unsigned)i, r};
}

static bool event_appended(TandemRead read, const Area *area, uintptr_t owner, uintptr_t mgr,
                           unsigned before, unsigned want_slot, unsigned want_event) {
    MilestoneQueue q, again;
    uint32_t slot, event;
    uint8_t variant;
    return area && milestone_queue(read, mgr, &q) && (q.end - q.first) / 32 == before + 1
           && GET(q.end - 32, 0, slot) && slot == want_slot && GET(q.end - 32, 4, event)
           && event == story_map_base(area) + want_event && GET(q.end - 32, 8, variant) && !variant
           && milestone_queue(read, mgr, &again) && !memcmp(&q, &again, sizeof q)
           && story_ptr(read, owner, 8, mgr) && story_ptr(read, mgr, 0x48, owner);
}

/* Evidence only. These do not enter the milestone hold/permit logic:
   more than one controller can read the same occupancy signal. */
typedef struct {
    uintptr_t manager;
    uint64_t token;
    unsigned count, event;
} OpeningIntent;

static OpeningIntent opening_intent(TandemRead read, const Area *area, uint64_t token,
                                    uintptr_t owner, const StoryTalkCall *call) {
    const OpeningRule *o = opening_for(area);
    uintptr_t mgr;
    MilestoneQueue q;
    if (!o || !token || call->query || call->argc != 2 || call->known != 3 || call->code != 214
        || call->arg[0] || call->arg[1] != o->event || !GET(owner, 8, mgr)
        || !story_ptr(read, mgr, 0x48, owner) || !milestone_queue(read, mgr, &q))
        return (OpeningIntent){0};
    return (OpeningIntent){mgr, token, (unsigned)((q.end - q.first) / 32), o->event};
}

static void opening_appended(TandemRead read, const Area *area, uintptr_t owner,
                             OpeningIntent intent) {
    if (intent.token && atomic_load(&bridge.active) == intent.token
        && event_appended(read, area, owner, intent.manager, intent.count, 0, intent.event)
        && atomic_load(&bridge.active) == intent.token)
        atomic_store(&bridge.visit.enqueued, intent.token);
}

static void visit_sample(const Area *area, uint64_t token, int32_t signal, const TalkResult *out) {
    if (!out || out->type != 2 || out->value != 1 || !token
        || atomic_load(&bridge.visit.polls) >> 8 != token)
        return;
    const VisitRule *v = visit_for(area);
    if (v && v->signal == signal && atomic_load(&bridge.used[v->input]) == token
        && atomic_load(&bridge.active) == token)
        atomic_store(&bridge.visit.read, token);
}

static void milestone_registered(TandemRead read, const Area *area, uintptr_t owner,
                                 const MilestoneIntent *m) {
    if (!m->token || atomic_load(&bridge.active) != m->token
        || !event_appended(read, area, owner, m->manager, m->count, m->rule->slot, m->rule->event)
        || atomic_load(&bridge.active) != m->token)
        return;
    MilestoneNode *node = &bridge.milestones.row[m->index];
    uint64_t old = atomic_load(&node->scope);
    unsigned n = (old >> 8) == m->token ? (unsigned)(old & 255) + 1 : 1;
    /* Overflow permanently returns this key to AC6 until a new epoch. */
    if (n > 255 || ((old >> 8) == m->token && !(old & 255)))
        n = 0;
    atomic_store(&node->owner, m->manager);
    atomic_store(&node->queued_at, callback_now());
    atomic_store(&node->scope, (m->token << 8) | n);
}

static void joint_poll(MilestoneNode *node, uintptr_t mgr, uint64_t token, uint64_t scope,
                       uint64_t now, unsigned limit, TalkResult *result) {
    if (!scope || atomic_load(&node->scope) != scope || atomic_load(&node->owner) != mgr
        || result->type != 2 || (uint32_t)result->value > 1
        || (atomic_load(&node->finished) >> 8) == scope)
        return;
    if (!result->value) {
        if (atomic_load(&node->positive) == scope)
            atomic_store(&node->retracted, scope);
        atomic_store(&node->polled, now);
        atomic_store(&node->negative, scope);
        return; /* no false-to-true conversion, including after a grant */
    }
    if (atomic_load(&node->positive) != scope) {
        atomic_store(&node->started, now);
        atomic_store(&node->positive, scope);
    }
    uint64_t began = atomic_load(&node->started);
    unsigned why = atomic_load(&node->retracted) == scope  ? MS_WITHDRAWN
                   : atomic_load(&node->negative) != scope ? MS_SKIPPED
                   : now < began || now - began >= limit   ? MS_TIMEOUT
                   : atomic_load(&bridge.active) != token || atomic_load(&node->invite) != scope
                           || now >= atomic_load(&node->until)
                       ? MS_UNPAIRED
                   : atomic_load(&node->grant) == scope ? MS_PEER
                                                        : 0;
    if (scope != atomic_load(&node->scope) || mgr != atomic_load(&node->owner))
        return;
    if (why)
        atomic_store(&node->finished, (scope << 8) | why);
    else
        result->value = 0; /* defer this one already-positive wait */
}

static void milestone_poll(MilestoneNode *node, uintptr_t mgr, uint64_t token, uint64_t now,
                           TalkResult *result) {
    uint64_t scope = atomic_load(&node->scope);
    if (token && scope >> 8 == token && (scope & 255))
        joint_poll(node, mgr, token, scope, now, 2000, result);
}

static void milestone_read(TandemRead read, uintptr_t image, uintptr_t owner, uintptr_t args,
                           uint64_t token, const Area *area, TalkResult *result) {
    uint64_t obligation = atomic_load(&bridge.outcome) >> 8;
    if (!obligation || !mission_source(read, image, (uint16_t)obligation, owner, true))
        return;
    StoryTalkCall call = {.code = 312, .query = 1};
    if (!talk_args(read, image, args, &call) || call.argc != 1 || call.known != 1)
        return;
    if (result && result->type == 2 && result->value == 1)
        loss_record(obligation, call.arg[0]);
    if (!token || !area)
        return;
    if (area == story_map((uint16_t)obligation)
        && callback_now() < atomic_load(&bridge.outcome_until))
        visit_sample(area, token, call.arg[0], result);
    int index = milestone_index(milestone_span(area), call.arg[0]);
    uintptr_t mgr;
    if (index < 0 || !GET(owner, 8, mgr) || !story_ptr(read, mgr, 0x40, owner)
        || atomic_load(&bridge.active) != token)
        return;
    milestone_poll(&bridge.milestones.row[index], mgr, token, callback_now(), result);
}
#endif
