#ifndef TANDEM_WORLD_STEERING_H
#define TANDEM_WORLD_STEERING_H

/* Bracket two *different* native owners. The AI controller publishes
   movement intent before the graph consumes it. The physics owner later
   asks that same controller for one speed / two goals / final speed.
   No motion command applies to a player's AC. No game object address
   travels over the wire. Never drive attacks, target selection, status
   effects, scripted travel, an impact or a falling/dead body. */
enum {
    WD_DIRECTION = 0x4d01,
    WD_BINS = 128,
    WD_WAYS = 4,
    WD_TICK = 0x714e20,
    WD_TARGET = 0x713fa0,
    WD_SPEED = 0x713fb0,
    WD_MOVE = 0x711f10,
    WD_INPUT_RET = 0x706d5d,
    WD_CHECK_RET = 0x8d5e2d,
    WD_UNIT_RET = 0x8d5e71,
    WD_LENGTH_RET = 0x8d5ee0,
    WD_LIMIT_RET = 0x8d5f24
};

typedef struct {
    WRef ref;
    WGlide route;
    uint64_t expires, issued, present, bound, sampled, first_end;
    float center[3];
    unsigned index, generation, revision;
    float target[4], max_speed, assist;
    uint8_t direction, lead, step;
    uint32_t serial, newer;
    WGPoint extra;
    uint8_t advance, measured, shortage, aligned;
} WDGoal;

/* Different bodies may update concurrently. Use one lock per motor so sampling an unrelated actor
 * cannot discard this step. */
typedef struct {
    atomic_uintptr_t key;
    atomic_bool held;
    WDGoal data;
} WDCell;

enum { WD_GAIT_SEEN = 1, WD_STOCK_SEEN = 2, WD_UPDATE_SEEN = 4 };

typedef uintptr_t (*WDUpdate)(uintptr_t, float);
typedef float *(*WDPoint)(uintptr_t, float *);
typedef float (*WDSpeed)(uintptr_t);
typedef uint8_t (*WDMotion)(uintptr_t, const float *);

static struct {
    WDCell cells[WD_BINS][WD_WAYS];
    atomic_uint version[W_MAX], evidence[W_MAX];
    atomic_uint_fast64_t observed[W_MAX];
    atomic_uint_fast64_t used_at[W_MAX], completed[W_MAX];
    atomic_uint source[W_MAX], aligned, late_step, bridged;
    atomic_uint_fast64_t turn;
    atomic_uint initial, same, total_lag, waiting, short_ms, unfilled;
    atomic_uint lost_motor, lost_gait, lost_tail;
    atomic_uint timing[W_MAX];
    atomic_bool ready;
    atomic_uint offered, used, input, blocked, large, ordinary, unclaimed, occupied, directions;
    atomic_uint_fast64_t until;
    TandemRead read;
    WDUpdate update;
    WDPoint target;
    WDSpeed speed;
    WDMotion motion;
    bool installed[3];
} steering;

static bool steer_take(WDCell *cell) {
    return !atomic_exchange_explicit(&cell->held, true, memory_order_acquire);
}

static void steer_release(WDCell *cell) {
    atomic_store_explicit(&cell->held, false, memory_order_release);
}

/* The trailer is optional. Code zero is no measurement; 1..224 are
   32 directions x 7 speed levels. No idle or synthetic direction is
   created by looking at changes in world position. */
static bool steer_code(uint8_t code) {
    return code && code <= 224;
}

static uint8_t steer_encode(const float v[4]) {
    if (!isfinite(v[0]) || !isfinite(v[2]) || !(fabsf(v[1]) <= .05f))
        return 0;
    double length = hypot(v[0], v[2]);
    if (!(length >= .08 && length <= 1.05))
        return 0;
    int sector = (int)lround(atan2(v[2], v[0]) * 5.092958178940651);
    unsigned speed = (unsigned)lround(fmin(1., length) * 7.);
    return (uint8_t)(1 + ((sector + 32) % 32) + 32 * (speed - 1));
}

static void steer_decode(uint8_t code, float out[4]) {
    double angle = ((code - 1) & 31) * .19634954084936207;
    double speed = (1 + ((code - 1) >> 5)) / 7.;
    out[0] = (float)(speed * cos(angle));
    out[1] = 0;
    out[2] = (float)(speed * sin(angle));
    out[3] = 0;
}

