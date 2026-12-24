#ifndef TANDEM_STORY_MILESTONE_H
#define TANDEM_STORY_MILESTONE_H
#include <stdatomic.h>

/* A second boundary, after EMEVD's own completion and before the mission
   controller leaves a wait. Independent of character/health replication.
   Only the event+slot selected by an observed local 214/215 can qualify. */
enum { MS_LIMIT = 24, MS_NONE = 0, MS_OPEN, MS_POLL, MS_POSITIVE, MS_ECHO, MS_SHARED, MS_NATIVE };

enum { MS_PEER = 1, MS_UNPAIRED, MS_TIMEOUT, MS_WITHDRAWN, MS_SKIPPED };

typedef struct {
    uint8_t ordinal, phase;
} MilestoneStatus;

typedef struct {
    MilestoneStatus row[MS_LIMIT];
} MilestoneWire;

_Static_assert(sizeof(MilestoneWire) == 48, "ESD stage receipt");

typedef struct {
    _Atomic(uint64_t) scope, negative, polled, positive, started, retracted;
    _Atomic(uint64_t) queued_at; /* F9 only: never a poll or completion */
    _Atomic(uint64_t) invite, until, grant, finished;
    _Atomic(uintptr_t) owner; /* identity only; never dereferenced */
} MilestoneNode;

typedef struct {
    MilestoneNode row[MS_LIMIT];
} MilestoneReader;

typedef struct {
    uint64_t waiting[MS_LIMIT], reported[MS_LIMIT];
    uint8_t warned[MS_LIMIT];
} MilestoneWork;

static const MilestoneSpan *milestone_span(const Area *area) {
    return sequence_area(area) ? &milestone_spans[area - areas] : NULL;
}

static int milestone_index(const MilestoneSpan *s, int32_t key) {
    if (!s || key <= 0 || key >= 10000)
        return -1;
    unsigned left = 0, right = s->count;
    while (left < right) {
        unsigned mid = (left + right) / 2;
        const MilestoneRule *r = &milestones[s->first + mid];
        if (r->event + r->slot < key)
            left = mid + 1;
        else if (r->event + r->slot > key)
            right = mid;
        else
            return (int)mid;
    }
    return -1;
}

static bool milestone_valid(const Area *area, const MilestoneWire *w) {
    const MilestoneSpan *s = milestone_span(area);
    for (unsigned i = 0; i < MS_LIMIT; i++) {
        MilestoneStatus v = w->row[i];
        if (!v.ordinal && !v.phase)
            continue;
        if (!s || i >= s->count || !v.ordinal || !v.phase || v.phase > MS_NATIVE)
            return false;
    }
    return true;
}
#endif
