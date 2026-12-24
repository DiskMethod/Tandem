#ifndef TANDEM_PILOT_SUPPORT
#define TANDEM_PILOT_SUPPORT
#include "runtime/context.h"
#include "pilot/movement/pose_wire.h"
#include "pilot/streams/codec.h"

/* A lift moving at 80 m/s can move ten metres during the two playback
   queues. The other pilot is a passenger, not a frozen world point.
   Observe the ground already chosen by the local pilot's physics.
   No object traversal from a peer, new movement authority or map edits. */
typedef struct {
    uintptr_t body;
    uint64_t contact;
    uint16_t surface;
    int16_t heading;
    int32_t origin[3];
} DeckReading;

typedef struct {
    DeckReading first;
    uint64_t since, read, moved;
    int32_t foot[3];
    unsigned samples;
    uint16_t passage;
    CDeck frame;
} DeckTrack;

typedef struct {
    uint64_t tick;
    uint16_t local, remote;
    double advance;
    int32_t delta, lag;
    unsigned count;
} DeckLead;

/* Use confirmed contact with a translating platform and the primary's offset. A nearby static
 * surface or an unobserved rotation must not become a shared moving platform. */
static inline bool deck_read(const Campaign *campaign, DeckReading *out) {
    TandemRead read = campaign->read;
    uintptr_t p = campaign->self->physics, a = campaign->self->actor, v, modules;
    uint64_t contact, confirm;
    int32_t part, held, check;
    float m[4][4], rel[4];
    if (!GET(p, 0x300, contact))
        return false;
    unsigned kind = ((uint32_t)contact) >> 28;
    if (kind != 2 && kind != 6)
        return false;
    if (!GET(p, 0x308, part) || part < -1 || part > 4094 || !GET(a, 0, v)
        || v != campaign->image + AC6_PLAYER_TYPE || !GET(a, 0x320, modules)
        || !GET(modules, 0x68, v) || v != p || !GET(p, 0, v)
        || v != campaign->image + AC6_PHYSICS_TYPE || !GET(p, 8, v) || v != a || !GET(p, 0x2b0, m)
        || !GET(a, 0x4ac8, held) || (held != -1 && held != part)
        || (held >= 0 && !GET(a, 0x4ad0, rel)) || !GET(p, 0x308, check) || part != check
        || !GET(p, 0x300, confirm) || contact != confirm || !GET(campaign->self->manager, 0xa5a0, v)
        || v != a)
        return false;
    for (unsigned j = 0; j < 4; j++)
        for (unsigned k = 0; k < 4; k++)
            if (!isfinite(m[j][k]))
                return false;
    if (fabs(m[1][1] - 1.) > .012 || fabs(m[1][0]) > .025 || fabs(m[1][2]) > .025
        || fabs(m[2][1]) > .025 || fabs(m[0][1]) > .025 || fabs(m[0][0] - m[2][2]) > .025
        || fabs(m[0][2] + m[2][0]) > .025 || fabs(hypot(m[0][0], m[0][2]) - 1.) > .012)
        return false;
    DeckReading r = {.body = p,
                     .contact = contact,
                     .surface = (uint16_t)((kind << 12) | (part + 1)),
                     .heading = (int16_t)lround(10000. * atan2(m[2][0], m[0][0]))};
    double distance = 0, error = 0;
    for (int j = 0; j < 3; j++) {
        double mm = 1000. * ((double)m[3][j] - campaign->center[j]);
        if (!isfinite(mm) || fabs(mm) > 250000000)
            return false;
        r.origin[j] = (int32_t)lround(mm);
        double d = campaign->state->xyz1000[j] * .001 - m[3][j];
        distance += d * d;
        if (held >= 0) {
            for (int k = 0; k < 3; k++)
                d -= (double)rel[k] * m[k][j];
            error += d * d;
        }
    }
    if (distance > 320. * 320. || !(error <= 12. * 12.))
        return false;
    *out = r;
    return true;
}

static inline void deck_leave(DeckTrack *d) {
    uint16_t last = d->passage;
    *d = (DeckTrack){.passage = last};
}

/* Measure translation across several updates, not a single duplicate
   physics tick. Reject rotation, warps and leaving the surface. */