static bool steer_owner(TandemRead read, const WRef *actor_ref) {
    uintptr_t id, override, agent;
    WSlot row;
    WControl ctrl;
    int32_t hp;
    uint8_t departed, retired;
    uint64_t inhibit;
    return actor_ref->command && GET(actor_ref->slot, 0, row) && row.actor == actor_ref->actor
           && row.status == 4 && row.want == 4 && !(row.flags & 3) && w_keep(actor_ref, read)
           && GET(actor_ref->actor, 0, id)
           && id == w_image + (actor_ref->ac ? AC6_PLAYER_TYPE : ENEMY_TYPE)
           && GET(actor_ref->actor, 0x80, id) && id == actor_ref->control && GET(id, 0, ctrl)
           && ctrl.tag == w_image + (actor_ref->ac ? AC6_PLAYER_COMPONENT : W_CAI)
           && ctrl.actor == actor_ref->actor && ctrl.command == actor_ref->command
           && GET(actor_ref->control, 0x6b8, override) && !override
           && GET(actor_ref->command, 0, id) && id == w_image + W_COM
           && GET(actor_ref->command, 0x170, id) && id == actor_ref->actor
           && GET(actor_ref->command, 0x1a0, agent) && valid(agent)
           && w_ordinary_command(read, w_image, actor_ref->command, agent)
           && GET(actor_ref->actor, 0x365, retired) && !(retired & 0x40)
           && GET(actor_ref->modules, 0x68, id) && id == actor_ref->body
           && w_owned(w_image, read, actor_ref->body, AC6_PHYSICS_TYPE, actor_ref->actor)
           && GET(actor_ref->modules, 8, id) && id == actor_ref->logic
           && GET(actor_ref->logic, 0x148, inhibit) && !(inhibit & (1ULL << 53))
           && GET(actor_ref->actor, 0x366, departed) && !(departed & 0x27)
           && GET(actor_ref->data, 0x278, hp) && hp > 0;
}

static bool steer_subject(const Campaign *campaign, unsigned i, const WFrame *frame) {
    WTrack *track = w_track(i);
    return !track->inert && !w_driven[i] && !w_proxy(i) && !w_staged_member(campaign->staged, i)
           && (frame->flags & W_ACTIVE) && !(frame->flags & W_ACS_HELD) && frame->health
           && campaign->engine && campaign->world && campaign->linked && campaign->synced
           && campaign->self && campaign->guest && track->ref.actor != campaign->self->actor
           && track->ref.actor != campaign->guest->actor
           && track->ref.body != campaign->self->physics
           && track->ref.body != campaign->guest->physics;
}

static unsigned steer_pack(const Campaign *campaign, WPacket *packet) {
    if (!campaign->host || !packet->header.count || packet->header.count > W_BURST)
        return 0;
    uint8_t trailer[W_BURST] = {0};
    bool any = false;
    TandemRead read = campaign->read;
    for (unsigned j = 0; j < packet->header.count; j++) {
        const WFrame *frame = &packet->row[j];
        int i = w_find(frame->key);
        if (i < 0 || !steer_subject(campaign, (unsigned)i, frame))
            continue;
        const WRef *actor_ref = &w_track(i)->ref;
        float v[4], aux[8];
        if (!GET(actor_ref->command, 0x10, v))
            continue;
        uint8_t code = steer_encode(v);
        if (!code || !GET(actor_ref->command, 0xd0, aux) || code != steer_encode(aux)
            || code != steer_encode(aux + 4) || !steer_owner(read, actor_ref)
            || !w_hostile(read, campaign->self->actor, actor_ref->actor))
            continue;
        trailer[j] = code;
        any = true;
        atomic_fetch_add(&steering.input, 1);
    }
    if (!any)
        return 0;
    packet->header.unused = WD_DIRECTION;
    memcpy((uint8_t *)packet + sizeof(WHeader) + packet->header.count * sizeof(WFrame), trailer,
           packet->header.count);
    return 1;
}

static void steer_drop(unsigned i) {
    atomic_fetch_add(&steering.version[i], 1);
    atomic_store(&steering.used_at[i], 0);
    atomic_store(&steering.completed[i], 0);
    atomic_store(&steering.evidence[i], 0);
    atomic_store(&steering.timing[i], 0);
}

static WDCell *steer_bucket(uintptr_t command) {
    return steering.cells[((command >> 6) ^ (command >> 14) ^ (command >> 23)) & (WD_BINS - 1)];
}

