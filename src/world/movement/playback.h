#ifndef TANDEM_PLAYBACK_H
#define TANDEM_PLAYBACK_H

/* A one-way advisory about presentation service, never a simulation
   command. The guest cannot name a slot, a pose or a new contact. */
enum {
    WP_SLOTS = 16,
    WP_PERIOD = 80,
    WP_LEASE = 235,
    WP_HOT = 190,
    WP_COOL = 1600,
    WP_VIEW = 1,
    WP_CENTER = 2,
    WP_RAY = 4,
    WP_SHOT = 8,
    WP_THREAT = 16,
    WP_LIMITED = 32,
    WP_LOCK = 64,
    WP_MASK = WP_VIEW | WP_CENTER | WP_RAY | WP_SHOT | WP_THREAT | WP_LOCK,
    WP_STARVE = 63
};

typedef struct {
    uint64_t key;
    uint32_t life;
    uint8_t interest, reserve, frame, shortage;
} WNeed;

typedef struct {
    WHeader header;
    WNeed row[WP_SLOTS];
} WNeeds;

_Static_assert(sizeof(WNeed) == 16 && sizeof(WNeeds) <= 1000, "guest presentation budget");

typedef struct {
    uint64_t moved, fired, pressure, checked, assisted, serviced;
    uint32_t life, focused;

    struct {
        uint32_t serial, life;
        uint8_t flags, delay, frame, miss;
    } advice;

    uint8_t level, interest, gap, slack;
    unsigned misses;
    bool rolling, had_gap;
} WPlayback;

typedef struct {
    uint64_t advised, sent, turn, throttle;
    uint32_t serial;
    unsigned count, step, room, urgent, frame, selected;
    bool limited, spill;
    uint16_t pick[WP_SLOTS];
    /* Aggregates per diagnostics period. Not part of budgeting. */
    unsigned ask, rows, accepted, contributed, ignored, empty, frames, wide, center, shots, threats;
    unsigned borrowed, extra, braked, targets, urgent_visits, touched, fcs, aim, leading;
    unsigned extended, overflow, corrections;
} WAudience;

/* AC6 already provided the lens once on the engine turn. This is a
   frustum test, not line-of-sight or a claim of a game targeting lock.
   The aim point is the local pilot's gun animation target. */
static unsigned wp_cone(const Campaign *campaign, const float position[4]) {
    const PlayView *v = &campaign->view;
    if (!v->at || v->at != campaign->now || campaign->host)
        return 0;
    double proj[3] = {0};
    for (unsigned j = 0; j < 3; j++) {
        double offset = (double)position[j] - v->row[3][j];
        for (unsigned k = 0; k < 3; k++)
            proj[k] += offset * v->row[k][j];
    }
    if (!(proj[2] > v->near_z && proj[2] >= .01))
        return 0;
    double x = fabs(proj[0]), y = fabs(proj[1]);
    double width = proj[2] * v->half_width, height = proj[2] * v->half_height;
    if (!(x <= width && y <= height))
        return 0;
    unsigned flags = WP_VIEW;
    if (x <= .38 * width && y <= .48 * height)
        flags |= WP_CENTER;
    if (!campaign->down && campaign->look.epoch == campaign->epoch
        && w_recent(campaign->now, campaign->look.at, 40)) {
        /* AC6 can put the aim point on the wall *behind* a moving
           subject. Rank proximity to the finite sight segment, not
           just its endpoint. A lock remains a separate observation. */
        double len = 0, along = 0, ray[3], body[3];
        for (unsigned j = 0; j < 3; j++) {
            ray[j] = (double)campaign->look.point[j] - v->row[3][j];
            body[j] = (double)position[j] - v->row[3][j];
            len += ray[j] * ray[j];
            along += ray[j] * body[j];
        }
        if (!(len >= 1. && len <= 11000. * 11000. && along > 0.))
            return flags;
        double t = fmin(1., along / len), distance = 0;
        for (unsigned j = 0; j < 3; j++) {
            double d = body[j] - t * ray[j];
            distance += d * d;
        }
        double radius = fmin(16., fmax(4., .045 * proj[2]));
        if (distance <= radius * radius)
            flags |= WP_RAY;
    }
    return flags;
}
#endif