static inline CDeck deck_sample(DeckTrack *s, const DeckReading *r, const int32_t foot[3],
                                uint64_t now) {
    if (!r || !now) {
        deck_leave(s);
        return s->frame;
    }
    if (!s->read || now <= s->read || now - s->read > 95 || r->body != s->first.body
        || r->contact != s->first.contact || r->surface != s->first.surface
        || fabs(remainder((r->heading - s->first.heading) * .0001, 6.28318530718)) > .005) {
        deck_leave(s);
        if (!++s->passage)
            s->passage = 1;
        s->since = s->read = now;
        s->samples = 1;
        s->first = *r;
        memcpy(s->foot, foot, sizeof s->foot);
        return s->frame;
    }
    s->read = now;
    ++s->samples;
    CDeck out = {.surface = r->surface, .passage = s->passage, .heading = r->heading};
    uint64_t dt = now - s->since;
    double dv[3], speed = 0;
    for (unsigned j = 0; j < 3; j++) {
        dv[j] = ((double)r->origin[j] - s->first.origin[j]) / dt;
        speed += dv[j] * dv[j];
        out.origin[j] = r->origin[j];
    }
    /* The engine can render the rider and support one physics step
       apart. Do not treat walking across the floor as lift velocity. */
    if (speed > 720. * 720.
        || fabs((double)foot[1] - s->foot[1] - dv[1] * dt) > 1600. + dt * 22. + sqrt(speed) * 24.) {
        deck_leave(s);
        return s->frame;
    }
    if (dt >= 28 && s->samples >= 3) {
        s->first = *r;
        s->since = now;
        memcpy(s->foot, foot, sizeof s->foot);
        if (speed >= 1. && speed <= 600. * 600.) {
            for (int j = 0; j < 3; j++)
                out.speed[j] = (int16_t)lround(10. * dv[j]);
            if (deck_valid(&out)) {
                if (s->moved && (!s->frame.surface || !deck_aligned(&s->frame, &out))) {
                    if (!++s->passage)
                        s->passage = 1;
                    out.passage = s->passage;
                }
                s->moved = now;
                s->frame = out;
            } else
                deck_leave(s);
            return s->frame;
        }
        s->frame = (CDeck){0};
    }
    if (s->frame.surface && now - s->moved <= 75)
        memcpy(s->frame.origin, r->origin, sizeof r->origin);
    else
        s->frame = (CDeck){0};
    return s->frame;
}

/* Independently measured surface agreement. The coarse labels alone
   are insufficient: two adjacent lifts can have the same part number.
   Reject transverse separation, reversal and a different carriage. */
static inline bool deck_present(DeckLead *l, const DeckTrack *t, const CPlayback *peer,
                                const int32_t foot[3], const int32_t rendered[3], uint64_t now,
                                PilotPose *pose) {
    const CDeck *a = &t->frame, *b = &peer->deck;
    if (!a->surface || a->surface != b->surface || !deck_valid(a) || !deck_valid(b) || now < t->read
        || now - t->read > 24 || now < peer->at || now - peer->at > 165
        || fabs(remainder((a->heading - b->heading) * .0001, 6.28318530718)) > .018)
        return false;
    double axis[3], shift[3], speed = 0, other = 0, dot = 0, dist = 0;
    for (unsigned j = 0; j < 3; j++) {
        axis[j] = .1 * a->speed[j];
        speed += axis[j] * axis[j];
        dot += axis[j] * (.1 * b->speed[j]);
        other += .01 * b->speed[j] * b->speed[j];
        shift[j] = .001 * ((double)a->origin[j] - b->origin[j]);
        double apart = foot[j] * .001 - peer->xyz[j] - shift[j];
        dist += apart * apart;
        if (j == 1 && fabs(apart) > 10.)
            return false;
    }
    speed = sqrt(speed);
    other = sqrt(other);
    if (dist > 120. * 120. || dot < .993 * speed * other
        || fabs(speed - other) > 2. + .38 * fmax(speed, other))
        return false;
    double ahead = 0, lag = 0, across = 0;
    for (int j = 0; j < 3; j++) {
        axis[j] /= speed;
        ahead += axis[j] * shift[j];
        lag += axis[j] * (peer->xyz[j] + shift[j] - rendered[j] * .001);
    }
    for (int j = 0; j < 3; j++) {
        double e = shift[j] - ahead * axis[j];
        across += e * e;
    }
    if (across > 1.2 * 1.2 || fabs(ahead) > fmin(25., 1. + .24 * speed) || fabs(lag) > 40.)
        return false;
    /* Native movement smooths a second time after sampling our input.
       Integrate ONLY the lag along the moving floor. Integrating the
       full error would drag a pilot walking to the other end. */
    bool follow = l->tick && now >= l->tick && now - l->tick <= 95 && l->local == a->passage
                  && l->remote == b->passage;
    double lead = follow ? l->advance : 0.;
    double cap = fmin(12., .115 * speed);
    double step = follow ? fmin(.23, (now - l->tick) * .005) : 0.;
    lead = fmax(0., fmin(cap, lead + step * fmax(-cap, fmin(cap, lag))));
    PilotPose adjusted = *pose;
    for (int j = 0; j < 3; j++) {
        float move = (float)(shift[j] + lead * axis[j]);
        adjusted.world[j] += move;
        adjusted.aim[j] += move;
        adjusted.velocity[j] += .1f * (a->speed[j] - b->speed[j]);
        if (fabs(adjusted.world[j]) > 100000 || fabs(adjusted.aim[j]) > 100000
            || fabs(adjusted.world[j] - pose->center[j]) > 100000
            || fabs(adjusted.aim[j] - pose->center[j]) > 100000)
            return false;
    }
    *pose = adjusted;
    *l = (DeckLead){now,
                    a->passage,
                    b->passage,
                    lead,
                    (int32_t)lround(ahead * 1000.),
                    (int32_t)lround(lag * 1000.),
                    l->count + 1};
    return true;
}
#endif