static bool steer_active(const WDGoal *goal, uint64_t now) {
    if (!atomic_load(&steering.ready) || now < goal->issued || now >= goal->expires
        || goal->index >= W_MAX)
        return false;
    /* Physics can first consume a real goal near the END of the
       publishing frame. Count that phase only for an actual completed
       step, never an unclaimed or partially consumed offer. The path
       remains the same measured segment, not another movement order. */
    if (now >= goal->first_end) {
        unsigned latest = atomic_load(&steering.source[goal->index]);
        if (!goal->sampled || goal->sampled < goal->issued || goal->sampled >= goal->first_end
            || now - goal->first_end >= goal->sampled - goal->issued || !latest
            || (latest != goal->serial && latest != goal->newer)
            || atomic_load(&steering.completed[goal->index]) != goal->issued
            || atomic_load(&steering.used_at[goal->index]) < goal->sampled
            || atomic_load(&steering.observed[goal->index])
                   != (((uint64_t)goal->revision << 32) | goal->generation))
            return false;
    }
    return goal->generation == atomic_load(&steering.version[goal->index])
           && goal->revision == atomic_load(&w_revision) && atomic_load(&w_live_lease);
}

/* Only the serialized world writer assigns keys. Never republish a
   busy existing command under a second key. Return one claimed cell,
   with no nested locking, game reads or waiting on an engine worker. */
static WDCell *steer_slot(uintptr_t command, uint64_t now) {
    WDCell *bucket = steer_bucket(command);
    for (unsigned j = 0; j < WD_WAYS; j++) {
        WDCell *cell = bucket + j;
        if (atomic_load(&cell->key) == command)
            return steer_take(cell) ? cell : NULL;
    }
    for (unsigned j = 0; j < WD_WAYS; j++) {
        WDCell *cell = bucket + j;
        if (!steer_take(cell))
            continue;
        if (!steer_active(&cell->data, now))
            return cell;
        steer_release(cell);
    }
    return NULL;
}

/* The presentation and the consuming physics job need the same
   millisecond resolution. Keep the separate combat clock unchanged. */
#if defined(_WIN32) && !defined(WORLD_TEST)
extern uint64_t campaign_millis(void);

static uint64_t steer_clock(void) {
    return campaign_millis();
}
#else
static uint64_t steer_clock(void) {
    return w_clock();
}
#endif
/* AI may ask for a gait before physics asks for the next point.
   Neither should count the phase between publication and the first job
   as another simulation step. An old unused publication still ages. */
static bool steer_first(const WDGoal *goal, uint64_t at) {
    return at >= goal->issued && at - goal->issued <= goal->step + 3u;
}

/* Physics, AI and update can be on different threads. The fast path
   never touches ws. Copy one local publication under a try-lock, then
   revalidate identity *outside* that lock, including the current seat. */
static bool steer_read(uintptr_t command, WDGoal *out, bool sample) {
    if (!atomic_load(&w_live_lease) || !command || !atomic_load(&steering.ready)
        || atomic_load(&steering.until) <= steer_clock())
        return false;
    WDCell *bucket = steer_bucket(command);
    for (unsigned j = 0; j < WD_WAYS; j++) {
        if (atomic_load(&bucket[j].key) != command)
            continue;
        WDCell *cell = bucket + j;
        if (!steer_take(cell)) {
            if (sample)
                atomic_fetch_add(&steering.lost_motor, 1);
            else
                atomic_fetch_add(&steering.lost_gait, 1);
            return false;
        }
        /* One local step, not a step PLUS the delay between the two
           jobs in this frame. A second physics step using the same
           publication still advances by the time between consumers. */
        WDGoal *published = &cell->data;
        if (sample && published->ref.command == command && !published->sampled) {
            uint64_t at = steer_clock();
            if (steer_first(published, at))
                published->sampled = at;
        }
        *out = *published;
        steer_release(cell);
        if (out->ref.command != command || !steer_active(out, steer_clock()))
            return false;
        if (steer_owner(steering.read, &out->ref) && steer_active(out, steer_clock()))
            return true;
        atomic_fetch_add(&steering.blocked, 1);
        return false;
    }
    return false;
}

static bool steer_get(uintptr_t command, WDGoal *out) {
    return steer_read(command, out, false);
}

#include "world/updates/continuation.h"

/* The second sample of one publication can fall on the next engine
   turn. If the first worker ran near the end of its turn and the next
   ran near the start, wall-clock subtraction alone makes an ordinary
   stride alternate short/long. Use two observed turn starts, never an
   assumed frame rate. An unconfirmed job, same-turn substep, missed
   callback or long stall gets no such adjustment. */
static unsigned steer_turn(const WDGoal *goal, uint64_t now) {
    if (!goal->sampled || goal->sampled < goal->issued || goal->sampled > now
        || goal->index >= W_MAX || goal->issued < goal->present || goal->issued - goal->present > 4)
        return 0;
    uint64_t turn = atomic_load(&steering.turn);
    if (turn <= goal->sampled || turn > now || now - turn > goal->step + 3u
        || atomic_load(&steering.completed[goal->index]) != goal->issued
        || atomic_load(&steering.used_at[goal->index]) < goal->sampled
        || atomic_load(&steering.observed[goal->index])
               != (((uint64_t)goal->revision << 32) | goal->generation))
        return 0;
    uint64_t step = turn - goal->present;
    return step >= 6 && step < goal->first_end - goal->issued && step + 5 >= goal->step
               ? (unsigned)step
               : 0;
}

/* Keep the path, not one target per packet. The native physics step
   samples it at its own clock. The look-ahead is within the ordinary
   presentation buffer; wg_read always clips to a measured end. */
static bool steer_destination(WDGoal *goal, uint64_t now) {
    WBlend b;
    uint64_t start = goal->sampled ? goal->sampled : (steer_first(goal, now) ? now : goal->issued);
    if (now < start || now < goal->issued || now - goal->issued > 92)
        return false;
    unsigned turn = steer_turn(goal, now);
    goal->aligned = !!turn;
    goal->advance = (uint8_t)(turn ? turn : now - start);
    if (!wg_read(&goal->route, goal->present + goal->lead + goal->advance, goal->bound, &b))
        return false;
    for (unsigned n = 0; n < 3; n++) {
        double x = goal->center[n] + .001 * (b.a[n] * (1. - b.phase) + b.b[n] * b.phase);
        if (!(fabs(x) <= 200000.))
            return false;
        goal->target[n] = (float)x;
    }
    goal->target[3] = 1;
    /* Direction is a measured locomotion command, not travel inferred
       from positions. A turn queued at the far end of the buffer must
       not run on the character currently showing the previous leg. */
    goal->direction = 0;
    for (unsigned j = goal->route.count; j; j--) {
        const WGPoint *point = goal->route.point + j - 1;
        if (b.b == point->point) {
            if (goal->max_speed >= 6.66f && steer_code(point->direction))
                goal->direction = point->direction;
            break;
        }
    }
    return true;
}

/* A live motor can briefly fall behind an otherwise continuous path
   (e.g. a sideways slide). Ask that motor to remove some of the
   observed error over the next step. Neither the destination nor
   the permitted speed of a late segment changes. No help for a stuck
   body, a recent placement, a sudden edge or an unconfirmed mover. */
static float steer_assist(const Campaign *campaign, const WTrack *track, const WRemote *remote,
                          double gap) {
    const WGlide *a = &remote->glide;
    if (!track->play.had_gap || !track->play.rolling
        || w_recent(campaign->now, track->play.pressure, 140)
        || !(gap > .35 * .35 && gap <= 3.5 * 3.5) || track->inert || track->reaction.waiting
        || track->reaction.held || remote->held || a->count < 3 || a->count > WG_POINTS
        || !a->point[a->count - 1].quiet_edge || !a->point[a->count - 2].quiet_edge
        || !w_recent(campaign->now, track->last_motion, 46)
        || !w_recent(campaign->now, w_motion_at(remote), 49)
        || !w_recent(campaign->now, track->guide_seen, 87)
        || !w_recent(campaign->now, track->play.moved, 120))
        return 0.f;
    /* Require two real displacements, each at least 25 mm and within
       32 degrees of each other. No catch-up at a stop or reversal. */
    const WGPoint *end = a->point + a->count - 1;
    double first = 0, second = 0, dot = 0;
    for (unsigned j = 0; j < 3; j++) {
        double x = (double)end[-1].point[j] - end[-2].point[j];
        double y = (double)end->point[j] - end[-1].point[j];
        first += x * x;
        second += y * y;
        dot += x * y;
    }
    if (first < 625. || second < 625. || dot <= 0. || dot * dot < .72 * first * second)
        return 0.f;
    return (float)fmin(25., (sqrt(gap) - .35) * 15.);
}

static bool steer_plan(const Campaign *campaign, unsigned i, const WLive *live,
                       const WRemote *remote, const float dest[4], double gap, WDGoal *goal) {
    WTrack *track = w_track(i);
    const WGlide *a = &remote->glide;
    if (campaign->host || !atomic_load(&steering.ready) || !atomic_load(&w_live_lease)
        || !w_playing(live) || (live->blocked & 1) || track->reaction.held || remote->held
        || !track->bound || track->bound_to != remote->latest.lifetime
        || live->spawn != remote->latest.placement || track->authority != w_motion_at(remote)
        || !w_recent(campaign->now, track->authority, 82) || a->count < 2 || a->count > WG_POINTS
        || !(gap <= 25. * 25.) || !steer_subject(campaign, i, &remote->latest))
        return false;
    const WGPoint *b = a->point + a->count - 1, *first = b - 1;
    if (first->received < track->bound || b->received != track->authority
        || b->source <= first->source || b->source - first->source > 95)
        return false;
    double travel = 0;
    for (unsigned n = 0; n < 3; n++) {
        double d = (double)b->point[n] - first->point[n];
        travel += d * d;
    }
    double speed = sqrt(travel) / (b->source - first->source);
    /* The host can hover while the other AI tries to move away.
       Do not start tracking every parked actor; retain a short run of
       steering only after actual disagreement or measured motion. */
    if (!(speed <= 260.0)
        || (speed < .55 && gap <= .16 * .16 && !w_recent(campaign->now, track->guided, 280)))
        return false;
    uint64_t now = steer_clock();
    unsigned frame = ws.step_count >= 3 ? (ws.step_q8 + 128) / 256 : 16, lead = frame;
    /* Never extend the original six-metre lookahead guard. */
    if (lead * speed > 5700.)
        lead = (unsigned)(5700. / speed);
    *goal = (WDGoal){.ref = track->ref,
                     .route = *a,
                     .issued = now,
                     .bound = track->bound,
                     .present = campaign->now,
                     .serial = remote->frame,
                     .index = i,
                     .generation = atomic_load(&steering.version[i]),
                     .revision = atomic_load(&w_revision),
                     .step = (uint8_t)frame,
                     .lead = (uint8_t)lead,
                     .max_speed = (float)fmin(270., speed * 1.2 + 6.)};
    uint64_t age = campaign->now - track->authority, life = 100 - age;
    goal->first_end = goal->expires = now + (life > 64 ? 64 : life);
    if (frame >= 21 && a->count >= 3 && speed >= .55 && !track->reaction.waiting
        && first->quiet_edge && b->quiet_edge) {
        /* A second measured step at 24 Hz can land at +72 ms. So can
           a THIRD step at 40 Hz. Limit the scheduling allowance to one
           turn and, in steer_active, to the actual first job's offset.
           Keep both ceilings independent of combat/receipt clocks. */
        unsigned end = 64 + frame;
        if (end > 92)
            end = 92;
        if (end > 128 - age)
            end = (unsigned)(128 - age);
        if (now + end > goal->first_end)
            goal->expires = now + end;
    }
    for (unsigned n = 0; n < 3; n++)
        goal->center[n] = campaign->center[n];
    if (!steer_destination(goal, now))
        return false;
    double delta = 0;
    for (unsigned n = 0; n < 3; n++) {
        double d = (double)goal->target[n] - dest[n];
        delta += d * d;
    }
    /* The latest sample may already be parked, or be past a steep
       turn. The command being displayed is from an older segment. A
       stop must not cut its speed cap to walking pace halfway there. */
    double present = sqrt(delta) * 1000. / lead;
    if (!(present <= 265.))
        return false;
    if (present > speed + .1)
        goal->max_speed = (float)fmin(270., present * 1.2 + 6.);
    if (present < .55 && speed < .55)
        goal->direction = 0;
    if (!(delta < 6. * 6.) || !steer_owner(campaign->read, &goal->ref)
        || !w_hostile(campaign->read, campaign->self->actor, goal->ref.actor))
        return false;
    if (present > 2.)
        goal->assist = steer_assist(campaign, track, remote, gap);
    return true;
}

/* Only the serialized world path touches the local confirmation history. */
static void steer_retire(unsigned i) {
    steer_drop(i);
    w_track(i)->unclaimed = w_track(i)->guide_seen = 0;
    w_track(i)->play.had_gap = false;
}

static bool steer_relief(const Campaign *campaign, WTrack *track, float assist) {
    if (!(assist > 0) || w_recent(campaign->now, track->play.assisted, 240))
        return false;
    track->play.assisted = campaign->now;
    ++ws.audience.corrections;
    return true;
}

static bool steer_offer(const Campaign *campaign, unsigned i, const WLive *live,
                        const WRemote *remote, float dest[4], double *residual, bool *recover) {
    WDGoal goal;
    double gap = *residual;
    if (!steer_plan(campaign, i, live, remote, dest, gap, &goal)) {
        steer_retire(i);
        return false;
    }
    WGlide *path = &w_remote(i)->glide;
    uint64_t requested = campaign->now + goal.lead;
    if (requested > path->at && requested - path->at > path->demand && requested - path->at <= 120)
        path->demand = (unsigned)(requested - path->at);
    /* Pair the confirmation with the PREVIOUS publication before
       exposing this one. A just-published goal can be read immediately
       and is never evidence that its predecessor ran. */
    uint64_t used = atomic_load(&steering.used_at[i]);
    bool confirmed =
        used != w_track(i)->guide_seen && w_recent(goal.issued, used, 45)
        && atomic_load(&steering.observed[i]) == (((uint64_t)goal.revision << 32) | goal.generation)
        && steer_active(&goal, goal.issued);
    if (!confirmed)
        goal.assist = 0;
    WDCell *slot = steer_slot(goal.ref.command, goal.issued);
    if (!slot) {
        atomic_fetch_add(&steering.occupied, 1);
        return false;
    }
    slot->data = goal;
    atomic_store(&slot->key, goal.ref.command);
    if (atomic_load(&steering.until) < goal.expires)
        atomic_store(&steering.until, goal.expires);
    steer_release(slot);
    /* Bits describe activity since the previous publication, not an
       animation receipt. No object inspection on an F9 or a new thread. */
    unsigned bits = atomic_exchange(&steering.evidence[i], 0);
    if (!w_recent(campaign->now, w_track(i)->last_motion, 45))
        bits = 0;
    unsigned reserve = wg_effective(path, requested);
    wm_offer(campaign, i, bits, reserve, requested > path->at && requested - path->at > reserve,
             goal.direction != 0, gap);
    if (goal.direction)
        atomic_fetch_add(&steering.directions, 1);
    if (gap > .16 * .16 || goal.max_speed > 6.f)
        w_track(i)->guided = campaign->now;
    atomic_fetch_add(&steering.offered, 1);
    /* Confirmation is local: not an offer, not a graph event, not a
       packet. Suppression expires if the actual consumer stops asking. */
    /* An observed step can justify one new publication. Reusing it
       over several game frames allowed an actor whose native mover
       had just stopped consuming goals to drift, then jump. */
    WTrack *track = w_track(i);
    if (confirmed) {
        track->guide_seen = used;
        track->unclaimed = 0;
    } else {
        atomic_fetch_add(&steering.unclaimed, 1);
        /* An occupied or absent native mover must not put the visible
           path a whole frame behind whenever the consumer changes.
           Ease the existing placement toward the same measured point
           as the next native step, never beyond it. The first miss
           retains its normal target to allow the mover to start. */
        if (track->last_motion == track->unclaimed && w_recent(campaign->now, track->unclaimed, 45)
            && gap <= 12. * 12. && !track->reaction.waiting) {
            double step2 = 0;
            for (unsigned j = 0; j < 3; j++) {
                double d = (double)goal.target[j] - dest[j];
                step2 += d * d;
            }
            double portion = step2 > 4. ? 1.5 / sqrt(step2) : .75;
            *residual = 0;
            for (unsigned j = 0; j < 3; j++) {
                dest[j] += (float)((goal.target[j] - dest[j]) * portion);
                double d = (double)dest[j] - live->pos[j];
                *residual += d * d;
            }
        }
        track->unclaimed = campaign->now;
    }
    if (confirmed && gap > 2.5 * 2.5) {
        atomic_fetch_add(&steering.large, 1);
        /* Exactly one opportunity to settle a small error through the
           native step. Persistent divergence takes the original course
           next visit; no delays for large discontinuities. */
        *recover = steer_relief(campaign, track, goal.assist);
    }
    return confirmed;
}

static void steer_after(uintptr_t command, float dt, uintptr_t caller) {
    WDGoal goal;
    if (caller != w_image + WD_INPUT_RET || !(dt > 0 && dt <= .12f) || !steer_get(command, &goal))
        return;
    atomic_fetch_or(&steering.evidence[goal.index], WD_UPDATE_SEEN);
    TandemRead read = steering.read;
    float native;
    if (!GET(command, 0x2d4, native) || native != 0.f)
        return;
    if (!steer_destination(&goal, steer_clock()) || !steer_code(goal.direction))
        return;
    _Alignas(16) float v[4];
    steer_decode(goal.direction, v);
    if (!steer_active(&goal, steer_clock()))
        return;
    steering.motion(command, v);
    atomic_fetch_or(&steering.evidence[goal.index], WD_GAIT_SEEN);
    atomic_fetch_add(&steering.input, 1);
}

static __attribute__((noinline)) uintptr_t steer_update(uintptr_t cmd, float dt) {
    uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    oa_tick_seen(cmd, dt, caller);
    uintptr_t result = steering.update(cmd, dt);
    steer_after(cmd, dt, caller);
    return result;
}

/* The two requests for the destination must see the same point: the
   first feeds the unit vector and the second its length. Never replace
   a stock command. Incomplete sequences expire on the next probe. */
static _Thread_local struct {
    WDGoal goal;
    unsigned phase;
} drive_step;

/* A matching position-buffer tag means the height already includes the vertical correction. Do not
 * account for it twice. */
static bool steer_origin(WDGoal *goal) {
    TandemRead read = steering.read;
    uint32_t tag;

    struct {
        uint32_t tag;
        float y;
    } bias;

    if (!GET(goal->ref.body, 0x310, tag) || !GET(goal->ref.body, 0x6ec, bias))
        return false;
    if (tag == bias.tag) {
        if (!(fabsf(bias.y) <= 64.f))
            return false;
        goal->target[1] += bias.y;
    }
    return true;
}

static float steer_speed_at(uintptr_t cmd, uintptr_t caller) {
    float original = steering.speed(cmd);
    WDGoal *goal = &drive_step.goal;
    if (caller == w_image + WD_CHECK_RET) {
        drive_step.phase = 0;
        if (original != 0.f) {
            /* A real speed request belongs to the game, including for
               scripted travel. Count the matched publication separately
               from a physics job that never ran. Do not issue a command. */
            if (steer_read(cmd, goal, false)) {
                atomic_fetch_or(&steering.evidence[goal->index], WD_STOCK_SEEN);
                atomic_fetch_add(&steering.ordinary, 1);
            }
            return original;
        }
        if (!steer_read(cmd, goal, true))
            return original;
        uint64_t at = steer_clock();
        if (!steer_destination(goal, at))
            return original;
        steer_continue(goal, at);
        if (!goal->advance && goal->assist > 0.f)
            goal->max_speed = fminf(270.f, goal->max_speed + goal->assist);
        if (!steer_origin(goal) || !steer_active(goal, steer_clock()))
            return original;
        drive_step.phase = 1;
        return goal->max_speed;
    }
    if (caller != w_image + WD_LIMIT_RET || !drive_step.phase)
        return original;
    unsigned phase = drive_step.phase;
    drive_step.phase = 0;
    if (original != 0.f || phase != 3 || cmd != goal->ref.command
        || !steer_active(goal, steer_clock()) || !steer_owner(steering.read, &goal->ref)
        || !steer_active(goal, steer_clock()))
        return original;
    uint64_t at = steer_clock();
    if (!steer_active(goal, at))
        return original;
    unsigned lag = (unsigned)(at - goal->issued);
    bool first = atomic_exchange(&steering.completed[goal->index], goal->issued) != goal->issued;
    if (first) {
        atomic_fetch_add(&steering.initial, 1);
        atomic_fetch_add(&steering.total_lag, lag);
    } else
        atomic_fetch_add(&steering.same, 1);
    if (goal->shortage) {
        atomic_fetch_add(&steering.waiting, 1);
        atomic_fetch_add(&steering.short_ms, goal->shortage);
        if (goal->shortage > goal->measured)
            atomic_fetch_add(&steering.unfilled, 1);
    }
    if (goal->measured)
        atomic_fetch_add(&steering.bridged, 1);
    atomic_store(&steering.observed[goal->index],
                 ((uint64_t)goal->revision << 32) | goal->generation);
    atomic_store(&steering.timing[goal->index], goal->shortage | ((unsigned)goal->measured << 8)
                                                    | ((unsigned)goal->aligned << 16)
                                                    | (lag << 24));
    atomic_store(&steering.used_at[goal->index], at);
    if (goal->aligned)
        atomic_fetch_add(&steering.aligned, 1);
    if (at >= goal->first_end)
        atomic_fetch_add(&steering.late_step, 1);
    atomic_fetch_add(&steering.used, 1);
    return goal->max_speed;
}

static float *steer_point_at(uintptr_t cmd, float *out, uintptr_t caller) {
    float *stock = steering.target(cmd, out);
    unsigned want = caller == w_image + WD_UNIT_RET     ? 1u
                    : caller == w_image + WD_LENGTH_RET ? 2u
                                                        : 0u;
    if (!want || !drive_step.phase)
        return stock;
    WDGoal *goal = &drive_step.goal;
    if (drive_step.phase != want || stock != out || !out || goal->ref.command != cmd
        || !steer_active(goal, steer_clock())) {
        drive_step.phase = 0;
        return stock;
    }
    memcpy(out, goal->target, sizeof(goal->target));
    drive_step.phase++;
    return out;
}

static __attribute__((noinline)) float steer_speed(uintptr_t cmd) {
    return steer_speed_at(cmd, (uintptr_t)__builtin_return_address(0));
}

static __attribute__((noinline)) float *steer_target(uintptr_t cmd, float *out) {
    return steer_point_at(cmd, out, (uintptr_t)__builtin_return_address(0));
}

static const struct {
    uint32_t rva;
    uint64_t a, b;
} drive_sites[] = {
    {0x714e20, 0x834830ec83485340ULL, 0x8b4800046fa9123dULL},
    {0x711f10, 0x5541544155c48b48ULL, 0xa1688d4857415641ULL},
    {0x706d5a, 0xcf8b4814eb5050ffULL, 0x078b4800009af9e8ULL},
    {0x8d5e27, 0x0f410000019090ffULL, 0x00000146860fc32fULL},
    {0x8d5e6a, 0xf30000018890ff41ULL, 0xf3035c0ff300100fULL},
    {0x8d5ed9, 0xf30000018890ff41ULL, 0xf3135c0ff310100fULL},
    {0x8d5f1e, 0x280f0000019090ffULL, 0x0824745e0f41f3c8ULL},
    {0x713fa0, 0x48000002c081100fULL, 0x04ccc302290fc28bULL},
    {0x713fb0, 0x000002d481100ff3ULL, 0x0578ad88e95740c3ULL},
    {0x8d5f71, 0x8587c690457f0f66ULL, 0x74ff844501000002ULL},
};

static const struct {
    uint32_t site, method;
    void *entry;
} drive_calls[] = {{W_COM + 0x50, WD_TICK, (void *)steer_update},
                   {W_COM + 0x188, WD_TARGET, (void *)steer_target},
                   {W_COM + 0x190, WD_SPEED, (void *)steer_speed}};

static void steering_stop(void) {
    atomic_store(&steering.ready, false);
    atomic_store(&steering.until, 0);
    for (unsigned j = 3; j--;)
        if (steering.installed[j]
            && campaign_slot(w_image, drive_calls[j].site, drive_calls[j].method,
                             drive_calls[j].entry, false))
            steering.installed[j] = false;
}

static void steering_install(uintptr_t image, TandemRead read) {
    if (atomic_load(&steering.ready))
        return;
    for (unsigned j = 0; j < W_COUNT(drive_calls); j++) {
        uintptr_t p;
        if (steering.installed[j] || !GET(image, drive_calls[j].site, p)
            || p != image + drive_calls[j].method)
            return;
    }
    for (unsigned j = 0; j < W_COUNT(drive_sites); j++) {
        uint64_t bytes[2];
        if (!GET(image, drive_sites[j].rva, bytes) || bytes[0] != drive_sites[j].a
            || bytes[1] != drive_sites[j].b)
            return;
    }
    steering.read = read;
    steering.update = (WDUpdate)(image + WD_TICK);
    steering.target = (WDPoint)(image + WD_TARGET);
    steering.speed = (WDSpeed)(image + WD_SPEED);
    steering.motion = (WDMotion)(image + WD_MOVE);
    for (unsigned j = 0; j < W_COUNT(drive_calls); j++) {
        if (!campaign_slot(image, drive_calls[j].site, drive_calls[j].method, drive_calls[j].entry,
                           true)) {
            steering_stop();
            return;
        }
        steering.installed[j] = true;
    }
    atomic_store(&steering.ready, true);
}

static void steer_report(const Campaign *campaign) {
    campaign->report("npc.drive", atomic_exchange(&steering.offered, 0),
                     atomic_exchange(&steering.used, 0), atomic_exchange(&steering.input, 0));
    campaign->report("npc.drive-check", atomic_load(&steering.ready),
                     atomic_exchange(&steering.blocked, 0), atomic_exchange(&steering.large, 0));
    campaign->report("npc.drive-owner", atomic_exchange(&steering.ordinary, 0),
                     atomic_exchange(&steering.unclaimed, 0),
                     atomic_exchange(&steering.occupied, 0));
    campaign->report("npc.drive-lane", atomic_exchange(&steering.directions, 0), ws.spares,
                     ws.fall_steps);
    campaign->report("npc.drive-clock", atomic_exchange(&steering.initial, 0),
                     atomic_exchange(&steering.total_lag, 0), atomic_exchange(&steering.same, 0));
    campaign->report("npc.drive-path", atomic_exchange(&steering.late_step, 0),
                     atomic_exchange(&steering.bridged, 0), atomic_exchange(&steering.aligned, 0));
    campaign->report("npc.drive-dry", atomic_exchange(&steering.waiting, 0),
                     atomic_exchange(&steering.short_ms, 0),
                     atomic_exchange(&steering.unfilled, 0));
    campaign->report("npc.drive-lock", atomic_exchange(&steering.lost_motor, 0),
                     atomic_exchange(&steering.lost_gait, 0),
                     atomic_exchange(&steering.lost_tail, 0));
    ws.spares = ws.fall_steps = 0;
}
#endif
